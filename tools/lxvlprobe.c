// lxvlprobe: latency (dependent chain) and throughput of partial/short vector loads on POWER9.
// Build: gcc -O2 -mcpu=power9 -o lxvlprobe lxvlprobe.c
// Run:   ./lxvlprobe <mode> <lat|tput> <iters>
// Modes:
//   lxvl8, lxvl4  : vec_xl_len(p, 8|4) -> lxvl (what upstream's POWER9 K-quant dots use for the scales)
//   shim8, shim4  : the POWER8 stand-in from power8-compat.h (memset 16 + memcpy len + union)
//   load8, load4  : proposed fix: memcpy into uint64_t/uint32_t, build the vector from it
//   lxv           : plain 16-byte lxv (reference)
//   lxsd          : 8-byte scalar load into a vector register (reference)
// lat:  each load's address depends on the previous load's result (value is masked to 0), so
//       cycles/iter = load latency + move-to-GPR + 2 ALU ops; compare modes against lxv.
// tput: 8 independent loads per iteration, results xor-accumulated.
// Report: perf stat -e cycles:u,instructions:u ./lxvlprobe ...  -> cycles / (iters * loads).
#include <altivec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef vector signed char vs8;
static unsigned char buf[4096] __attribute__((aligned(128)));

#define NOINL __attribute__((noinline))

static inline vs8 ld_lxvl8(const unsigned char *p) { return (vs8)vec_xl_len((signed char *)p, 8); }
static inline vs8 ld_lxvl4(const unsigned char *p) { return (vs8)vec_xl_len((signed char *)p, 4); }
static inline vs8 ld_shim(const unsigned char *p, size_t len) {
    union { unsigned char b[16]; vs8 v; } u;
    if (len > 16) len = 16;
    __builtin_memset(u.b, 0, 16);
    __builtin_memcpy(u.b, p, len);
    return u.v;
}
static inline vs8 ld_load8(const unsigned char *p) { uint64_t v; memcpy(&v, p, 8); return (vs8)(vector unsigned long long){ v, 0 }; }
static inline vs8 ld_load4(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return (vs8)(vector unsigned int){ v, 0, 0, 0 }; }
static inline vs8 ld_lxv(const unsigned char *p) { return vec_xl(0, (signed char *)p); }
static inline vs8 ld_lxsd(const unsigned char *p) {
    vector unsigned long long r;
    __asm__ volatile("lxsd %0,0(%1)" : "=v"(r) : "b"(p) : "memory");
    return (vs8)r;
}

// move part of the vector to a GPR and turn it into a 0 offset that still depends on it
static inline uintptr_t dep0(vs8 v) {
    uint64_t t;
    __asm__ volatile("mfvsrd %0,%x1\n\tandi. %0,%0,0" : "=r"(t) : "wa"(v) : "cr0");
    return (uintptr_t)t;
}

#define LAT(NAME, LOAD)                                                        \
    static NOINL uint64_t lat_##NAME(long n) {                                 \
        const unsigned char *p = buf; uint64_t acc = 0;                        \
        for (long i = 0; i < n; i++) { vs8 v = LOAD; p = buf + dep0(v); acc += (uintptr_t)p; } \
        return acc; }
#define TPUT(NAME, LOADQ)                                                      \
    static NOINL vs8 tput_##NAME(long n) {                                     \
        vs8 a0 = {0}, a1 = {0}, a2 = {0}, a3 = {0}, a4 = {0}, a5 = {0}, a6 = {0}, a7 = {0}; \
        for (long i = 0; i < n; i++) {                                          \
            const unsigned char *b = buf + ((i & 7) << 6);                      \
            __asm__ volatile("" : "+b"(b));                                     \
            a0 = vec_xor(a0, LOADQ(b +   0)); a1 = vec_xor(a1, LOADQ(b +  16)); \
            a2 = vec_xor(a2, LOADQ(b +  32)); a3 = vec_xor(a3, LOADQ(b +  48)); \
            a4 = vec_xor(a4, LOADQ(b + 512)); a5 = vec_xor(a5, LOADQ(b + 528)); \
            a6 = vec_xor(a6, LOADQ(b + 544)); a7 = vec_xor(a7, LOADQ(b + 560)); \
        }                                                                       \
        return vec_xor(vec_xor(vec_xor(a0, a1), vec_xor(a2, a3)), vec_xor(vec_xor(a4, a5), vec_xor(a6, a7))); }

#define SH8(p) ld_shim((p), 8)
#define SH4(p) ld_shim((p), 4)
LAT(lxvl8, ld_lxvl8(p)) LAT(lxvl4, ld_lxvl4(p)) LAT(shim8, SH8(p)) LAT(shim4, SH4(p))
LAT(load8, ld_load8(p)) LAT(load4, ld_load4(p)) LAT(lxv, ld_lxv(p)) LAT(lxsd, ld_lxsd(p))
TPUT(lxvl8, ld_lxvl8) TPUT(lxvl4, ld_lxvl4) TPUT(shim8, SH8) TPUT(shim4, SH4)
TPUT(load8, ld_load8) TPUT(load4, ld_load4) TPUT(lxv, ld_lxv) TPUT(lxsd, ld_lxsd)

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s <mode> <lat|tput> <iters>\n", argv[0]); return 2; }
    const char *m = argv[1]; int lat = !strcmp(argv[2], "lat"); long n = atol(argv[3]);
    for (int i = 0; i < 4096; i++) buf[i] = (unsigned char)(i * 37 + 11);
    uint64_t r = 0; vs8 v = {0};
#define RUN(NAME) else if (!strcmp(m, #NAME)) { if (lat) r = lat_##NAME(n); else v = tput_##NAME(n); }
    if (0) {}
    RUN(lxvl8) RUN(lxvl4) RUN(shim8) RUN(shim4) RUN(load8) RUN(load4) RUN(lxv) RUN(lxsd)
    else { fprintf(stderr, "bad mode\n"); return 2; }
    printf("%s %s n=%ld loads/iter=%d sink=%llu/%d\n", m, lat ? "lat" : "tput", n, lat ? 1 : 8,
           (unsigned long long)r, (int)vec_extract(v, 3));
    return 0;
}
