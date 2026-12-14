# ROCm ppc64el Debian packaging: build status

Date: 2026-12-06. Box: Raptor Talos II (2x POWER9), Radeon AI PRO R9700 (gfx1201), Debian trixie host,
kernel `7.3.4+deb13-powerpc64le-64k` (64 KiB pages). All builds ran in the sid chroot `/srv/sid-rocm`
(sid + experimental), `nice -n 19`, `parallel=8`. GPU runs took `/root/bringup/BENCH.lock`.
Nothing was installed system-wide from these builds: the `.deb`s were unpacked with `dpkg-deb -x` into
scratch prefixes and used through `LD_LIBRARY_PATH`. Nothing was pushed, filed or committed.

Base versions are the **archive's experimental 7.2.4** packages (`apt-get source`), as the plan asks.
The 10.2 rebase is noted at the end and was not done.

Work trees on the box (inside the chroot): `/root/debpkg/<source>/` (host path `/srv/sid-rocm/root/debpkg/`).
Files here: `packages/<source>/` holds the source debdiff against the archive version, the new
`.dsc` + `.debian.tar.xz`, `.changes`, `.buildinfo`, lintian output, test logs, and `new/debian/`
(the changed `patches/`, `changelog`, `control`, `rules`, for reading without unpacking).

## Summary

| Source | New version (UNRELEASED) | Built | Run on the GPU | lintian |
|---|---|---|---|---|
| rocr-runtime (includes libhsakmt) | 7.2.4+dfsg-1~exp2~ppc64el1 | **yes**, `dpkg-buildpackage -us -uc -b` | **yes**: rocminfo, HIP vectorAdd, dispatch stress (both ring modes), memcpy round trips | binary: clean. source: 1 E + 2 W, none from the new patches (below) |
| rocm-hipamd (clr) | 7.2.4-1~exp3~ppc64el1 | **yes**, `-b` | **yes**: same HIP tests on the new ROCr, plus `HIP_FORCE_DEV_KERNARG=1` stress | binary: 6 W, all in files this change does not touch. source: 2 W (NMU) |
| rocblas | 7.2.4-1~exp2~ppc64el1 | **test build only**: 2 GPU targets, no clients, no docs, `-d` (details below) | **yes**: 37-check smoke test, 0 failures | binary: 1 W. source: below |
| hipblas | 7.2.4-1~exp2~ppc64el1 | **yes**, `-B` (solver API off on ppc64el) | **yes**: installed debs, hipblas-test quick 43,739 + pre_checkin 2,460, 0 failures | binary: 0 tags (`-I --pedantic`) |
| hipblaslt | not changed | no | no | - |
| llvm-toolchain-22 | not changed | no | no | - |

## rocr-runtime 7.2.4+dfsg-1~exp2~ppc64el1

New quilt patches, all with DEP-3 headers, numbered after the team's last patch (0019):

| Patch | What | Origin |
|---|---|---|
| `0020-backport-skip-ppc64-vdso-in-tools-lib-scan.patch` | vDSO segfault in `hsa_init()` (Closes: #1156469) | backport of the `os_linux.cpp` hunk of upstream rocm-systems #8632 (commit 194987df), final upstream form (`string_view`, `vdso64.so` or `vdso.so`). Not our `linux-vdso` variant |
| `0021-ppc64el-use-sync-for-device-store-fences.patch` | `sync` instead of `lwsync` before packet headers and the doorbell | ours. Forwarded: no |
| `0022-ppc64el-fence-intercept-queue-invalidations.patch` | intercept queue fence | ours. Forwarded: no. Compile-tested only |
| `0023`, `0024`, `0025` `libhsakmt-*` | /proc/cpuinfo per architecture, sparse NUMA ids, no error for `physical_line_partition` | ours, unchanged code. Forwarded: no |
| `0026-backport-use-os-pagesize-instead-of-4096.patch` | page size | backport of upstream rocm-systems #7276 (commit 11c9fb65). **New, not in our repo** |
| `0027-allow-page-size-alignment-in-system-allocator.patch` | one assertion | ours. Forwarded: no. **New, not in our repo** |

**How the fence patch was reconciled with Debian's patches.** The 7.2.4 package has no `eieio`
(that was 6.4.3). It has `0013-fix-arm64-x86-intrinsics.patch`, which gives every non-x86
architecture `std::atomic_thread_fence(release)`, and that is `lwsync` on POWER. `0021` is applied **on
top of** `0013` and does not replace it: it adds `rocr::DeviceStoreFence()` to `utils.h` (sfence on x86,
`sync` on POWER, the same release fence as `0013` elsewhere) and uses it at the seven sites. amd64 and
arm64 code is unchanged. Our upstream-intended `cpu_arch.h` patch (which also changes arm64 to `dsb st`
and replaces the `_mm_pause` patch) was **not** used, because it would change arm64 with no arm64 test.
`0022` is limited to POWER for the same reason (the repo version covers all non-x86).
Check: the built library has 260 `hwsync` instructions, the archive library 246.

**New finding: Debian's ROCr aborts every HIP program on a 64 KiB page kernel.** The Debian build
keeps assertions on (our from-source build used Release, so we never saw it). With only patches
0020-0025, rocminfo worked but HIP vectorAdd, stress and memcpy all died with
`runtime.cpp:216: Assertion 'alignment <= 4096' failed`. Upstream #7276 fixes the same assertion in the
GPU agent but not this one (upstream `develop` still has it on 2026-12-06), so two patches were needed:
the upstream backport (0026) and a one-line fix of ours (0027). 0027 should go upstream.

**Tests run** (logs in `packages/rocr-runtime/`):

- `rocminfo-test.txt`: archive `libhsa-runtime64-1 7.2.4+dfsg-1~exp1` segfaults (exit 139,
  `segfault (11) at 2d8` in dmesg). The new library: exit 0, lists gfx1201 "AMD Radeon AI PRO R9700",
  64 CUs, and both CPU agents as "POWER9" with cache info. With `HSAKMT_DEBUG_LEVEL=7`: no
  "GenuineIntel", no "Fail to get cpu* dirs", "CPU node 1 ... is NUMA node 8".
- `hip-on-debian-rocr-test.txt`: new ROCr + the **archive** `libamdhip64-7 7.2.4-1~exp2`:
  vectorAdd 64M floats 0 mismatches; stress 200k + 4x50k dispatches x 3 rounds, AQL ring in system
  memory and in device memory, 0 state mismatches; memcpy round trips 1 MB to 1 GB byte-exact.
- The package's own test suite (`libhsa-runtime64-tests`, rocrtst) is amd64-only in d/control and was
  not built or run.

**lintian** (`lintian -I --pedantic`): binary `.changes` no tags. Source: `E: varies-content-with-nocheck
[debian/control:60]` is in the archive package already (the tests package stanza); `W: no-nmu-in-changelog`
and `W: source-nmu-has-incorrect-version-number` are because the changelog author is not an Uploader and the
version has the `~ppc64el1` suffix; a team upload with a normal version removes both. `I:
patch-not-forwarded-upstream` for 0021-0025 and 0027 is true and is the next step.

**Left to do:** send 0021-0025 and 0027 upstream and put the PR URLs in `Forwarded:`; real e-mail
address for the changelog and `Author:` lines (see "For Scott"); `bind_mem_to_numa()` in `fmm.c` is still
open (README); 4 KiB page kernel not re-tested with these packages; arm64/amd64 not built here.

## rocm-hipamd 7.2.4-1~exp3~ppc64el1

- `0031-do-not-pick-a-cpu-numa-node-the-gpu-has-no-link-to.patch`: our clr patch, unchanged code.
- `0017-fix-memory-barriers-for-arm64-and-ppc64.patch` (Cordell Bloor's, Forwarded: no) **refreshed in
  place**: the two `eieio` become `sync`; the reason and a dated note are in its header. arm64 and x86
  lines are untouched.

**Tests** (`packages/rocm-hipamd/hip-test.txt`), new ROCr + new HIP, both from scratch prefixes:

- `props`: archive HIP gives `isLargeBar=0 hostNativeAtomicSupported=1`; new HIP gives
  `isLargeBar=1 hostNativeAtomicSupported=0` (correct: 32 GB BAR, no PCIe atomics on this root port).
- vectorAdd PASS; stress PASS in four configurations (ring in system / device memory, each with and
  without `HIP_FORCE_DEV_KERNARG=1`); memcpy round trips PASS.
- Not shown: that the two `0017` sites ran. They need the `DeviceKernelArgsReadback` mode / graph
  readback, and the log does not say which kernel-argument mode HIP chose. The `eieio` to `sync` change is
  by review.
- OpenCL (`rocm-opencl-icd`) built, not run. `override_dh_auto_test` is empty in the package.

**lintian:** source 2 W (the same NMU pair). Binary 6 W: `shared-library-lacks-prerequisites`
(libhiprtc-builtins), `link-to-shared-library-in-wrong-package` (libamdocl64), `debug-file-with-no-debug-symbols`,
and three `mismatched-override`. None is in a file this change touches; whether the archive ppc64el build
has the same six was not compared.

**Left to do:** upstream PR for the NUMA patch and for the same `sync` change; ask the team whether they
accept editing `0017` in place.

## rocblas 7.2.4-1~exp2~ppc64el1

Applied the draft properly to the archive packaging: `ppc64el` added to the four arch-dependent
binaries, `libclang-rt-22-dev [ppc64el]`, the compiler-rt builtins rule in `d/rules`, and two patches
with DEP-3 headers (named in the team's unnumbered style): `tensile-host-triple-from-toolchain.patch`
and `keep-32-64-bit-gemm-on-tensile-for-gfx120x.patch` (rocblas 0002; no effect in Debian today because
the package is built with `BUILD_WITH_HIPBLASLT=OFF`).

Dry run: `dpkg-source -b` OK. `dpkg-checkbuilddeps -B` in the chroot: only
**`libroctx-dev (>= 7.2.0~)` is missing, and it cannot be installed on ppc64el**: roctracer 7.2.4 in
experimental dropped ppc64el, so only 6.4.1 exists. **rocblas is BD-uninstallable on ppc64el until
roctracer is re-added.** That is a new ordering fact for the plan (roctracer before rocblas).

**Update 2026-12-06: roctracer fixed.** `roctracer 7.2.4-1~exp2~ppc64el1` adds `ppc64el` to the two
`Architecture:` lines (`packages/roctracer/`, debdiff is 2 lines + changelog). It builds with
`dpkg-buildpackage -b` in under a minute, lintian clean, and a C program calling `roctxMarkA` /
`roctxRangePushA` / `roctxRangePop` links against `-lroctx64` and runs. With it installed in the chroot,
`dpkg-checkbuilddeps -B` for rocblas passes, so rocblas no longer needs `-d`. hipblas still needs
`librocblas-dev` (ours) and `libhipblas-common-dev (>= 7.2.0~)`.

**Test build: yes, with limits that must be read.** `dpkg-buildpackage -us -uc -B -d` succeeded
(27 min) and produced `librocblas5`, `librocblas-dev` and the dbgsym package. It is **not** an archive-shaped
build:

- GPU targets restricted with the packaging's own switch: `ROCM_TARGET_ARCH_FIXED="gfx1100 gfx1201"`
  (gfx1100 added only because a gfx1201-only build fails in `dh_install`, point 2 below; that first
  attempt compiled to 100% in 12 min, log `build-gfx1201-only.log` on the box).
- `DEB_BUILD_PROFILES="noinsttest nocheck"`, `DEB_BUILD_OPTIONS="nocheck nodoc"`: **no test or bench
  clients, no docs, no arch-all packages.** The `d/rules` compiler-rt hunk is therefore only
  exercised at configure time, not by a client link.
- `-d`: built against `libroctx-dev 6.4.1`, not the required 7.2.
- Tensile ignores `parallel=8` and started 64 threads; I pinned the build to 8 cores with `taskset`
  part-way through the second run. The first run was not pinned.

**Run on the GPU** (`packages/rocblas/rocblas-smoke-test.txt`): the 37-check smoke test
(`tools/rocblas-smoke.cpp`, existing binary) against the three Debian-built packages from scratch
prefixes (rocblas + rocm-hipamd + rocr-runtime, `ROCBLAS_TENSILE_LIBPATH` pointing at the unpacked
kernels): **37 checks, 0 failures** (sgemm NN/NT/TN/TT to 1024, hgemm, bf16 gemm_ex, sgemv, strsm).
`rocblas-test` did not run (no clients). The assembly bundles list
`host-powerpc64le-unknown-linux-gnu` + `hipv4-amdgcn-amd-amdhsa--gfx1100` (the Tensile patch at work).

**lintian:** binary: one W, `unknown-field X-Rocm-Gpu-Architecture` on the dbgsym package (the team's
own field). Source: see `lintian-source.txt`.

**Left to do:** roctracer on ppc64el; llvm fix, then a build with clients and `rocblas-test`; a full
target list build (hours); gfx12xx in pkg-rocm-tools; the arch-all packages.

Things a reviewer should know:

1. **Debian's target list has no gfx12xx.** `rocm-target-arch` (pkg-rocm-tools 0.9.9, sid) gives
   gfx803 900 906 908 90a 1010 1030 1100 1101 1102. A real archive build would not contain kernels for
   the R9700 at all. gfx1200/gfx1201 have to be added to pkg-rocm-tools' list for this card to work.
2. **rocBLAS 7.2.4 has no assembly kernels for gfx1201**, only the "fallback" source kernels. A
   gfx1201-only build therefore produces no `*.co` files and `dh_install` fails on
   `usr/lib/*/rocblas/*/library/*.co` in `d/librocblas5.install`. Not a ppc64el problem; it only
   shows with a restricted target list.
3. **The Tensile host-triple patch: its stated reason is weaker than the README says.** The build log
   shows clang's own HIP driver writing `-targets=host-x86_64-unknown-linux-gnu,hipv4-...` on ppc64el
   (clang hard-codes that host entry for HIP bundles). So after the patch, Tensile's assembly bundles
   say `host-powerpc64le-...` while clang's source-kernel bundles still say `host-x86_64-...`. The
   runtime reads only the `hipv4-*` entries either way. I kept the patch because the task asked for
   it, but I would not send it to Debian as it is; decide upstream first, or drop it.
4. **Test clients:** stock clang-22 still crashes on them (llvm#168727, Debian #1121021), so a ppc64el
   build with clients needs the llvm fix first. The test build here used `noinsttest nocheck`.
5. Tensile's link of the gfx1201 source kernels took the box to about 23 GB used at `parallel=8`.

## hipblas 7.2.4-1~exp2~ppc64el1

Changes: `ppc64el` on the four arch-dependent binaries, `librocsolver-dev [!ppc64el]`, solver API
and solver tests off on ppc64el in `d/rules`, and the 52 solver symbols in `libhipblas3.symbols`
tagged `(arch=!ppc64el)` (the first build failed in `dh_makeshlibs` on exactly those 52; the list is
the `+#MISSING` lines of that log). Debdiff: [`hipblas/`](hipblas/).

Built 2026-12-06 in the sid chroot, `dpkg-buildpackage -B`, `nocheck` (the package's own GPU test
step would have run without our GPU lock). Build deps: `libhipblas-common-dev 7.2.4-1~exp1` from
experimental (already built for ppc64el there), our `librocblas-dev` (the test build above), our
`libroctx-dev`. Seven debs (library, -dev, -tests, -bench, three dbgsym). lintian `-I --pedantic` on
the binary .changes: no tags. Source package rebuilt from a clean copy, `dpkg-source` OK.

Tests, from the **installed packages** (ldd: `libhipblas.so.3` and `librocblas.so.5` from `/usr/lib`),
on the R9700, our ROCr + clr:

| Run | Result |
|---|---|
| `hipblas-test --gtest_filter=*quick*-*known_bug*` | 43,739 passed, 0 failed (121 s) |
| `hipblas-test --gtest_filter=*pre_checkin*-*known_bug*` | 2,460 passed, 0 failed |
| `hipblas-bench` sgemm f32 4096^3, `-v 1` | 13,445 GFLOPS, norm error 3.0e-6 |

`libhipblas3-tests-data` is arch:all and not produced by `-B`; the archive's 7.2.4-1~exp1 copy was
installed, its `hipblas_gtest.data` is byte-identical to the one our build produced. pre_checkin
prints 34 `hipErrorOutOfMemory` lines from `hipGetLastError`, all in `bad_arg` tests that pass; not
investigated. Open question for the team still stands: is hipblas without the solver API acceptable
on ppc64el until rocsolver builds there?

### rocblas-test on the same box (library built with hipBLASLt, not the package)

`*quick*-*known_bug*`: 379,512 passed, 0 failed. A focused set: 82,079 passed, 0 failed.
`*pre_checkin*-*known_bug*` aborts in `pre_checkin_blas1_graph_check_f32_r_20000_1` for asum and
nrm2 (3/3). Cause, as far as we can tell: HIP graph memory nodes use virtual-memory mapping
(`HIP_MEM_POOL_USE_VM=1`), ROCr maps through `amdgpu_bo_va_op` and does not wait for the page-table
update, and off x86_64 amdgpu updates compute page tables with the copy engine (asynchronously), so
kernels can run before the mapping exists (GPU page fault). A plain HIP VMM test (`hipMemMap` then a
kernel, in a loop) faults within 1-36 iterations; with a 1 ms gap it does not fault but returns wrong
data. `HIP_MEM_POOL_USE_VM=0` makes the rocBLAS graph test pass. Not ppc64el-specific in principle
(any non-x86 host); not yet checked on x86.

**Update 2026-12-14: already fixed upstream, so this is a backport for 7.2.x.** rocm-systems #6926
("Use DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT ioctl in hsaKmt map/unmap ops", merged 2026-06-23) waits for the
page-table update; it is not in the `rocm-7.2.4` tag. With a 7.2.4 ROCr that carries the wait (our own
4-file patch, same idea) the VMM and graph tests pass on the 64 KiB-page kernel (not yet re-run on 4 KiB), and the full pre_checkin
passes with HIP defaults: 238,606 passed, 0 failed (`logs/regress/2026-12-13/MATRIX.md`,
`logs/blas-relink/precheckin-724-vmpool`). Neither the #6926 backport nor our patch is in the
rocr-runtime debdiff yet. Every patch and its upstream state: [PATCH-LEDGER.md](PATCH-LEDGER.md).

## hipblaslt (not changed, not built)

Checked against the archive source `7.2.4+dfsg-1~exp1`:

- Our `0001-tensilelite-take-the-offload-bundle-host-triple...` applies with `-p1` (dry run). The same
  doubt as rocblas point 3 applies to it.
- `0002-...do-not-require-rocm-smi...` also applies, but Debian does not need it: `rocm-smi` and
  `librocm-smi-dev` 7.2.4 exist on ppc64el.
- Needed: `ppc64el` in four `Architecture:` lines; rocblas first (`librocblas-dev`); gfx1201 in the
  target list (d/rules filters `rocm-target-arch` output). Missing build-deps in the chroot today:
  ccache, libblis-dev, libboost-all-dev, libhipblas-common-dev 7.2, librocblas-dev 7.2, python3-all,
  python3-distro, python3-simplejson, python3-ujson, python3-yappi, rocm-smi 7.2.
- AMD's `-mno-avx` guard (rocm-libraries #14514, from the plan) was not checked against 7.2.4.
- Large n on 7.2.x (added 2026-12-14): hipBLASLt 7.2.4 gives wrong f16->f32 `gemm_ex` results on gfx1201
  past 65,536 macro tiles along n (rocm-libraries #13243). The fix, #2681, is on `develop` only: the
  `rocm-7.2.4` tag commit (dabb6df) is the revert of #5146 "missing dependency #2681". A 7.2.x package
  with hipBLASLt on gfx12 needs a backport of #2681, and rocBLAS's own Tensile path needs #16116 (open).

## llvm-toolchain-22 (not changed, not built)

- Needed for rocblas/rocfft clients: a backport of llvm #207212 (our `llvm-local/0003`, with a lit
  test) as a patch in `src:llvm-toolchain-22` 1:22.1.8-4. Not applied to the Debian source here (the
  source was not downloaded), so "applies to Debian's tree" is unverified. A full llvm build is many
  hours on this box.
- Check first whether 23.1.7 already has #207212; rocr 10.2 on salsa builds with clang-23.
  (2026-12-13: it does. Debian clang 23.1.7 compiles the reproducer in `tools/llvm-168727`.)
- What llvm#168727 blocks on ppc64el with clang 22.1.8 (2026-12-14): rocBLAS clients (Debian #1121021),
  rocSPARSE clients (`rocsparse_host.cpp`, crash reproduced; hipSPARSE clients are built with the patched
  clang too), rocFFT clients (Debian #1120438, still open; not re-confirmed here). The issue is still open
  upstream and #207212 is not on release/22.x. hipCUB is a different problem: it needs host `__bf16`
  (`amd_hip_bf16.h` static_assert), which is the bf16 item below, not #168727.
- bf16 (`llvm-local/0002`): do not send; it sits on the closed #208598.

## Rebase onto 10.2 (salsa `debian/experimental`), not done

- 0020 (vDSO): drop, upstream has it.
- 0021/0022 (fences): still needed. Confirmed on this box that GCC 16's POWER `xmmintrin.h` defines
  `_mm_sfence()` as `__atomic_thread_fence(__ATOMIC_RELEASE)`, "a light weight sync", so upstream's
  `store_fence()` is `lwsync` on POWER. The rebased patch becomes a change to the `__powerpc64__`
  branch of `store_fence()` in `utils.h`. clang-23's wrapper header was not checked.
- 0023-0025 (libhsakmt): still needed per the plan; need a rebase.
- 0026: check whether 10.2 already contains #7276 (merged 7 Jul 2026). 0027: still needed if upstream
  `develop` is any guide.
- rocm-hipamd: both changes still apply in principle; not checked against 10.x.

## For Scott

- The changelog entries use `Scott Boudreaux <scott@elyanlabs.ai>` (changed from the GitHub noreply
  address on 2026-12-06). The `.changes` files from the earlier builds still show the old address until rebuilt.
  Debian will want a real address there. I did not pick one for you.
- `Forwarded:` is `no` on our patches, with `Origin:` pointing at the public repo file. The task said
  "link or not-needed"; neither is true yet (nothing has been sent to ROCm), so I wrote `no`.
- Two patches here are not in `rocm-ppc64le` yet: the #7276 backport and the system-allocator
  assertion fix. The README's "64 KiB page kernel: HIP passes" line is true for a Release build only.
- The chroot gained packages: devscripts, lintian, quilt, patchutils, the clang-21 build-deps of
  rocr-runtime, python3-venv, and from experimental `librocm-smi-dev` 7.2.4 (was 6.4.1) with `liboam7`/`liboam-dev`. The
  hipblaslt source was also downloaded to `/root/debpkg/hipblaslt`.
- While pinning the build I briefly pinned the kernel thread `khugepaged` to 8 CPUs by mistake and set
  it back to 0-63 within about two minutes.
