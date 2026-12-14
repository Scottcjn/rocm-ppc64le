# Hardware regression matrix v0 (2026-12-13)

R9700 (gfx1201) on POWER9, Debian kernel 7.3.4+deb13-powerpc64le-64k (**64 KiB pages**; corrected 2026-12-14, an earlier version of this file said 4 KiB — see env.txt in each run), HIP = clr 7.2.4 + NUMA patch, rocBLAS 7.2.4.
Runner: [tools/regress/regress-v0.sh](../../../tools/regress/regress-v0.sh). ROCr builds: [ROCR-LEGEND.txt](ROCR-LEGEND.txt).
Raw CSVs and per-test logs are in the two timestamped directories.

| test | vawait-base | vawait | hwsync | upstream-base | upstream-fix | upstream-fix2 |
|---|---|---|---|---|---|---|
| props | PASS | PASS | PASS | PASS | PASS | PASS |
| vadd | PASS | PASS | PASS | PASS | PASS | PASS |
| stress-sys | PASS | PASS | PASS | PASS | PASS | PASS |
| stress-dev | PASS | PASS | PASS | FAIL¹ | FAIL¹ | FAIL¹ |
| stress-devkernarg | PASS | PASS | PASS | PASS | PASS | PASS |
| memcpy-rt | PASS | PASS | PASS | PASS | PASS | PASS |
| vmm-128k | FAIL | PASS | PASS | PASS | PASS | PASS |
| vmm-2m | FAIL | PASS | PASS | PASS | PASS | PASS |
| graph-B | FAIL | PASS | PASS | PASS | PASS | PASS |
| graph-H | PASS | PASS | PASS | PASS | PASS | PASS |
| rocblas-smoke | PASS | PASS | PASS | PASS | PASS | PASS |

- **VA page-table wait:** `vawait-base` (7.2.4 without it) fails the VMM map-then-launch loop and the graph probe
  (`illegal memory access` at iteration 20); `vawait` (with our wait) and every develop build pass. Upstream develop has
  the same fix as rocm-systems #6926 (merged 2026-06-23, not in the 7.2.4 tag), so for 7.2.x it is a backport.
- ¹ **stress-dev on develop ROCr:** dispatch stress with the AQL ring in device memory segfaults inside clr 7.2.4's
  `hipStreamCreateWithFlags` with all three develop ROCr builds and passes with all 7.2.4 builds. This mixes HIP 7.2.4
  with develop ROCr, which is not a supported pair, so it is **inconclusive**, not a develop regression. Needs a develop clr build to settle.
- `rocblas-smoke` includes the checker self-test (NaN/Inf outputs must fail).
