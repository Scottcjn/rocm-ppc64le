# Patch ledger

Every local change in this repository, and where it stands upstream. This is "done" criterion 4 of the
plan: each patch has an upstream PR, an existing upstream fix, or a written reason to stay downstream.

**Checked 2026-12-14 (UTC)** with read-only `gh` against ROCm/rocm-systems (develop `d5e3206bfb`),
ROCm/rocm-libraries (develop `4d15088e86`), llvm/llvm-project and ggml-org/llama.cpp.
"Not on develop" means the develop source was **read** on that date, not built or run.
`rocm-7.2.4` is the tag Debian's 7.2.4 packages are built from (rocm-systems `97f5574f`, 2026-05-19;
rocm-libraries `dabb6df2`, 2026-03-12). `release/rocm-rel-7.2` points at the same commits in both
repositories, so nothing has been added to 7.2.x since the tag.

Classes: **bug fix**, **portability** (builds or runs correctly off x86), **workaround**, **test-only**.
Owner: who has the next step. "Scott posts" means a draft exists or is needed and Scott sends it.

## ROCr runtime and libhsakmt (ROCm/rocm-systems, Debian `rocr-runtime`)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 1 | `patches/rocr-runtime/0001-rocr-add-cpu_arch.h-intent-named-CPU-primitives.patch` | ROCr | x86 intrinsics with no guard (no build off x86); `sync` instead of `lwsync` before device-memory stores on POWER | portability + bug fix | **Superseded in form, open in substance.** Upstream took another route in [rocm-systems #8632](https://github.com/ROCm/rocm-systems/pull/8632) (merged 2026-07-21): `store_fence()` in `utils.h`, which is `_mm_sfence()` = `lwsync` on POWER. Our [#18243](https://github.com/ROCm/rocm-systems/pull/18243) (open, review required) makes `store_fence()` a `sync` on POWER. `cpu_arch.h` itself will not go upstream | Carry as Debian `0021-ppc64el-use-sync-for-device-store-fences.patch` (on top of the team's `0013`). Drop when a release has #18243; then the patch is a backport of it | Waiting on review (#18243) |
| 2 | `patches/rocr-runtime/0002-rocr-skip-vDSO-by-linux-vdso-prefix.patch` | ROCr | `hsa_init()` segfault: the ppc64 vDSO (`linux-vdso64.so.1`) is not skipped | bug fix | **Fixed upstream:** [rocm-systems #8632](https://github.com/ROCm/rocm-systems/pull/8632), commit `194987df`, merged 2026-07-21. Not in `rocm-7.2.4`. [Debian #1156469](https://bugs.debian.org/1156469) open | Backport #8632's `os_linux.cpp` hunk (Debian `0020`, already in the debdiff, upstream form). Drop on rebase to 10.x | None upstream. Debian: debdiff to the team |
| 3 | `patches/rocr-runtime/0003-rocr-order-WC-ring-invalidations-before-read-index-non-x86.patch` | ROCr (intercept queue) | Ring-slot invalidations (device memory) not ordered before the `read_dispatch_id` store on POWER | bug fix (by review, compile-tested only; **unreachable**, see action) | **Not upstream, nothing sent.** develop `intercept_queue.cpp` still does release stores with no fence between the invalidation loop and the `read_dispatch_id` store. Not part of #18243 | **Drop (2026-12-14, by source reading of 7.2.4):** the ring this fences is the intercept queue's own `buffer_` (host `SharedArray`), and the queue is built with flags 0 and `pcie_write_ordering_=false`, so the condition is always false and the stores it orders are not device memory. **Related real candidate:** the barrier-packet writes into the *wrapped* (possibly device-memory) ring at intercept_queue.cpp ~272/~319 check `wrapped->IsDeviceMemRingBuf() && needsPcieOrdering()`; the second call is on the intercept queue (always false), so that fence never fires on any architecture. Probably meant `wrapped->needsPcieOrdering()`. To confirm at run time with the regress-v1 `iq-*` tests before reporting | Upstream report candidate after iq tests run |
| 4 | `patches/rocr-runtime/0004-rocr-use-DeviceStoreFence-for-the-SDMA-doorbell.patch` | ROCr (SDMA) | Intermittent SDMA write-permission fault on large copies: `lwsync` does not order the ring and write pointer against the doorbell | bug fix | **Our PR:** [rocm-systems #18243](https://github.com/ROCm/rocm-systems/pull/18243), open, created 2026-12-11, review required, last activity 2026-12-13 | **Not in the Debian debdiff yet** (the debdiff is from 2026-12-06). Add it as a new quilt patch; carry until #18243 is in a release | Waiting on review. Debian: add to the debdiff |
| 5 | `patches/rocr-runtime/0005-rocr-wait-for-GPU-VA-page-table-updates-backport-6926.patch` | ROCr (KFD driver) | `hipMemMap` / HIP graph memory nodes return before the GPU page-table update is done (GPU page fault or stale data off x86_64) | bug fix | **Fixed upstream:** [rocm-systems #6926](https://github.com/ROCm/rocm-systems/pull/6926) "Use DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT ioctl in hsaKmt map/unmap ops", commit `b58362f6`, merged 2026-06-23. Not in `rocm-7.2.4` (the tag is older than the PR; `fmm.c` at the tag has no syncobj code) | Backport #6926 for 7.2.x (18 files, includes kernel UAPI headers), or carry our 4-file patch if the backport is too large. Drop on rebase to 10.x | Scott: pick #6926 backport or this local patch |
| 6 | `patches/rocr-runtime/0006-rocr-fence-SdmaQueue-doorbell-review-followup.patch` | ROCr (`SdmaQueue::RingDoorbell`) | Same ordering problem as #4 on the newer SDMA queue path | bug fix | **Our PR:** second commit (`cc3ed55d`) of [#18243](https://github.com/ROCm/rocm-systems/pull/18243), open | Not applicable: `amd_sdma_queue.cpp` does not exist in 7.2.4. Needed from 10.x on until #18243 merges | Waiting on review |
| 7 | `patches/rocr-runtime-64k/0026-backport-use-os-pagesize-instead-of-4096.patch` | ROCr | Hard-coded 4096 page size (64 KiB page kernels) | portability | **Fixed upstream:** [rocm-systems #7276](https://github.com/ROCm/rocm-systems/pull/7276), commit `11c9fb65`, merged 2026-07-07. Not in `rocm-7.2.4` | Backport (Debian `0026`, in the debdiff). Drop on rebase to 10.x | None |
| 8 | `patches/rocr-runtime-64k/0027-allow-page-size-alignment-in-system-allocator.patch` | ROCr | `assert(alignment <= 4096)` in the system allocator aborts every HIP program on a 64 KiB page kernel in an assert-enabled build (Debian's) | bug fix | **Our PR:** [rocm-systems #19253](https://github.com/ROCm/rocm-systems/pull/19253), open, created 2026-12-28. develop `runtime.cpp` had `assert(alignment <= 4096)` in `system_allocator_`; the PR asserts against `os::PageSize()`, the way the GPU agent's allocator already does since #7276 | Carry as Debian `0027` until a release has #19253; then it is a backport of it | Waiting on review (#19253) |
| 9 | `patches/libhsakmt/0001-UPSTREAMABLE-libhsakmt-parse-proc-cpuinfo-per-archit.patch` | libhsakmt | POWER9 not recognised (`POWER9 (raw)`), blank CPU names, GenuineIntel fallback on every architecture | bug fix | **Our PR:** [rocm-systems #19256](https://github.com/ROCm/rocm-systems/pull/19256), open, created 2026-12-28 (rebased onto develop e7bc4e283b and re-verified on hardware that day, closing [issue #19263](https://github.com/ROCm/rocm-systems/issues/19263), which the PR-bot policy required and which carries the A/B evidence) | Carry as Debian `0023`. Upstream TODO: one PR for 9–11 | Waiting on review (#19256) |
| 10 | `patches/libhsakmt/0002-UPSTREAMABLE-libhsakmt-find-a-CPU-node-s-NUMA-node-f.patch` | libhsakmt | KFD CPU node index used as the Linux NUMA id (wrong with sparse ids: 0 and 8) | bug fix | **Our PR:** [rocm-systems #19256](https://github.com/ROCm/rocm-systems/pull/19256), open, created 2026-12-28. Note: on Linux 7.4.0 KFD numbers the CPU nodes 0 and 8, so the cache-count symptom no longer reproduces; the bogus lookups against non-existent sysfs nodes do, and the PR says so | Carry as Debian `0024`. Upstream TODO with 9 | Waiting on review (#19256) |
| 11 | `patches/libhsakmt/0003-UPSTREAMABLE-libhsakmt-don-t-log-an-error-for-a-miss.patch` | libhsakmt | 32 error-level log lines for a sysfs file POWER does not have | portability | **Our PR:** [rocm-systems #19256](https://github.com/ROCm/rocm-systems/pull/19256), open, created 2026-12-28 (32 error lines before, 0 after, measured that day) | Carry as Debian `0025`. Upstream TODO with 9 | Waiting on review (#19256) |

## HIP runtime (ROCm/rocm-systems `projects/clr`, Debian `rocm-hipamd`)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 12 | `patches/clr/0001-UPSTREAMABLE-clr-do-not-pick-a-CPU-NUMA-node-the-GPU.patch` | clr | HIP picks the CPU socket the GPU is **not** attached to (0 hops read as distance 0): wrong NUMA node, `isLargeBar=0`, host atomics reported on a link without them | bug fix | **Our PR:** [rocm-systems #19258](https://github.com/ROCm/rocm-systems/pull/19258), open, created 2026-12-28. Rebased onto develop c3cf7747b0 (applies cleanly; #15878 did not conflict) and re-verified on hardware that day: stock picks `cpu agent[1]`, patched picks `cpu agent[0]`, and the GPU's only KFD io_link is `node_to=0`. #15878 only makes `largeBar_` follow the selection, so the root cause stood | Carry as Debian `0031`. Upstream TODO: PR against develop | Waiting on review (#19258) |
| 13 | `debian/rocm-hipamd/…debdiff`: refresh of the team's `0017-fix-memory-barriers-for-arm64-and-ppc64.patch` | clr (Debian patch) | The team's patch uses `eieio` at two device-store sites; changed to `sync` | bug fix (by review; the two sites were not shown to run) | **Debian-only.** `0017` is the team's own patch (Forwarded: no). GitHub code search finds no `eieio` in rocm-systems, so there is nothing to change upstream | Send with the rocm-hipamd debdiff; ask the team whether editing `0017` in place is acceptable | BTS submission drafted 2026-12-29 (states plainly that the two eieio sites were not shown to misbehave), awaiting Scott's send |

## rocBLAS and hipBLASLt (ROCm/rocm-libraries)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 14 | `patches/rocblas/0001-Tensile-take-the-offload-bundle-host-triple-from-the.patch` | rocBLAS Tensile | Nothing (withdrawn 2026-12-06): clang's own HIP driver writes the same `host-x86_64` bundle entry on ppc64le | n/a (withdrawn) | **Stays downstream, not to be sent.** Kept for the record only | **Drop.** It is still in `debian/rocblas/rocblas-debian-ppc64el.diff` as `tensile-host-triple-from-toolchain.patch`; remove it there | Scott: remove from the Debian diff |
| 15 | `patches/rocblas/0002-Keep-32-64-bit-GEMMs-on-Tensile-for-gfx1200-gfx1201-.patch` | rocBLAS | With hipBLASLt enabled, f32 GEMM on gfx1201 goes to slower hipBLASLt kernels (12.5 vs 21.7 TFLOPS at n=4096) | workaround (performance) | **Not upstream, nothing sent.** develop `useHipBLASLt()` has no gfx120x rule, and the gfx950 rule the patch copies is gone (develop sends every type to hipBLASLt on gfx950). Needs a fresh measurement on develop before anything is proposed. Related open issue: [rocm-libraries #14828](https://github.com/ROCm/rocm-libraries/issues/14828) (gfx1201 FP32 default solution slow) | No effect in Debian today (`BUILD_WITH_HIPBLASLT=OFF`). Carry only if hipBLASLt is turned on | Scott: decide after a develop measurement |
| 16 | `logs/blas-relink/rocblas-large-n/pr16116-gfx1201/queue20/pr16116-backport-7.2.4.diff` | rocBLAS | Wrong `gemm_ex` results when a Tensile GEMM needs more than 65,536 macro tiles along n | bug fix (silent wrong results) | **Upstream PR by AMD:** [rocm-libraries #16116](https://github.com/ROCm/rocm-libraries/pull/16116), open, approved 2026-11-27, merge held by the rocBLAS maintainers. Tested here on gfx1201 (fixes the Tensile path) | Backport once merged (host code only, one file plus a re-indent). Until then: carry the backport, or document the limit | Scott posts the test comment (`talos-drafts/pr16116-comment-gfx1201.md`); then waiting on merge |
| 17 | `patches/hipblaslt/0001-tensilelite-take-the-offload-bundle-host-triple-from.patch` | hipBLASLt tensilelite | Nothing (withdrawn, same reason as 14) | n/a (withdrawn) | **Stays downstream, not to be sent** | **Drop** | None |
| 18 | `patches/hipblaslt/0002-tensilelite-do-not-require-rocm-smi-to-build-librari.patch` | hipBLASLt tensilelite | 7.2.4 library build aborts when `rocm-smi` is not installed | workaround (build) | **Not sent; looks obsolete on develop.** The error string `Failed to locate rocm-smi` is no longer in rocm-libraries (code search); tensilelite was restructured and now has amd-smi tests. Which change removed it was not identified | Not needed in Debian (`rocm-smi` 7.2.4 exists on ppc64el). Stays a local from-source build aid for 7.2.4 | None |
| 19 | *(no local patch yet)* hipBLASLt gfx12 large-grid fix | hipBLASLt | f16→f32 `gemm_ex` through hipBLASLt is wrong past the same 65,536-tile boundary in 7.2.4 ([#13243](https://github.com/ROCm/rocm-libraries/issues/13243), closed 2026-12-03) | bug fix (silent wrong results) | **Fixed upstream on develop:** [rocm-libraries #2681](https://github.com/ROCm/rocm-libraries/pull/2681), commit `507afd7d`, merged 2025-12-19. **Not in 7.2.x:** the `rocm-7.2.4` tag commit `dabb6df2` is "Revert #5146 - missing dependency #2681" | Only matters if Debian enables hipBLASLt on gfx12: then backport #2681 (not attempted here) together with 16 | Open: nobody has tried the backport |

## rocSPARSE (ROCm/rocm-libraries)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 20 | `patches/rocsparse/0001-clients-only-pass-mfma-on-x86.patch` | rocSPARSE clients | `-mfma` passed on every architecture; all 327 client objects fail on ppc64le | portability | **Already fixed upstream:** [rocm-libraries #8298](https://github.com/ROCm/rocm-libraries/pull/8298) "[rocsparse] Guard x86-only compile option", commit `82317b80`, merged 2026-06-17. Not in `rocm-7.2.4`. Patch header updated to `Forwarded: not-needed` (equivalent backport) | Backport #8298 instead of our variant (same effect; upstream tests `MATCHES "x86_64"`). Drop on rebase to 10.x. Nothing to send | none (header and README fixed 2026-12-14) |

## LLVM (llvm/llvm-project, Debian `llvm-toolchain-22`)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 21 | `patches/llvm-local/0002-ppc-bf16-round-via-libcall-LOCAL.diff` | LLVM PowerPC | float→`__bf16` truncates instead of rounding to nearest even (on top of AMD's bf16 enablement) | bug fix, on a base that is not upstream | **Stays local for now.** Its base, [llvm #208598](https://github.com/llvm/llvm-project/pull/208598), was closed unmerged 2026-07-21. Successor: [llvm #221536](https://github.com/llvm/llvm-project/pull/221536) "[PowerPC] Legalize scalar bfloat operations and conversions", open; it sets `FP_TO_BF16` to Expand, the path this patch replaces, so it needs the same rounding check. Related, ours: [llvm #249287](https://github.com/llvm/llvm-project/issues/249287) (compiler-rt sNaN), open | Do not send to Debian. Consequence: anything that needs host `__bf16` on ppc64el (hipCUB's `amd_hip_bf16.h` static_assert, rocBLAS bf16 clients) cannot build with Debian's clang-22 | Scott posts: rounding test result as a review comment on #221536 |
| 22 | `patches/llvm-local/0003-backport-clang-Float16-constants-as-half.patch` | clang CodeGen | `_Float16` constants emitted as `i16` → PowerPC instruction-selection crash ([llvm #168727](https://github.com/llvm/llvm-project/issues/168727), still open) | bug fix (compiler crash) | **Fixed upstream on main:** [llvm #207212](https://github.com/llvm/llvm-project/pull/207212), commit `d2b6f839`, merged 2026-07-06. Not in release/22.x; no 22.x backport PR found. Debian clang 23.1.7 has it | Backport into `src:llvm-toolchain-22` (this patch, with its lit test), or build the clients with clang-23. Blocks: rocBLAS clients ([Debian #1121021](https://bugs.debian.org/1121021)), rocSPARSE clients (crash reproduced here; hipSPARSE clients are built with the patched clang for the same reason), rocFFT clients ([Debian #1120438](https://bugs.debian.org/1120438), open; reproduced here 2026-12-14: PowerPC ISel crash in `set_input<_Float16>` / `generate_random_interleaved_data<_Float16>` with clang 22.1.8) | Scott posts: the comment on #168727 asking for a 22.x backport (`talos-drafts/llvm-168727-comment-rocsparse.md`); Debian: bug against llvm-toolchain-22 |

## ggml: llama.cpp, stable-diffusion.cpp (outside ROCm and Debian ROCm packaging)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 23 | `patches/llama.cpp/0001-UPSTREAMABLE-ggml-hip-compile-with-fsigned-char-so-c.patch` | ggml-hip | Quantized MMQ kernels wrong on hosts where `char` is unsigned (ppc64le, aarch64 Linux, s390x) | bug fix | **Not upstream, nothing sent** (no PR or issue found in ggml-org/llama.cpp) | None (not a Debian ROCm package) | Scott posts |
| 24 | `patches/llama.cpp/strided-broadcast/0001-ggml-cuda-use-strided-batched-GEMM-when-src0-is-a-si.patch` | ggml-cuda/hip | Broadcast matmul sent as pointer-array batched GEMM, which rocBLAS runs on a generic fallback kernel on gfx1201 | workaround (performance) | **Not upstream, nothing sent** | None | Scott posts (CUDA performance numbers still missing) |
| 25 | `patches/llama.cpp/strided-broadcast/0002-ggml-hip-avoid-pointer-array-batched-GEMM-for-GQA-br.patch` | ggml-hip | Same, for GQA-style broadcast | workaround (performance) | **Not upstream, nothing sent** | None | Scott posts, with 24 |
| 26 | `patches/stable-diffusion.cpp/0001-ggml-cuda-strided-broadcast-src0.diff` | stable-diffusion.cpp vendored ggml | Same change as 24 for the vendored copy | workaround (performance) | **Stays downstream:** vendored ggml; it arrives when 24 lands in ggml and stable-diffusion.cpp syncs | None | None |

## Workarounds, tests and tools (stay local)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 27 | `workarounds/rocr-drop-gfx950-for-clang19.patch` | ROCr build | Builds ROCr's built-in GPU kernels without gfx950/gfx1153 when the system clang is 19 | workaround | **Stays downstream.** Reason: only needed with clang ≤ 19; Debian builds rocr-runtime with a newer clang | None; not in the debdiff | None |
| 28 | `tools/rocblas-smoke.cpp` NaN/Inf fix (commit `0a996ae`) | our smoke test | The checker could pass NaN outputs (`fmax` drops NaN); now non-finite = failure, with a self-test | test-only | **Stays downstream:** our own tool, nothing upstream to fix | None (candidate for the autopkgtest later) | None |
| 29 | gfx1310→gfx1200 kernel-slot hack in the `rocr-upstream-*` builds (Talos only, not in any patch) | regression matrix | Lets develop ROCr build its built-in kernels with the local clang | test-only | **Stays downstream:** exists only to build develop ROCr for the matrix | None | None |

## Debian packaging changes (go to the Debian ROCm team, not to AMD)

| # | Patch | Component | What it fixes | Class | Upstream status | Action for Debian 7.2.x | Owner |
|---|---|---|---|---|---|---|---|
| 30 | `debian/rocblas/rocblas-debian-ppc64el.diff` | rocblas packaging | `ppc64el` in four `Architecture:` lines, `libclang-rt-22-dev [ppc64el]`, compiler-rt builtins in `d/rules` | portability (packaging) | Debian-only. ppc64el was removed in [Debian #1122634](https://bugs.debian.org/1122634) "until we have evidence" | Send with test evidence after 22 is solved (clients need it). Remove patch 14 from it first | Scott posts (Debian) |
| 31 | `debian/hipblas/hipblas_7.2.4-1~exp2~ppc64el1.debdiff` | hipblas packaging | `ppc64el` added; solver API and its 52 symbols off on ppc64el (rocsolver not packaged there) | portability (packaging) | Debian-only | Send; open question for the team: is hipblas without the solver API acceptable | BTS submission drafted 2026-12-29 (with the quick/precheckin/bench/lintian results), awaiting Scott's send |
| 32 | `debian/roctracer/roctracer_7.2.4-1~exp2~ppc64el1.debdiff` | roctracer packaging | `ppc64el` re-added (rocblas build-depends on `libroctx-dev`) | portability (packaging) | Debian-only | Send first; rocblas is BD-uninstallable on ppc64el without it (its BD on `libroctx-dev` has no architecture qualifier, although rocblas itself needs no source change: its CMake drops roctx when the headers are absent, so qualifying the BD is the alternative fix) | BTS submission drafted 2026-12-29, awaiting Scott's send |

The `rocr-runtime` and `rocm-hipamd` debdiffs are not separate rows: their quilt patches are rows 1–3,
7–13 (Debian `0020`–`0027`, `0031`, and the `0017` refresh).

## Count

32 rows.

| Group | Rows | Count |
|---|---|---|
| Our upstream PR, open (#18243) | 1 (the `sync` part), 4, 6 | 3 |
| Existing upstream fix or AMD PR; backport for 7.2.x | 2, 5, 7, 16 (PR still open), 19, 20, 22 | 7 |
| Needs upstream work, nothing sent yet | 3, 8, 9, 10, 11, 12, 15, 21, 23, 24, 25 | 11 |
| Stays downstream (withdrawn, local-only, test-only, or Debian packaging) | 13, 14, 17, 18, 26, 27, 28, 29, 30, 31, 32 | 11 |

None of our own patches is merged upstream yet.

## Gaps found while building this ledger

- ~~Rows 5 and 6 are not in the repository.~~ Fixed 2026-12-14: added as `patches/rocr-runtime/0005` and `0006`.
- **Row 4 is not in the Debian debdiff** (the debdiff predates it). Neither is row 5.
- ~~Row 20 duplicates an upstream fix~~ (#8298). Header and README now say so (2026-12-14).
- **Row 14 is still inside the Debian rocblas diff** although it was withdrawn.
- The `keep-32-64-bit-gemm-on-tensile-for-gfx120x.patch` that BUILD-STATUS.md lists for rocblas is not in
  `debian/rocblas/rocblas-debian-ppc64el.diff` (that file only carries the host-triple patch).
- `bind_mem_to_numa()` in libhsakmt `fmm.c` (KFD index ×8 on ppc64) has no patch yet; it is listed in the
  README as open and was not re-checked on develop.
- Not covered here: the two ggml-cpu POWER9 patches on the Talos (`/root/bringup/hybrid/`); they belong to
  the llama-cpp-power8 work, not to this repository.

## Open upstream TODOs, ranked by impact

1. **Get rocm-systems #18243 reviewed and merged** (rows 1, 4, 6). Intermittent GPU faults on large copies
   on every POWER host; it also settles the `sync` vs `lwsync` question for all `store_fence()` sites.
2. **libhsakmt PR** (rows 9–11, plus `bind_mem_to_numa()`): wrong CPU topology on every POWER machine,
   and no cache info for the second socket. Nothing sent yet.
3. **clr NUMA PR** (row 12): wrong socket, `isLargeBar=0` and host atomics reported on a link that has
   none. Rebase onto develop after #15878 and re-test first.
4. **ROCr system-allocator assertion** (row 8): one line; without it an assert-enabled build aborts every
   HIP program on Debian's default 64 KiB page kernel.
5. **Large-n wrong results** (rows 16, 19): post the gfx1201 test comment on #16116, and ask AMD for #2681
   on the 7.2 branch (hipBLASLt path). Silent wrong results, but only at very large n.
6. **llvm #168727** (row 22): ask for #207212 on release/22.x; it blocks the rocBLAS, rocSPARSE/hipSPARSE
   and rocFFT clients on ppc64el with clang-22.
7. **Intercept-queue fence** (row 3): needs a test that uses interceptor queues with a device-memory
   ring before it is worth a PR.
8. **PowerPC `__bf16` rounding** (row 21): review comment on llvm #221536 with the 2³² float test.
9. **hipBLASLt kernel choice at m = 512 / 1024 on gfx1201** (no patch; issue draft in
   `talos-drafts/rocblas-issue-m512-kernel-choice.md`) and the f32 routing question (row 15). Performance only.
10. **ggml** (rows 23–25): `-fsigned-char` for ggml-hip is a correctness fix for every unsigned-char
    host; the strided-broadcast pair is performance. Outside the Debian goal, so last.
