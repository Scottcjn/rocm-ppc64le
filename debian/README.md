# Debian packaging for ppc64el (drafts)

Goal: ROCm working out of the box on Debian ppc64el (POWER9 + current AMD GPUs), in the Debian archive.

**Status: drafts.** These diffs were written against the Debian ROCm team's current packaging and were used to build on a Talos II, but they have **not yet been test-built with `dpkg-buildpackage`**. A per-package plan (current architecture lists, open bugs, submission route) is being prepared and will be added here.

| Package | What ppc64el needs | Where |
|---|---|---|
| linux (kernel) | `CONFIG_HSA_AMD=y`, `CONFIG_HSA_AMD_SVM=y`, `CONFIG_DEVICE_PRIVATE=y` for ppc64el (trixie 6.12 has none; trixie-backports 7.3.4 has all three) | [config diff](../logs/kernel-config-6.12-vs-7.3.4.diff) |
| rocr-runtime | backport the vDSO fix ([#1156469](https://bugs.debian.org/1156469), upstream rocm-systems #8632); `sync` instead of `eieio` at the doorbell | [patches/rocr-runtime](../patches/rocr-runtime) |
| libhsakmt | POWER `/proc/cpuinfo` parsing; sparse NUMA ids | [patches/libhsakmt](../patches/libhsakmt) |
| HIP runtime (clr) | don't pick a CPU NUMA node the GPU isn't linked to | [patches/clr](../patches/clr) |
| llvm-toolchain-22 | backport llvm #207212 (fixes llvm#168727, rocBLAS clients); `__bf16` on ppc64 needs AMD's llvm #208598 | [patches/llvm-local](../patches/llvm-local) |
| rocblas | add ppc64el to Architecture; `libclang-rt-22-dev [ppc64el]`; Tensile host-triple fix | [rocblas](rocblas/), [patches/rocblas](../patches/rocblas) |
| hipblas | add ppc64el | [hipblas](hipblas/) |
| hipblaslt | add ppc64el; tensilelite host-triple fix; rocm-smi optional | [patches/hipblaslt](../patches/hipblaslt) |
