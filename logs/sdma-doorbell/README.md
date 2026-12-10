# SDMA0 permission fault on POWER9: evidence for rocr-runtime 0004

Status: DRAFT notes (2026-12-10). The overnight soak was still running when this was written.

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

Earlier baseline runs (12/7 to 12/10) bring the baseline to roughly 6 faults in 75 runs (~8%).
At that rate, 60 clean runs by chance has a probability of about 0.7%.

The tested build used `__sync_synchronize()`. 0004 uses `::rocr::arch::DeviceStoreFence()`,
which emits the same `sync` on POWER (object checked with objdump).

## Still open

- Overnight soak, 300 runs with the fix (0 faults would put the 95% upper bound under 1%).
- Cross-check: baseline with `HSA_SDMA_WAIT_IDLE=1`. ROCr carries a
  `TODO: remove when sdma wpointer issue is resolved` next to that flag, so AMD may know a
  related symptom.
- arm64: `release` there is `dmb ish`. Whether it is enough for a device-memory doorbell
  has not been checked here.

Fault receipt: `baseline-run2-fault.dmesg.txt`.
