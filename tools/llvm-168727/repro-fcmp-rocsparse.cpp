// Minimal reproducer: clang 22 on powerpc64le emits the constexpr _Float16
// zero as "i16 0" and compares it against a "half" value (invalid IR).
// PowerPC ISel then crashes in SelectionDAG::FoldConstantArithmetic.
// _Float16 is only accepted on ppc64le in HIP/CUDA mode (aux target amdgcn),
// so the reproducer needs -x hip:
//   clang++ --target=powerpc64le-linux-gnu -x hip --offload-host-only \
//       -nogpuinc -nogpulib -O1 -c repro.cpp
template <typename T>
int count_nonzero(const T* a, int n)
{
    static constexpr T s_zero = {};
    int c = 0;
    for(int i = 0; i < n; ++i)
        if(a[i] != s_zero)
            ++c;
    return c;
}
template int count_nonzero<_Float16>(const _Float16*, int);
