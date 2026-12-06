# Debian packaging for ppc64el (drafts)

Goal: ROCm working out of the box on Debian ppc64el (POWER9 + current AMD GPUs), in the Debian archive.

**Status:** rocr-runtime and rocm-hipamd build with `dpkg-buildpackage` on ppc64el and pass GPU tests; rocblas is a test build (smoke 37/37); hipblas builds and its installed packages pass hipblas-test (quick 43,739 + pre_checkin 2,460, 0 failures). See [BUILD-STATUS.md](BUILD-STATUS.md). Nothing is uploaded.

Context: the Debian ROCm team removed ppc64el from the math libraries in Dec 2025 "until we have evidence that they work on that platform" ([#1122634](https://bugs.debian.org/1122634)). The root blocker for rocblas/rocfft on ppc64el is [llvm#168727](https://github.com/llvm/llvm-project/issues/168727) ([#1121021](https://bugs.debian.org/1121021), [#1120438](https://bugs.debian.org/1120438)).

| Package | What ppc64el needs | Where |
|---|---|---|
| linux (kernel) | `CONFIG_HSA_AMD=y`, `CONFIG_HSA_AMD_SVM=y`, `CONFIG_DEVICE_PRIVATE=y` for ppc64el (trixie 6.12 has none; trixie-backports 7.3.4 has all three) | [config diff](../logs/kernel-config-6.12-vs-7.3.4.diff) |
| rocr-runtime | backport the vDSO fix ([#1156469](https://bugs.debian.org/1156469), upstream rocm-systems #8632); `sync` instead of `eieio` at the doorbell | [patches/rocr-runtime](../patches/rocr-runtime) |
| libhsakmt | POWER `/proc/cpuinfo` parsing; sparse NUMA ids | [patches/libhsakmt](../patches/libhsakmt) |
| HIP runtime (clr) | don't pick a CPU NUMA node the GPU isn't linked to | [patches/clr](../patches/clr) |
| llvm-toolchain-22 | backport llvm #207212 (fixes llvm#168727, rocBLAS clients); `__bf16` on ppc64 needs AMD's llvm #208598 | [patches/llvm-local](../patches/llvm-local) |
| rocblas | add ppc64el to Architecture; `libclang-rt-22-dev [ppc64el]` (the Tensile host-triple patch turned out unnecessary; see the main README) | [rocblas](rocblas/), [patches/rocblas](../patches/rocblas) |
| hipblas | add ppc64el | [hipblas](hipblas/) |
| hipblaslt | add ppc64el (the tensilelite host-triple patch is unnecessary; the rocm-smi patch is not needed in Debian, which builds librocm-smi on ppc64el) | [patches/hipblaslt](../patches/hipblaslt) |
