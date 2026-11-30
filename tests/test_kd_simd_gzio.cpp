/*
 * Unit tests for kd-hifiasm SIMD shim (kd_simd_neon.h), fast gzip/BGZF reader
 * (kd_gzio.c), and host/budget planner (kd_budget.cpp).
 *
 * MIT License
 * Copyright (c) 2026 Kairyu-DNA contributors
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../kd_simd_neon.h"
#include "../kd_gzio.h"
#include "../kd_budget.h"

static void check_lanes(__m128i v, int32_t e0, int32_t e1, int32_t e2, int32_t e3, const char *label)
{
    int32_t a0 = _mm_extract_epi32(v, 0);
    int32_t a1 = _mm_extract_epi32(v, 1);
    int32_t a2 = _mm_extract_epi32(v, 2);
    int32_t a3 = _mm_extract_epi32(v, 3);
    if (a0 != e0 || a1 != e1 || a2 != e2 || a3 != e3) {
        fprintf(stderr, "FAIL %s: got [%d, %d, %d, %d], expected [%d, %d, %d, %d]\n",
                label, a0, a1, a2, a3, e0, e1, e2, e3);
        exit(1);
    }
}

static void test_simd_intrinsics(void)
{
    __m128i z = _mm_setzero_si128();
    check_lanes(z, 0, 0, 0, 0, "setzero");

    __m128i ones = _mm_set1_epi32(-1);
    check_lanes(ones, -1, -1, -1, -1, "set1(-1)");

    __m128i a = _mm_set_epi32(40, -3, 0x7fffffff, (int32_t)0x80000001u);
    __m128i b = _mm_set_epi32(10, -5, 1, 2);
    check_lanes(a, (int32_t)0x80000001u, 0x7fffffff, -3, 40, "set_epi32 order");

    check_lanes(_mm_and_si128(a, b),
                ((int32_t)0x80000001u) & 2, 0x7fffffff & 1, (-3) & (-5), 40 & 10, "and");
    check_lanes(_mm_or_si128(a, b),
                ((int32_t)0x80000001u) | 2, 0x7fffffff | 1, (-3) | (-5), 40 | 10, "or");
    check_lanes(_mm_xor_si128(a, b),
                ((int32_t)0x80000001u) ^ 2, 0x7fffffff ^ 1, (-3) ^ (-5), 40 ^ 10, "xor");
    /* Asymmetric test for (~a) & b */
    check_lanes(_mm_andnot_si128(a, b),
                (~(int32_t)0x80000001u) & 2, (~0x7fffffff) & 1, (~(-3)) & (-5), (~40) & 10, "andnot");
    check_lanes(_mm_andnot_si128(b, a),
                (~2) & (int32_t)0x80000001u, (~1) & 0x7fffffff, (~(-5)) & (-3), (~10) & 40, "andnot_rev");

    check_lanes(_mm_add_epi32(a, b),
                (int32_t)(0x80000001u + 2u), (int32_t)(0x7fffffffu + 1u), -8, 50, "add");
    check_lanes(_mm_sub_epi32(a, b),
                (int32_t)(0x80000001u - 2u), 0x7ffffffe, 2, 30, "sub");

    /* Signed greater-than comparison */
    check_lanes(_mm_cmpgt_epi32(a, b), 0, -1, -1, -1, "cmpgt(a,b)");
    check_lanes(_mm_cmpgt_epi32(b, a), -1, 0, 0, 0, "cmpgt(b,a)");
    check_lanes(_mm_cmpgt_epi32(a, a), 0, 0, 0, 0, "cmpgt(a,a)");

    /* Logical right shift (unsigned, zero-fill) across constant and variable counts */
    check_lanes(_mm_srli_epi32(a, 1),
                (int32_t)(0x80000001u >> 1), (int32_t)(0x7fffffffu >> 1),
                (int32_t)(((uint32_t)(-3)) >> 1), 20, "srli 1");
    for (int s = 0; s <= 33; ++s) {
        int32_t e0 = (s < 32) ? (int32_t)(0x80000001u >> s) : 0;
        int32_t e1 = (s < 32) ? (int32_t)(0x7fffffffu >> s) : 0;
        int32_t e2 = (s < 32) ? (int32_t)(((uint32_t)(-3)) >> s) : 0;
        int32_t e3 = (s < 32) ? (int32_t)(40u >> s) : 0;
        check_lanes(_mm_srli_epi32(a, s), e0, e1, e2, e3, "srli var");
    }
    fprintf(stderr, "[PASS] SIMD intrinsics verified (%s)\n", KD_SIMD_BACKEND);
}

static void test_budget_planner(void)
{
    uint64_t bytes = 0;
    int is_auto = 0;
    assert(kd_parse_memory_budget("2G", &bytes, &is_auto) && !is_auto && bytes == (2ULL << 30));
    assert(kd_parse_memory_budget("512M", &bytes, &is_auto) && !is_auto && bytes == (512ULL << 20));
    assert(kd_parse_memory_budget("1.5GiB", &bytes, &is_auto) && !is_auto && bytes == (1536ULL << 20));
    assert(kd_parse_memory_budget("auto", &bytes, &is_auto) && is_auto);
    assert(!kd_parse_memory_budget("bogus", &bytes, &is_auto));
    assert(!kd_parse_memory_budget("1M", &bytes, &is_auto));

    /* Verify safe bloom filter sizing across 8 GiB, 16 GiB, 32 GiB, 64 GiB hosts */
    kd_host_mem_t h8 = { 8ULL << 30, 6ULL << 30, 0, 0, 8 };
    kd_hifiasm_plan_t p;
    kd_plan_hifiasm_budget(&h8, 8ULL << 30, 0, 0, 37, 1, 16, &p);
    assert(p.bf_shift == 34 && p.bloom_bytes == (2ULL << 30));
    assert(p.threads == 8 && p.threads_capped == 1);

    kd_host_mem_t h16 = { 16ULL << 30, 12ULL << 30, 0, 0, 10 };
    kd_plan_hifiasm_budget(&h16, 16ULL << 30, 0, 0, 37, 1, 10, &p);
    assert(p.bf_shift == 35 && p.bloom_bytes == (4ULL << 30));
    assert(p.threads == 10 && p.threads_capped == 0);

    /* Explicit -f 0 is preserved */
    kd_plan_hifiasm_budget(&h8, 2ULL << 30, 0, 1, 0, 1, 4, &p);
    assert(p.bf_shift == 0 && p.bf_overridden_by_user == 1 && p.bloom_bytes == 0);

    /* Cgroup limit caps effective budget */
    kd_host_mem_t hcg = { 64ULL << 30, 60ULL << 30, 8ULL << 30, 1, 16 };
    kd_plan_hifiasm_budget(&hcg, 32ULL << 30, 0, 0, 37, 1, 16, &p);
    assert(p.effective_budget_bytes == (8ULL << 30));
    assert(p.bf_shift == 34);

    fprintf(stderr, "[PASS] budget planner and bloom-filter tiers verified\n");
}

static char *read_all_kd(const char *path, size_t *out_len)
{
    kd_gz_t *fp = kd_gzopen(path, "r");
    assert(fp != NULL);
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    assert(buf != NULL);
    char tmp[137]; /* odd chunk size to stress boundary splits */
    for (;;) {
        int n = kd_gzread(fp, tmp, sizeof(tmp));
        assert(n >= 0);
        if (n == 0) break;
        if (len + (size_t)n > cap) {
            cap = (len + (size_t)n) * 2;
            buf = (char *)realloc(buf, cap);
            assert(buf != NULL);
        }
        memcpy(buf + len, tmp, (size_t)n);
        len += (size_t)n;
    }
    assert(kd_gzclose(fp) == 0);
    *out_len = len;
    return buf;
}

int main(int argc, char **argv)
{
    test_simd_intrinsics();
    test_budget_planner();

    if (argc >= 3) {
        size_t ref_len = 0;
        char *ref = read_all_kd(argv[1], &ref_len);
        for (int i = 2; i < argc; ++i) {
            size_t got_len = 0;
            char *got = read_all_kd(argv[i], &got_len);
            if (got_len != ref_len || (ref_len > 0 && memcmp(ref, got, ref_len) != 0)) {
                fprintf(stderr, "FAIL kd_gzio mismatch on %s: got %zu bytes, expected %zu bytes\n",
                        argv[i], got_len, ref_len);
                return 1;
            }
            free(got);
        }
        free(ref);
        fprintf(stderr, "[PASS] kd_gzio byte-exact parity verified across %d file variant(s) (%zu bytes, %s)\n",
                argc - 1, ref_len, kd_gzio_backend_name());
    }
    return 0;
}
