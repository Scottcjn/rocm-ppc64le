# SDMA0 permission fault on POWER9: evidence for rocr-runtime 0004

Status: testing finished 2026-12-11. The fix held for 360 runs in a row.

## Symptom

While llama-bench (HIP, R9700 gfx1201, 64 KiB page kernel 7.3.4) restores a 16k-token KV state
(`llama_state_seq_set_data` → host-to-device `hipMemcpyAsync`), the process sometimes aborts with:

```
GCVM_L2_PROTECTION_FAULT_STATUS 0x00841A50   client SDMA0, PERMISSION_FAULTS 0x5, RW=1 (write)
```

The faulting address is always below 4 GiB (e.g. `0x7bde5000`, `0x9b5de000`). Nothing is mapped
below 4 GiB in the process, and with the high dword `0x7fff` added back these addresses land in
ROCr's own signal/event buffers. That fits the SDMA engine executing a packet whose upper address
dword had not been written yet.

## Cause

`BlitSdma::UpdateWriteAndDoorbellRegister` orders the ring packet and write pointer stores
(cacheable memory) before the doorbell store (device memory) with
`std::atomic_thread_fence(std::memory_order_release)`. On POWER that compiles to `lwsync`, which
does not order cacheable stores against cache-inhibited stores. Linux uses `sync` here (`wmb()`),
and 0001's `DeviceStoreFence()` already does this for the AQL doorbell. The SDMA site uses a
portable C++ fence, not an x86 intrinsic, so 0001 missed it.

Disassembly, baseline: `std wptr; lwsync; std doorbell`.
Disassembly, 0004:     `hwsync; std wptr; hwsync; std doorbell` (both template instances).

## Runs (TinyLlama Q4_0, `-ngl 99 -fa off,on -d 0,4096,16384 -p 512 -n 128 -r 5`)

| ROCr | runs | runs with an SDMA fault | file |
|---|---|---|---|
| baseline (0001-0003 + VA wait) | 16 | 1 | tiny-log-20261210T1841Z.SUMMARY.tsv |
| baseline + debug print | 30 | 1 | tiny-setn-20261210T2012Z.SUMMARY.tsv |
| baseline + maps snapshots | 3 | 2 | tiny-maps-20261210T2044Z.SUMMARY.tsv |
| **full barrier (`sync`) before wptr + doorbell** | **60** | **0** | tiny-hwsync-20261210T2046Z.SUMMARY.tsv |
| **same, overnight soak** | **300** | **0** | tiny-soak-20261210T2241Z.SUMMARY.tsv |
| baseline + `HSA_SDMA_WAIT_IDLE=1` (cross-check) | 40 | 0 | tiny-waitidle-20261210T2158Z.SUMMARY.tsv |

Earlier baseline runs (12/7 to 12/10) bring the baseline to roughly 6 faults in 75 runs (~8%).
With the fix: 0 faults in 360 runs, so the fault rate is under 0.83% (95% upper bound);
at the baseline rate, 360 clean runs by chance would have a probability of about 1e-13.
Every fix run also exited 0 (a fault aborts llama-bench with 134).

The `HSA_SDMA_WAIT_IDLE=1` cross-check stops the fault a second way: ROCr waits for the engine
to go idle before it moves the write pointer, so the engine is never reading the ring while the
CPU writes it. That fits the ordering explanation, but it serializes every copy; the fence does not.

The tested build used `__sync_synchronize()`. 0004 uses `::rocr::arch::DeviceStoreFence()`,
which emits the same `sync` on POWER (object checked with objdump).

## Still open

- ROCr carries a `TODO: remove when sdma wpointer issue is resolved` next to the WAIT_IDLE flag,
  so AMD may know a related symptom.
- arm64: `release` there is `dmb ish`. Whether it is enough for a device-memory doorbell
  has not been checked here.

Fault receipt: `baseline-run2-fault.dmesg.txt`.
