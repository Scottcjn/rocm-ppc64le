# rocm-ppc64le

Getting AMD ROCm running on **POWER9 (ppc64le)** with a current AMD GPU, and sending the fixes upstream so distributions (Debian first) can ship ROCm on ppc64el.

**Thanks to [Raptor Computing Systems](https://www.raptorcs.com) for the hardware loan and [Integricloud](https://www.integricloud.com) for hosting**, and to Timothy Pearson for making it happen. ([Original offer](https://github.com/Scottcjn/amd-rocm-power8-patches/issues/10))

## Hardware

| | |
|---|---|
| System | Raptor Talos II, fully open firmware |
| CPU | 2× POWER9, 8 cores each, 64 threads (SMT4) |
| GPU | AMD Radeon AI PRO R9700 (Navi 48, **gfx1201**, RDNA4, 32 GB) |
| OS | Debian 13 (trixie). Bring-up was on the stock 4 KiB-page kernel; since the 64 KiB work (row below) the box runs `7.3.4+deb13-powerpc64le-64k`, so the regression matrix and 7.2.4 pre_checkin results are 64 KiB-page results |

## Status (2026-12-05)

| Layer | Status |
|---|---|
| `amdgpu` kernel driver | ✅ loads; 32 GB VRAM visible; resizable BAR at 32 GB. **No PCIe AtomicOps**: the GPU supports them, but the POWER9 root port does not route them (amdgpu: `PCIE atomic ops is not supported`) |
| Vulkan (Mesa RADV) + llama.cpp | ✅ Qwen3-8B Q4_K_M: **~1,811 tok/s** prompt (pp512), **~97 tok/s** generation (tg128) |
| KFD (`/dev/kfd`) | ✅ on Debian's **trixie-backports 7.3.4** kernel (`7.3.4-1~bpo13+1`), no kernel patch. ❌ not on trixie's 6.12 kernels, which ship `# CONFIG_HSA_AMD is not set` ([config diff](logs/kernel-config-6.12-vs-7.3.4.diff): 7.3.4 adds `HSA_AMD`, `HSA_AMD_SVM`, `DEVICE_PRIVATE`). On 7.3.4 the virtual CRAT tables build for CPU and GPU and KFD adds 1002:7551 with no VCRAT error ([dmesg](logs/kfd-dmesg-7.3.4.txt)). Which change between 6.12 and 7.3 cleared the VCRAT failure reported on 6.17 is not bisected |
| KFD topology | ✅ GPU node with `gfx_target_version 120001`, matching GPU↔CPU IO links ([log](logs/kfd-topology-7.3.4.txt)) |
| ROCr runtime (rocm-7.2.4, built from source) | ✅ `rocminfo` lists **gfx1201, 64 CUs** with the patches below ([log](logs/rocminfo-rocr-7.2.4-gfx1201.txt)) |
| HIP (clr 7.2.4, Debian experimental build) on **our** ROCr | ✅ vectorAdd (64M floats) bit-exact; dispatch stress 200k + 4×50k dispatches × 3 rounds with the AQL ring in system memory **and** device memory: 0 mismatches, no hangs; 1 MB–1 GB H2D/D2H round trips 18/18 byte-exact. Debian's own ROCr segfaults in `hsa_init` on ppc64el (the vDSO bug fixed by 0002; reported as [Debian #1156469](https://bugs.debian.org/1156469)) |
| 64 KiB page kernel | ✅ (note: Debian's own ROCr is built with asserts and aborts every HIP program on 64 KiB pages, `alignment <= 4096`; fixed by a backport of upstream rocm-systems 11c9fb6 plus one more line, [patches/rocr-runtime-64k](patches/rocr-runtime-64k); that extra line is now upstream as [#19253](https://github.com/ROCm/rocm-systems/pull/19253)) trixie-backports `7.3.4+deb13-powerpc64le-64k`: KFD up, HIP vectorAdd / dispatch stress (both ring modes) / 1 GiB memcpy pass. Host→GPU 15.3–16.9 GB/s vs 13.3 on 4 KiB pages; GPU→host 7.8–8.8 vs 8.6. The same test varied ~10% between runs in one session, so the host→GPU gain (+15–28%) is likely but not settled, and GPU→host shows no clear change ([log](logs/64k/hip-bandwidth-and-stress-64k.txt)). `HSA_REV_COPY_DIR`, `HSA_ENABLE_SDMA_HDP_FLUSH=0` change nothing; `HSA_ENABLE_SDMA=0` makes GPU→host 2.5× slower |
| PCIe bandwidth | ⚠️ idle box, 1 GiB pinned copies: **H2D ~12 GB/s, D2H ~8.3 GB/s** with SDMA on (D2H drops to 3–4 GB/s with SDMA off). Link trains Gen4 x16 with zero RX errors (skiboot log), AER counters zero. **Correction:** an earlier version said the GPU uses 64-bit DMA bypass. It doesn't: amdgpu sets a 44-bit DMA mask for gfx12 (`dma_mask_bits` = 44), and POWER9 bypass needs bit 59, so all GPU DMA goes through the PHB4 IOMMU (TCE) table, unlike a typical x86 setup. MPS is 256: the root port supports 512, but the R9700 endpoint caps at 256. Raising the GPU's MaxReadReq 512→4096 changed nothing (12.2→12.3, 8.35→8.33 GB/s; restored after). Remaining gap looks like PHB4 handling of inbound writes |
| llama.cpp HIP, token-for-token against the CPU | ✅ **Qwen3-8B Q4_K_M: pp512 4,192 t/s, tg128 101 t/s (Vulkan on the same box: 1,811 / 97)**. Quantized MMQ kernels were broken because `char` is unsigned on ppc64le and HIP compiles device code with the host's char signedness, while llama.cpp packs negative values into HIP `char4`. Building ggml-hip with `-fsigned-char` fixes it ([patch](patches/llama.cpp)); the same bug would hit any unsigned-char host (e.g. aarch64 Linux). Correctness: quantizer matches a host reference, test-backend-ops MUL_MAT 2,826 OK (49 FAIL, all iq1_s). **Root cause found 2026-12-30: those were not GPU failures.** ggml-cpu's POWER9 VSX `ggml_vec_dot_iq1_s_q8_K` signs the delta term with `x ^ 0x8000` instead of negating it, so the CPU *reference* was wrong; with the one-line fix the whole op is 2,887/2,887 ([issue #36207](https://github.com/ggml-org/llama.cpp/issues/36207), [PR #36269](https://github.com/ggml-org/llama.cpp/pull/36269)), PPL 9.336 vs Vulkan 9.334, KLD HIP-vs-Vulkan 0.00063 with 98.9% same top token |
| POWER8 VSX kernels on POWER9 | ✅ vec_perm collapse kernels 1.5× faster with an ISA 3.0 path, bit-identical over 1M trials; a VSX top-4 threshold backported to POWER8 builds gives 1.5–1.63× ([llama-cpp-power8 2829f1a](https://github.com/Scottcjn/llama-cpp-power8/commit/2829f1a)). Found two slow POWER9 instructions on this chip (DD2.3): `xscvhpdp` (~46 cycles; switching ggml's fp16 scale conversion to its lookup table doubles TinyLlama Q4_0 prompt speed, 52→100 t/s, identical perplexity) and `lxvl` (~40 cycles per load in throughput vs ~2 for `ld`+`mtvsrdd`, [probe](tools/lxvlprobe.c), [log](logs/power9-lxvl-probe.txt)). Upstream llama.cpp patches being prepared |
| rocBLAS 7.2.4 (library + Tensile kernels for gfx1201) | ✅ **builds on ppc64le** with stock clang-22. Smoke test on the R9700 against a double-precision CPU reference: **37/37 pass** (sgemm NN/NT/TN/TT from 1×1 up to 1024³, hgemm, bf16→f32 `gemm_ex`, sgemv, strsm) ([log](logs/rocblas-smoke-gfx1201.txt), [test](tools/rocblas-smoke.cpp)). The rocBLAS test clients (`rocblas-test`, `rocblas-bench`, `rocblas-gemm-tune`) build with the patched clang below: 642/642, 0 failures |
| hipBLAS 3.2 | ✅ builds against our rocBLAS, clients included. `hipblas-test` on the R9700, GEMM/GEMV/TRSM families (plain, batched, strided, `_ex`; `known_bug` cases excluded as upstream does): **8,088 tests passed, 0 failed** |
| clang 22.1.8 with bf16 + `_Float16` fixes | ✅ verified. LLVM PowerPC CodeGen tests 1,986 run, 0 failed; clang PowerPC/HIP/`_Float16` tests 213 run, 0 failed. The [llvm#168727](https://github.com/llvm/llvm-project/issues/168727) reproducer crashes stock clang-22 and compiles with ours. float→bf16 checked on **all 2³² float bit patterns** and 1.8M double cases, on the CPU and on gfx1201: every non-NaN value rounds to nearest even, bit for bit (see note below) |
| hipBLASLt 7.2.4 | ✅ **builds on ppc64le** (gfx1201, 30,911 kernels) ([patches/hipblaslt](patches/hipblaslt): only the rocm-smi one matters, see the correction under patches/rocblas). rocBLAS built with `BUILD_WITH_HIPBLASLT=ON` plus [rocblas 0002](patches/rocblas) (keeps 32/64-bit GEMMs on Tensile for gfx1200/1201, as rocBLAS already does for gfx950): smoke 37/37, hipblas-test GEMM/gemv/trsm 8,088/8,088. **Checked against the CPU reference at n=4096 (errors 0): sgemm 21.4, hgemm 134.3, bf16 gemm_ex 135.7 TFLOPS**, vs 0.5 TFLOPS for f16/bf16 gemm_ex without hipBLASLt ([log](logs/rocblas-hipblaslt-ab-verified.txt)). rocblas-test against this build: quick 379,512 and a focused 82,079, 0 failures; pre_checkin used to stop at a HIP graph test that hits a page-table race in ROCr's virtual-memory mapping (see [debian/BUILD-STATUS.md](debian/BUILD-STATUS.md)); with the 7.2.4 ROCr carrying the page-table wait (same fix as upstream rocm-systems #6926) and the SDMA fence, **the full pre_checkin passes with HIP defaults: 238,606 passed, 0 failed, no `HIP_MEM_POOL_USE_VM=0`** ([log](logs/blas-relink/precheckin-724-vmpool)). Not yet run: hipBLASLt's own test clients |
| ggml (llama.cpp, whisper.cpp, stable-diffusion.cpp) on real rocBLAS | ✅ with the [strided-broadcast patches](patches/llama.cpp/strided-broadcast). Our earlier llama.cpp and whisper.cpp HIP builds linked a minimal stand-in hipBLAS (naive tiled GEMM, used before rocBLAS built), so f16 matmuls never reached rocBLAS. Relinking to rocBLAS + hipBLASLt: whisper large-v3-turbo f16 encode **740 → 54 ms** ([logs](logs/blas-relink/whisper)). But ggml expresses broadcast matmuls (shared weights, GQA attention) as pointer-array `GemmBatchedEx`, and rocBLAS runs that on a generic fallback kernel on gfx1201: rocblas-bench 1280×256×1280 f16→f32, batch 2: **30 GFLOPS pointer-array vs 61,000 GFLOPS strided**. Relinked without the patch, Qwen3-8B pp2048 with `-fa off` drops from 1,851 to 123 t/s; with the patch it is **3,507 t/s** (gpt-oss-20b: 1,937 → 239 → 2,498). `-fa on` and tg are unchanged. SDXL f16 1024² 20 steps in stable-diffusion.cpp: **745 s → 18 s**. test-backend-ops MUL_MAT: the patch adds no failures (same 50 as rocBLAS unpatched; all broadcast cases pass except iq1_s, which failed in every build because the POWER9 CPU reference itself was wrong, not the GPU: [PR #36269](https://github.com/ggml-org/llama.cpp/pull/36269)) ([logs](logs/blas-relink/llama)) |

## Upstream submissions (2026-12-29)

| Where | What | State |
|---|---|---|
| [rocm-systems #18243](https://github.com/ROCm/rocm-systems/pull/18243) | ROCr: fence SDMA wptr/doorbell stores, `store_fence()` is `sync` on POWER, gated to non-x86 | open, review requested |
| [rocm-systems #19253](https://github.com/ROCm/rocm-systems/pull/19253) | ROCr: page-size alignment in the default system allocator | open |
| [rocm-systems #19256](https://github.com/ROCm/rocm-systems/pull/19256) | libhsakmt: POWER9 topology (vendor parsing, CPU node NUMA lookup, cache log noise) | open, closes [#19263](https://github.com/ROCm/rocm-systems/issues/19263) |
| [rocm-systems #19258](https://github.com/ROCm/rocm-systems/pull/19258) | clr: don't pick a CPU NUMA node the GPU has no link to | open |
| [rocm-systems #18714](https://github.com/ROCm/rocm-systems/issues/18714) | ROCr: intermittent SDMA0 write permission fault on ppc64le | open issue |
| [llama.cpp #36207](https://github.com/ggml-org/llama.cpp/issues/36207) | iq1_s `MUL_MAT` wrong on POWER9: ggml-cpu's VSX `ggml_vec_dot_iq1_s_q8_K` signs the delta with `x ^ 0x8000` instead of negating (first filed against HIP, corrected in the thread) | open issue |
| [llama.cpp #36269](https://github.com/ggml-org/llama.cpp/pull/36269) | the one-line fix for it: `vec_sub(0, x)`; iq1_s 0/49 -> 49/49, whole MUL_MAT op 2,887/2,887 on the Talos | open PR |
| [llvm #249287](https://github.com/llvm/llvm-project/issues/249287) | compiler-rt: `__truncsfbf2` returns an unquieted signaling NaN | open issue |

Debian: see [debian/PATCH-LEDGER.md](debian/PATCH-LEDGER.md) for every local patch and where it stands.

## Patches

### `patches/rocr-runtime/` (intended for upstream)

**0001: `cpu_arch.h`, intent-named CPU primitives.**
ROCr calls x86-only intrinsics (`_mm_pause`, `_mm_sfence`, `_mm_mfence`, `_mm_clflush`) with no guard, so it does not build on ppc64le or aarch64. Rather than add `#ifdef` blocks at nine call sites, this adds one header with helpers named for what each call site needs. Each helper maps to what the Linux kernel uses for the same job:

| helper | x86-64 | AArch64 | POWER |
|---|---|---|---|
| `CpuRelax()` | `pause` | `yield` | `or 27,27,27` |
| `DeviceStoreFence()` | `sfence` | `dsb st` | **`sync`** |
| `DeviceFullFence()` | `mfence` | `dsb sy` | `sync` |
| `FlushCacheLine(p)` | `clflush` | `dc civac` | `dcbf` |
| `FlushCacheDone()` | none (x86 behaviour unchanged) | `dsb sy` | `sync` |

Why `sync` and not `eieio` on POWER: the AQL doorbell path stores a packet to normal cacheable memory, then stores the doorbell to an uncached device mapping. `eieio` and `lwsync` only order stores *within* one of those two memory domains, not across them. That is why the Linux kernel's `wmb()` is `sync` on POWER.

**0002: skip the vDSO by its `linux-vdso` prefix.**
`hsa_init()` segfaults on POWER. (Thomas Fitzsimmons found and patched this first, in January 2026; see [prior work](#prior-work-we-build-on).) When ROCr scans loaded libraries for tool plugins, it skips the vDSO by searching for `"vdso.so"`. On ppc64 and s390x the vDSO is named `linux-vdso64.so.1`, so it is not skipped. The vDSO's dynamic section is never relocated, so `DT_STRTAB` stays a raw offset (`0x2d8` here), and ROCr dereferences it as a pointer. [`tools/vdso-strtab-probe.c`](tools/vdso-strtab-probe.c) shows this on any machine. The fault shows up in the boot log as `segfault (11) at 2d8` ([dmesg](logs/kfd-dmesg-7.3.4.txt)). **Already fixed upstream** in ROCm/rocm-systems [#8632](https://github.com/ROCm/rocm-systems/pull/8632) (merged July 2026, after the 7.2.4 tag), so Debian's 7.2.4 package only needs a backport.

**0003: order write-combined ring invalidations before the read-index store (non-x86).**
In `InterceptQueue`, consumed slots are marked INVALID with release stores, which may go into a write-combined device ring, and then `read_dispatch_id` is published with another release store to cacheable memory. On x86, `X64_ORDER_WC` makes that release emit `sfence`. On POWER a release store is `lwsync` + store, and `lwsync` does not order device-memory stores before a later cacheable store. Only interceptor queues with device-memory rings reach this code. Found by the review panel (Grok), confirmed in source. x86 code is unchanged.

**Review.** The fence mapping was reviewed by four models (Codex, Grok, GLM-5.3, Kimi-K3). All four agreed on `sync` at the doorbell and rejected `eieio` there. On the five device-ring header sites, `eieio` was proposed as a faster option and rejected, because `eieio` does not order non-guarded write-combined storage.

### `patches/libhsakmt/` (sent upstream: [#19256](https://github.com/ROCm/rocm-systems/pull/19256), closing [#19263](https://github.com/ROCm/rocm-systems/issues/19263))

On POWER9, `rocminfo` showed blank CPU agent names, and libhsakmt logged `Failed to get Processor Vendor. Setting to GenuineIntel` and `Fail to get cpu* dirs under .../node1`.

- **0001: parse `/proc/cpuinfo` per architecture, don't default to Intel.**
  - The POWER parser only matched the exact string `POWER9, altivec supported`, but bare-metal POWER9 prints `POWER9 (raw), ...`.
  - It stored the CPU name only on the first of ROCr's two topology reads.
  - It never set `apicid`, so the name lookup, `ProcessorIdLow` and the sibling map were all wrong.
  - The GenuineIntel fallback ran on every architecture; it now runs on x86 only.
- **0002: find a CPU node's NUMA node from its CPUs, not its index.**
  - KFD numbers CPU nodes 0..n-1, but Linux NUMA ids can be sparse: this Talos has nodes **0 and 8**.
  - The node is now derived from the node's first CPU via `/sys/devices/system/cpu/cpuN/nodeM`, with the old behaviour as a fallback.
- **0003:** don't log an error per CPU for `physical_line_partition`, which POWER doesn't have.

Result: both CPU agents report `POWER9`, the second CPU node gets its cache info, and the GPU agent is unchanged. **Note (2026-12-29, Linux 7.4.0):** KFD now numbers the two CPU nodes 0 and 8, so the indices happen to equal the NUMA ids and both agents report their caches even without 0002; what still reproduces there is the lookup against sysfs nodes that do not exist. The cache-count symptom was measured on 7.3.4 ([diff](logs/rocminfo-libhsakmt-before-after.diff)). Only the POWER9 path ran on hardware; the x86, arm64 and POWER10 parsing was tested against sample `/proc/cpuinfo` files.

### `patches/clr/` (sent upstream: [#19258](https://github.com/ROCm/rocm-systems/pull/19258))

**0001: don't pick a CPU NUMA node the GPU has no link to.** KFD reports a GPU link to socket 0 only. With no ACPI topology on POWER, ROCr reports "0 hops" to the other socket, and clr read 0 hops as distance 0, so it chose **the socket the GPU is not attached to**. As a result:
- `hipHostMalloc` memory always landed on node 8;
- HIP reported `isLargeBar=0`, though BAR0 covers all 32 GB;
- HIP reported `hostNativeAtomicSupported=1` on a link with no PCIe atomics, which would turn on hostcall.

The fix skips CPU nodes 0 hops away. After it: socket 0, `isLargeBar=1`, `hostNativeAtomicSupported=0`. All HIP tests were re-run with the fix and pass.

### `patches/rocblas/` (intended for upstream)

**Correction (2026-12-06): 0001 is not a bug fix and should not go upstream.** We patched Tensile because `compressCodeObject()` labels the host entry of each code-object bundle `host-x86_64-unknown-linux-gnu`. But clang's own HIP driver does the same on ppc64le: a real HIP object built here by clang 22 lists `host-x86_64-unknown-linux-gnu-` next to `hipv4-amdgcn-amd-amdhsa--gfx1201`. So Tensile already matches clang, and the runtime only reads the `hipv4-*` entries. The patch (and the tensilelite version, hipblaslt 0001) is kept here for the record only. Credit to the Debian packaging pass for catching it.

**0002: keep 32/64-bit GEMMs on Tensile for gfx1200/gfx1201.** rocBLAS already does this for gfx950; with hipBLASLt on, sgemm through hipBLASLt is slower (12.5 vs 21.7 TFLOPS at n=4096).

### `patches/llvm-local/` (local builds; see notes before upstreaming)

The rocBLAS **library** builds with Debian's stock clang-22. Two compiler problems remain on ppc64le, and these patches cover them in our local LLVM 22.1.8 build:

- **0002: PowerPC `__bf16` conversions round to nearest even.** clang on ppc64le doesn't support `__bf16` today. AMD's [llvm#208598](https://github.com/llvm/llvm-project/pull/208598) enables it, but its float→bf16 path *truncates* (shift right by 16), which gives wrong bf16 results. This diff applies **on top of #208598** and lowers float→bf16 to the compiler-rt `__truncsfbf2`/`__truncdfbf2` libcalls, the same approach X86 uses without AVX512BF16. It's local until #208598 or its successor lands; then it belongs in that review.
- **0003: emit `_Float16` constants as `half`, not `i16`.** This is the root cause of [llvm#168727](https://github.com/llvm/llvm-project/issues/168727), the crash that blocks rocBLAS client builds on Debian and Ubuntu ppc64el. On targets that use fp16 conversion intrinsics (PowerPC included), clang emitted a `_Float16` constant as its raw bit pattern, producing invalid IR like `fmul half %x, i16 15370`, and PowerPC instruction selection crashed on it. It is **already fixed on LLVM main** by [#207212](https://github.com/llvm/llvm-project/pull/207212), which isn't in release/22.x. This is a minimal backport of the same idea for 22.x, with a lit test.

### `patches/llama.cpp/strided-broadcast/` (candidates for upstream ggml, on llama.cpp master a96a04d)

- **0001: strided batched GEMM when src0 is a single broadcast matrix.** `cublasGemmStridedBatchedEx` with strideA = 0 instead of building pointer arrays. Applies to every backend. test-backend-ops MUL_MAT on a Tesla V100 (CUDA 12.0, sm_70): **2903/2903 pass before and after** both commits ([log](logs/blas-relink/cuda-v100)); no CUDA performance numbers yet.
- **0002 (HIP only): one strided GEMM per src0 matrix for GQA-style broadcast.** The r2 src1 matrices that share a src0 matrix are evenly spaced, so each group is one strided call (8 calls of batch 4 for Qwen3-8B). Falls back to the pointer array above 256 calls.
- **Clean rebuild check:** both arms rebuilt from a fresh clone of a96a04d on the R9700 reproduce the numbers above: Qwen3-8B pp2048 `-fa off` **123 → 3,488 t/s**, pp512 3,611 → 3,929, `-fa on` and tg64 unchanged within noise, and test-backend-ops 2853/2903 in both with **identical failure sets** (49 `iq1_s` plus the large-n case below) ([logs](logs/blas-relink/llama/clean-rebuild-a96a04d)).
- **On current llama.cpp master (b344b48):** both commits apply cleanly and give the same result: Qwen3-8B pp2048 `-fa off` **124.5 → 3,480 t/s**, pp512 3,566 → 3,910, `-fa on` and tg64 unchanged within noise, test-backend-ops 2853/2903 with identical failure sets ([logs](logs/blas-relink/llama/upstream-b344b48)).
- **Across three more models (same b344b48 pair, `-fa off` pp2048):** gpt-oss-20b MXFP4 **238 → 2,523 t/s**, TinyLlama 1.1B Q4_K_M **270 → 11,930**, Qwen3-Next-80B-A3B Q4_K_M with 24 expert layers on the CPU 201 → 299. `-fa on` and tg128 unchanged within noise. Same overnight run: rocblas-test quick 379,496 passed / 0 failed, pre_checkin 238,549 passed / 0 failed, default clocks, GPU peak 71 °C ([logs](logs/blas-relink/queue13-overnight)).
- **rocBLAS gemm_ex large-n bug, narrowed down:** results go wrong once the kernel needs more than 65,536 macro tiles along n. At m = 16 rocBLAS picks a 16x16 tile, so the edge is n = 2^20. With 64x64 f16 tiles and the 128x64 f32 kernel it is n = 2^22, and n = 2^22 + 64 breaks both, as predicted ([map](logs/blas-relink/rocblas-large-n/map-m-k-type-transA.txt), [selected kernels](logs/blas-relink/rocblas-large-n/kernel-select-tensile-db.txt), [prediction check](logs/blas-relink/rocblas-large-n/predict-65537-tiles.txt)).
- **Wider bench run (patched b344b48 build, default clocks):** `-fa off` pp8192 master → patched: Qwen3-8B **120 → 2,397 t/s**, gpt-oss-20b **178 → 2,105**. `-fa on` pp16384: Qwen3-8B 3,238, gpt-oss-20b 2,712, TinyLlama 10,140. rocBLAS gemm_ex at 4096³: f16 127 TFLOPS, bf16→f32 129, i8 81, f32 14. Warm image generation: SD 1.5 5.5 s, SDXL 17.0 s, Flux Q8 1024² 4-step 12.4 s. Whisper large-v3-turbo encoder 55 ms. 45-minute gpt-oss soak: pp2048 2,939 → 2,933 t/s (−0.2%), tg128 flat at 146, junction peak 82 °C ([logs](logs/blas-relink/queue17-widebench)).
- **Tuning run:** gpt-oss-20b pp4096 with `-fa on` goes 2,943 t/s at the default `-ub 512` to **4,219 at `-ub 2048`**; Qwen3-8B is already near its best at 512. rocBLAS gemm_ex f16 with LLM weight shapes reaches 92–100 TFLOPS at batch 256 but drops to 38 at batch 512 (see the kernel-choice line below). q8_0/q4_0 KV cache costs gpt-oss about 8% decode speed at 16k depth and does nothing for Qwen3-8B. llama-batched-bench: gpt-oss-20b reaches 1,125 generated t/s at 32 parallel sequences. Qwen3-Next-80B with 20 expert layers on the CPU: 19.3 t/s tg128; 64 threads gives the best pp512 on this 2-socket POWER9 ([logs](logs/blas-relink/queue18-tuning)).
- **rocBLAS gemm_ex picks a slow kernel at batch 512 and 1024 (gfx1201):** f16→f32, transA N / transB T, k = 4096. Batch 192–448 and 576–768 get kernels with global read vector width 8 and run at 85–117 TFLOPS. At exactly 512 and 1024 it picks `GRVWA1_GRVWB1` kernels (MT64x32x32 / MT32x64x32) and runs at about 39 TFLOPS, on both 4096 and 14336 weight shapes. The gpt-oss-20b `-ub` slowdown is a separate, smooth trough from 384 to 576 with its low point at 384, not this bug ([sweep](logs/blas-relink/rocblas-m512-kernel/gemm-m-sweep.txt), [ubatch](logs/blas-relink/rocblas-m512-kernel/ubatch-fine-gpt-oss-20b.txt)).
- **Upstream fix for the large-n bug, tested on gfx1201:** ROCm/rocm-libraries PR #16116 (split Tensile GEMMs whose grid y exceeds 65,535), backported to 7.2.4 (host code only). On rocBLAS's own Tensile path it fixes both f32 (m=16 n=2^22+64: error 0.0026 → 0) and f16→f32 (n=2^21+1: 3.0e-4 → 0), with no slowdown at 4096³/8192³. In a hipBLASLt-enabled build, f16→f32 gemm_ex runs on hipBLASLt kernels, which still fail at the same boundary in 7.2.4; that is hipBLASLt #13243, fixed on develop by #2681 but not in 7.2.x, so a 7.2.x package with hipBLASLt needs both ([logs](logs/blas-relink/rocblas-large-n/pr16116-gfx1201)).
- **Hardware regression matrix v0:** 11 runtime tests (dispatch stress in both ring placements, 1 MB–1 GB copies, HIP VMM map-then-launch loops, graph probes, rocBLAS smoke) across six ROCr builds, from one script ([tools/regress/regress-v0.sh](tools/regress/regress-v0.sh)). 7.2.4 without the page-table wait fails the VMM and graph tests; with it, and on upstream develop (which has the same fix as rocm-systems #6926), they pass. Develop ROCr paired with clr 7.2.4 crashes with the AQL ring in device memory; that pair is not supported, so it is marked inconclusive ([matrix](logs/regress/2026-12-13/MATRIX.md)).
- **rocSPARSE on ppc64le, two build fixes:** the test clients pass the x86-only flag `-mfma` unconditionally, so all 327 client objects fail; AMD already fixed this on develop (rocm-libraries #8298, not in 7.2.4); [patches/rocsparse/0001](patches/rocsparse/0001-clients-only-pass-mfma-on-x86.patch) is the equivalent 7.2.4 backport, adding it only on x86 (an audit of rocPRIM, rocRAND, hipRAND, rocFFT, hipFFT, rocSPARSE, hipSPARSE, rocSOLVER, hipCUB and rocThrust found no other unguarded x86-only flag). Separately, `clients/common/rocsparse_host.cpp` crashes Debian clang 22.1.8 in PowerPC instruction selection: it is [llvm#168727](https://github.com/llvm/llvm-project/issues/168727) again (a `_Float16` zero emitted as `i16 0` in an `fcmp half`), fixed on LLVM main by #207212 and by our [0003 backport](patches/llvm-local/0003-backport-clang-Float16-constants-as-half.patch); clang 23.1.7 is also fine. An 18-line reproducer is in [tools/llvm-168727](tools/llvm-168727).

The same two branches as a diff for stable-diffusion.cpp's vendored ggml are in [patches/stable-diffusion.cpp](patches/stable-diffusion.cpp) (0001 only). That HIP build also needs clang's compiler-rt builtins on the link line (`-DCMAKE_HIP_STANDARD_LIBRARIES=<libclang_rt.builtins.a>`), because host code converts float→fp16 through `__truncsfhf2`, which libgcc on ppc64le does not provide.

### `workarounds/` (not for upstream)

`rocr-drop-gfx950-for-clang19.patch`: Debian's clang-19 does not know gfx950 or gfx1153, so ROCr's built-in GPU kernels are built without those two targets. This is only needed when building with an older system clang.

## Debian packaging

**Debian source packages that build on ppc64el** (against the archive's 7.2.4, version suffix `~ppc64el1`, not uploaded): `rocr-runtime` (with libhsakmt) and `rocm-hipamd` build with `dpkg-buildpackage` and pass rocminfo, HIP vectorAdd, the dispatch stress and memcpy on the R9700; `rocblas` builds as a test build and passes the 37-check smoke test; `hipblas` builds (solver API off on ppc64el) and its installed packages pass hipblas-test quick 43,739 + pre_checkin 2,460 with 0 failures. Details, debdiffs and lintian results: [debian/BUILD-STATUS.md](debian/BUILD-STATUS.md), [debian/](debian/README.md).

## Not yet verified (read this before relying on the patches)

- The fence mapping has now run under HIP dispatch stress, in both ring modes, with no failures. Patch 0003 (intercept queue) is not on the path plain HIP uses, so it is compile-tested only.
- Not run on purpose: device printf, hostcall and host-memory atomics, because the root port has no PCIe atomics and a wedged GPU on a remote box can't be power-cycled by us.
- On aarch64, 0001 compiles only in principle. We have not built or tested it there.
- The 37/37 rocBLAS smoke test used **stock** clang. The rocBLAS test clients now build with the patched clang; the full `rocblas-test` suite has not run yet.
- bf16 signalling NaNs: on the CPU, 126 signalling-NaN inputs whose low 16 bits are zero come back unquieted (0x7f81 instead of 0x7fc1). This is compiler-rt's `__truncsfbf2` fast path, not our lowering; x86 without AVX512BF16 calls the same routine. The GPU quiets them. All other values match.
- rocBLAS `gemm_ex` f16→f32, `T,N`, m=16, k=32 returns wrong results once n exceeds 2^20: correct at n = 1,048,576 (norm error 1.7e-7), already wrong at n = 1,048,577 (0.006), and the error grows with n (0.037 at 1,050,000, 0.22 at 1,100,000, 0.49 at 1,310,720, ≈0.8 from 2,097,120) ([logs](logs/blas-relink/rocblas-large-n)). That shape suggests columns past 2^20 are mishandled, such as an index or grid-size limit, but we have not traced it in rocBLAS. The test-backend-ops case n = 2,105,344 hits it. Not checked on x86, so it may not be ppc64le-specific.
- Still open in libhsakmt: `bind_mem_to_numa()` in `fmm.c` binds memory to KFD index ×8 on ppc64 and to the raw KFD index elsewhere. This box's 0/8 layout happens to make that right; other layouts break it. It needs the NUMA id from patch 0002, plus a test that does KFD memory allocations.

## Reproduce

```sh
# kernel with KFD (Debian trixie)
echo "deb http://deb.debian.org/debian trixie-backports main non-free-firmware" > /etc/apt/sources.list.d/backports.list
apt update && apt install -t trixie-backports linux-image-powerpc64le linux-headers-powerpc64le firmware-amd-graphics libelf-dev
apt install cmake ninja-build libdrm-dev libnuma-dev xxd clang-19 lld-19 llvm-19-dev libclang-19-dev
# add iommu=novmerge to the kernel command line first (see the note below)
# reboot into the 7.3.x kernel, check /dev/kfd exists

git clone --depth 1 --branch rocm-7.2.4 --filter=blob:none --sparse https://github.com/ROCm/rocm-systems
cd rocm-systems && git sparse-checkout set projects/rocr-runtime projects/rocminfo
P=/path/to/rocm-ppc64le/patches
git am $P/rocr-runtime/000[1-4]*.patch $P/../workarounds/*.patch
git apply --directory=projects/rocr-runtime $P/rocr-runtime/0005*.patch
git apply $P/libhsakmt/*.patch
# 0006 is for newer ROCm (develop / 10.x): amd_sdma_queue.cpp does not exist in 7.2.4
# 64 KiB page kernels also need: git apply --directory=projects/rocr-runtime $P/rocr-runtime-64k/*.patch
cd projects/rocr-runtime
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/rocm-src \
  -DLLVM_DIR=/usr/lib/llvm-19/lib/cmake/llvm -DClang_DIR=/usr/lib/llvm-19/lib/cmake/clang \
  -DTARGET_DEVICES="gfx900;gfx906;gfx908;gfx90a;gfx942;gfx1030;gfx1100;gfx1101;gfx1102;gfx1200;gfx1201"
cmake --build build && cmake --install build
cd ../rocminfo && cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/rocm-src && cmake --build build
LD_LIBRARY_PATH=/opt/rocm-src/lib ./build/rocminfo
```

**GPU freezes with large buffers:** `ppc_iommu_map_sg()` overflows a 32-bit length when a merged mapping passes 4 GiB. This froze the R9700 (EEH) in our tests. Boot with `iommu=novmerge` until the fix is in your kernel: 80 of 80 test rounds were clean with it, and 80 of 80 with the fix. Tested on 64 KiB pages only. [Patch on the kernel list](https://lore.kernel.org/all/20261226-powerpc-iommu-sg-overflow-v1-1-bec6290809e2@elyanlabs.ai/).

## Prior work we build on

- **[Thomas Fitzsimmons (fitzsim)](https://github.com/fitzsim)** got there first. In January 2026 Thomas had an R9700 running HIP and llama.cpp on their own Talos II, and [wrote up the whole journey](https://www.fitzsim.org/blog/?p=797). It is a great read, and it is why we knew where to look. Thomas found, before we did:
  - **The vDSO startup crash.** `rocminfo` segfaulted on POWER because the vDSO has a different name on ppc64. Thomas debugged it and patched it. Our patch 0002 fixes the same bug.
  - **The missing GPU in KFD.** Thomas traced it to VCRAT parsing on non-x86 machines and wrote [a kernel fix](https://github.com/ROCm/amdgpu/pull/205). On the 7.3.4 kernel we did not need that patch.
  - **The page size conflict.** Thomas hit GPU mapping failures on 64 KiB pages and got the card working by switching to 4 KiB.
  - **The `__bf16` build failure in hipBLASLt**, with a workaround.

  Thomas also wrote the original POWER9 half-precision (f16) speedups in ggml, through [whisper.cpp](https://www.fitzsim.org/blog/?p=484), and its PPC64 big-endian support. We are thrilled to have Thomas following along and testing. Thank you!
- **Debian ROCm team** (Christian Kastner, Cordell Bloor and others) carries ppc64el patches for `_mm_pause`, memory barriers and endian detection, marked "not forwarded / needs an expert". 0001 aims to settle those upstream in one place, and covers the doorbell site added since.
- **AMD**: ROCm on ppc64le is tracked in [TheRock#5518](https://github.com/ROCm/TheRock/issues/5518). Its planning RFC notes there is no ppc64le GPU test hardware, and this box can help with that.

## License

Patches to ROCm components are offered under each component's own license (ROCr: NCSA). Everything else in this repository is MIT ([LICENSE](LICENSE)).
