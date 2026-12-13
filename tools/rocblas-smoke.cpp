// Smoke test of librocblas built on ppc64le: compares GPU results with a
// double-precision CPU reference. Inputs are small integers so fp16/bf16
// inputs are exact and fp32 accumulation of these sizes is exact as well;
// tolerances are therefore 0 for exact-representable cases, except where the
// output type itself rounds (noted per test).
#include <rocblas/rocblas.h>
#include <hip/hip_runtime.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#define CK(x)                                                                         \
    do {                                                                              \
        auto e_ = (x);                                                                \
        if (e_ != 0) {                                                                \
            printf("FAIL %s:%d %s -> %d\n", __FILE__, __LINE__, #x, (int)e_);         \
            exit(2);                                                                  \
        }                                                                             \
    } while (0)

static std::mt19937 rng(1234);
static float rnd() { return float(int(rng() % 9) - 4); }
static uint16_t f2h(float f) { _Float16 h = (_Float16)f; uint16_t u; memcpy(&u, &h, 2); return u; }
static float h2f(uint16_t u) { _Float16 h; memcpy(&h, &u, 2); return (float)h; }
static uint16_t f2bf(float f) { uint32_t u; memcpy(&u, &f, 4); u += 0x7fff + ((u >> 16) & 1); return (uint16_t)(u >> 16); }
static float bf2f(uint16_t b) { uint32_t u = uint32_t(b) << 16; float f; memcpy(&f, &u, 4); return f; }

static int fails = 0, checks = 0;
// Accumulate the max abs error. fmax() drops NaN arguments, so a NaN or Inf output
// would be silently skipped; treat any non-finite difference as an infinite error.
static inline double acc(double e, double d)
{
    return std::isfinite(d) ? fmax(e, d) : INFINITY;
}

static void report(const char* name, double maxerr, double tol)
{
    checks++;
    bool ok = maxerr <= tol;
    if (!ok) fails++;
    printf("%-52s maxabs_err=%-10.3g tol=%-8.3g %s\n", name, maxerr, tol, ok ? "PASS" : "FAIL");
}

// Column-major reference: C = alpha*op(A)*op(B) + beta*C
static void refgemm(bool ta, bool tb, int m, int n, int k, double al, const std::vector<double>& A, int lda,
                    const std::vector<double>& B, int ldb, double be, std::vector<double>& C, int ldc)
{
    for (int j = 0; j < n; j++)
        for (int i = 0; i < m; i++) {
            double s = 0;
            for (int l = 0; l < k; l++)
                s += (ta ? A[l + i * lda] : A[i + l * lda]) * (tb ? B[j + l * ldb] : B[l + j * ldb]);
            C[i + j * ldc] = al * s + be * C[i + j * ldc];
        }
}

template <class T> static T* dalloc(size_t n) { T* p; CK(hipMalloc(&p, n * sizeof(T) + 16)); return p; }

static void test_sgemm(rocblas_handle h, bool ta, bool tb, int m, int n, int k)
{
    int lda = ta ? k : m, ldb = tb ? n : k, ldc = m;
    size_t sa = size_t(lda) * (ta ? m : k), sb = size_t(ldb) * (tb ? k : n), sc = size_t(ldc) * n;
    std::vector<float> A(sa), B(sb), C(sc);
    std::vector<double> Ad(sa), Bd(sb), Cd(sc);
    for (size_t i = 0; i < sa; i++) Ad[i] = A[i] = rnd();
    for (size_t i = 0; i < sb; i++) Bd[i] = B[i] = rnd();
    for (size_t i = 0; i < sc; i++) Cd[i] = C[i] = rnd();
    float al = 2.0f, be = -1.0f;
    float *dA = dalloc<float>(sa), *dB = dalloc<float>(sb), *dC = dalloc<float>(sc);
    CK(hipMemcpy(dA, A.data(), sa * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dB, B.data(), sb * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dC, C.data(), sc * 4, hipMemcpyHostToDevice));
    CK(rocblas_sgemm(h, ta ? rocblas_operation_transpose : rocblas_operation_none,
                     tb ? rocblas_operation_transpose : rocblas_operation_none, m, n, k, &al, dA, lda, dB, ldb,
                     &be, dC, ldc));
    CK(hipMemcpy(C.data(), dC, sc * 4, hipMemcpyDeviceToHost));
    refgemm(ta, tb, m, n, k, al, Ad, lda, Bd, ldb, be, Cd, ldc);
    double e = 0;
    for (size_t i = 0; i < sc; i++) e = acc(e, fabs(C[i] - Cd[i]));
    char name[96];
    snprintf(name, sizeof name, "sgemm %c%c m=%d n=%d k=%d", ta ? 'T' : 'N', tb ? 'T' : 'N', m, n, k);
    report(name, e, 0.0);
    hipFree(dA); hipFree(dB); hipFree(dC);
}

// hgemm (fp16 in/out). Values kept small so results stay exact in fp16 (|C| < 2048).
static void test_hgemm(rocblas_handle h, int m, int n, int k)
{
    int lda = m, ldb = k, ldc = m;
    size_t sa = size_t(m) * k, sb = size_t(k) * n, sc = size_t(m) * n;
    std::vector<uint16_t> A(sa), B(sb), C(sc);
    std::vector<double> Ad(sa), Bd(sb), Cd(sc);
    for (size_t i = 0; i < sa; i++) { float v = float(int(rng() % 3) - 1); A[i] = f2h(v); Ad[i] = v; }
    for (size_t i = 0; i < sb; i++) { float v = float(int(rng() % 3) - 1); B[i] = f2h(v); Bd[i] = v; }
    for (size_t i = 0; i < sc; i++) { float v = rnd(); C[i] = f2h(v); Cd[i] = v; }
    rocblas_half al, be;
    { uint16_t one = f2h(1.0f); memcpy(&al, &one, 2); memcpy(&be, &one, 2); }
    uint16_t *dA = dalloc<uint16_t>(sa), *dB = dalloc<uint16_t>(sb), *dC = dalloc<uint16_t>(sc);
    CK(hipMemcpy(dA, A.data(), sa * 2, hipMemcpyHostToDevice));
    CK(hipMemcpy(dB, B.data(), sb * 2, hipMemcpyHostToDevice));
    CK(hipMemcpy(dC, C.data(), sc * 2, hipMemcpyHostToDevice));
    CK(rocblas_hgemm(h, rocblas_operation_none, rocblas_operation_none, m, n, k, &al, (rocblas_half*)dA, lda,
                     (rocblas_half*)dB, ldb, &be, (rocblas_half*)dC, ldc));
    CK(hipMemcpy(C.data(), dC, sc * 2, hipMemcpyDeviceToHost));
    refgemm(false, false, m, n, k, 1, Ad, lda, Bd, ldb, 1, Cd, ldc);
    double e = 0;
    for (size_t i = 0; i < sc; i++) e = acc(e, fabs(h2f(C[i]) - Cd[i]));
    char name[96];
    snprintf(name, sizeof name, "hgemm NN m=%d n=%d k=%d", m, n, k);
    report(name, e, 0.0);
    hipFree(dA); hipFree(dB); hipFree(dC);
}

// gemm_ex bf16 inputs, fp32 output, fp32 compute (exact for small-int data).
static void test_gemm_ex_bf16(rocblas_handle h, int m, int n, int k, bool bf16_out)
{
    int lda = m, ldb = k, ldc = m;
    size_t sa = size_t(m) * k, sb = size_t(k) * n, sc = size_t(m) * n;
    std::vector<uint16_t> A(sa), B(sb), Cb(sc);
    std::vector<float> Cf(sc);
    std::vector<double> Ad(sa), Bd(sb), Cd(sc);
    for (size_t i = 0; i < sa; i++) { float v = rnd(); A[i] = f2bf(v); Ad[i] = v; }
    for (size_t i = 0; i < sb; i++) { float v = rnd(); B[i] = f2bf(v); Bd[i] = v; }
    for (size_t i = 0; i < sc; i++) { float v = rnd(); Cf[i] = v; Cb[i] = f2bf(v); Cd[i] = v; }
    float al = 1.0f, be = 1.0f;
    uint16_t *dA = dalloc<uint16_t>(sa), *dB = dalloc<uint16_t>(sb);
    void* dC = bf16_out ? (void*)dalloc<uint16_t>(sc) : (void*)dalloc<float>(sc);
    CK(hipMemcpy(dA, A.data(), sa * 2, hipMemcpyHostToDevice));
    CK(hipMemcpy(dB, B.data(), sb * 2, hipMemcpyHostToDevice));
    if (bf16_out) CK(hipMemcpy(dC, Cb.data(), sc * 2, hipMemcpyHostToDevice));
    else CK(hipMemcpy(dC, Cf.data(), sc * 4, hipMemcpyHostToDevice));
    rocblas_datatype ct = bf16_out ? rocblas_datatype_bf16_r : rocblas_datatype_f32_r;
    CK(rocblas_gemm_ex(h, rocblas_operation_none, rocblas_operation_none, m, n, k, &al, dA, rocblas_datatype_bf16_r,
                       lda, dB, rocblas_datatype_bf16_r, ldb, &be, dC, ct, ldc, dC, ct, ldc, rocblas_datatype_f32_r,
                       rocblas_gemm_algo_standard, 0, 0));
    refgemm(false, false, m, n, k, 1, Ad, lda, Bd, ldb, 1, Cd, ldc);
    double e = 0, tol = 0;
    if (bf16_out) {
        CK(hipMemcpy(Cb.data(), dC, sc * 2, hipMemcpyDeviceToHost));
        for (size_t i = 0; i < sc; i++) {
            // device rounds fp32 result to bf16: compare with RNE of the exact value
            e = acc(e, fabs(bf2f(Cb[i]) - bf2f(f2bf((float)Cd[i]))));
        }
    } else {
        CK(hipMemcpy(Cf.data(), dC, sc * 4, hipMemcpyDeviceToHost));
        for (size_t i = 0; i < sc; i++) e = acc(e, fabs(Cf[i] - Cd[i]));
    }
    char name[96];
    snprintf(name, sizeof name, "gemm_ex bf16->%s f32acc m=%d n=%d k=%d", bf16_out ? "bf16" : "f32", m, n, k);
    report(name, e, tol);
    hipFree(dA); hipFree(dB); hipFree(dC);
}

static void test_sgemm_strided_batched(rocblas_handle h, int m, int n, int k, int batch)
{
    int lda = m, ldb = k, ldc = m;
    long sa = long(m) * k, sb = long(k) * n, sc = long(m) * n;
    std::vector<float> A(sa * batch), B(sb * batch), C(sc * batch);
    std::vector<double> Ad(sa * batch), Bd(sb * batch), Cd(sc * batch);
    for (size_t i = 0; i < A.size(); i++) Ad[i] = A[i] = rnd();
    for (size_t i = 0; i < B.size(); i++) Bd[i] = B[i] = rnd();
    for (size_t i = 0; i < C.size(); i++) Cd[i] = C[i] = rnd();
    float al = 1, be = 3;
    float *dA = dalloc<float>(A.size()), *dB = dalloc<float>(B.size()), *dC = dalloc<float>(C.size());
    CK(hipMemcpy(dA, A.data(), A.size() * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dB, B.data(), B.size() * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dC, C.data(), C.size() * 4, hipMemcpyHostToDevice));
    CK(rocblas_sgemm_strided_batched(h, rocblas_operation_none, rocblas_operation_transpose, m, n, k, &al, dA, lda,
                                     sa, dB, n, sb, &be, dC, ldc, sc, batch));
    CK(hipMemcpy(C.data(), dC, C.size() * 4, hipMemcpyDeviceToHost));
    double e = 0;
    for (int b = 0; b < batch; b++) {
        std::vector<double> a(Ad.begin() + b * sa, Ad.begin() + (b + 1) * sa), bb(Bd.begin() + b * sb, Bd.begin() + (b + 1) * sb),
            c(Cd.begin() + b * sc, Cd.begin() + (b + 1) * sc);
        refgemm(false, true, m, n, k, al, a, lda, bb, n, be, c, ldc);
        for (long i = 0; i < sc; i++) e = acc(e, fabs(C[b * sc + i] - c[i]));
    }
    (void)ldb;
    char name[96];
    snprintf(name, sizeof name, "sgemm_strided_batched NT m=%d n=%d k=%d b=%d", m, n, k, batch);
    report(name, e, 0.0);
    hipFree(dA); hipFree(dB); hipFree(dC);
}

static void test_sgemv(rocblas_handle h, bool t, int m, int n)
{
    int lda = m + 3;
    std::vector<float> A(size_t(lda) * n), x(t ? m : n), y(t ? n : m);
    for (auto& v : A) v = rnd();
    for (auto& v : x) v = rnd();
    for (auto& v : y) v = rnd();
    std::vector<double> yr(y.begin(), y.end());
    float al = 2, be = 1;
    for (int i = 0; i < (int)y.size(); i++) {
        double s = 0;
        for (int l = 0; l < (int)x.size(); l++) s += (t ? A[l + i * lda] : A[i + l * lda]) * x[l];
        yr[i] = al * s + be * yr[i];
    }
    float *dA = dalloc<float>(A.size()), *dx = dalloc<float>(x.size()), *dy = dalloc<float>(y.size());
    CK(hipMemcpy(dA, A.data(), A.size() * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dx, x.data(), x.size() * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dy, y.data(), y.size() * 4, hipMemcpyHostToDevice));
    CK(rocblas_sgemv(h, t ? rocblas_operation_transpose : rocblas_operation_none, m, n, &al, dA, lda, dx, 1, &be, dy,
                     1));
    CK(hipMemcpy(y.data(), dy, y.size() * 4, hipMemcpyDeviceToHost));
    double e = 0;
    for (size_t i = 0; i < y.size(); i++) e = acc(e, fabs(y[i] - yr[i]));
    char name[96];
    snprintf(name, sizeof name, "sgemv %c m=%d n=%d", t ? 'T' : 'N', m, n);
    report(name, e, 0.0);
    hipFree(dA); hipFree(dx); hipFree(dy);
}

// strsm: left, lower, no-trans, non-unit. Build B = L*X with known X, solve, compare X.
static void test_strsm(rocblas_handle h, int m, int n)
{
    int lda = m, ldb = m;
    std::vector<double> L(size_t(m) * m, 0), X(size_t(m) * n), Bd(size_t(m) * n, 0);
    for (int j = 0; j < m; j++)
        for (int i = j; i < m; i++) L[i + j * lda] = (i == j) ? double(m) : 0.25 * rnd();
    for (auto& v : X) v = rnd();
    for (int c = 0; c < n; c++)
        for (int i = 0; i < m; i++) {
            double s = 0;
            for (int l = 0; l <= i; l++) s += L[i + l * lda] * X[l + c * ldb];
            Bd[i + c * ldb] = s;
        }
    std::vector<float> Lf(L.begin(), L.end()), Bf(Bd.begin(), Bd.end());
    float al = 1;
    float *dL = dalloc<float>(Lf.size()), *dB = dalloc<float>(Bf.size());
    CK(hipMemcpy(dL, Lf.data(), Lf.size() * 4, hipMemcpyHostToDevice));
    CK(hipMemcpy(dB, Bf.data(), Bf.size() * 4, hipMemcpyHostToDevice));
    CK(rocblas_strsm(h, rocblas_side_left, rocblas_fill_lower, rocblas_operation_none, rocblas_diagonal_non_unit, m, n,
                     &al, dL, lda, dB, ldb));
    CK(hipMemcpy(Bf.data(), dB, Bf.size() * 4, hipMemcpyDeviceToHost));
    double e = 0;
    for (size_t i = 0; i < X.size(); i++) e = acc(e, fabs(Bf[i] - X[i]));
    char name[96];
    snprintf(name, sizeof name, "strsm LLNN m=%d n=%d (fp32, diag-dominant)", m, n);
    report(name, e, 1e-4);
    hipFree(dL); hipFree(dB);
}

int main()
{
    // The checker must reject bad output before we trust its PASS lines.
    if (!(acc(0, NAN) > 1e300 && acc(0, INFINITY) > 1e300 && acc(0.5, NAN) > 1e300 && acc(0, 0.25) == 0.25)) {
        printf("checker self-test FAILED: non-finite errors are not caught\n");
        return 2;
    }
    printf("checker self-test PASS (NaN/Inf outputs count as failures)\n");
    rocblas_handle h;
    CK(rocblas_create_handle(&h));
    int sizes[][3] = {{1, 1, 1}, {7, 5, 3}, {64, 64, 64}, {127, 129, 65}, {256, 256, 256}, {1024, 1024, 1024}};
    for (auto& s : sizes)
        for (int ta = 0; ta < 2; ta++)
            for (int tb = 0; tb < 2; tb++) test_sgemm(h, ta, tb, s[0], s[1], s[2]);
    test_hgemm(h, 64, 64, 64);
    test_hgemm(h, 129, 127, 255);
    test_hgemm(h, 1024, 1024, 1024);
    test_gemm_ex_bf16(h, 64, 64, 64, false);
    test_gemm_ex_bf16(h, 129, 127, 255, false);
    test_gemm_ex_bf16(h, 512, 512, 512, false);
    test_gemm_ex_bf16(h, 129, 127, 255, true);
    test_sgemm_strided_batched(h, 33, 65, 17, 7);
    test_sgemm_strided_batched(h, 256, 256, 128, 4);
    test_sgemv(h, false, 1000, 333);
    test_sgemv(h, true, 1000, 333);
    test_strsm(h, 64, 32);
    test_strsm(h, 500, 100);
    CK(rocblas_destroy_handle(h));
    printf("SUMMARY: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
