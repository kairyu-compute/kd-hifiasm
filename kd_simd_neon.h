/*
 * kd_simd_neon.h - Portable ARM64 NEON / scalar shim for hifiasm SSE4.2 intrinsics.
 *
 * MIT License
 * Copyright (c) 2026 Kairyu-DNA contributors
 *
 * Provides bit-exact equivalents of the 12 128-bit integer SSE2/SSE4.1
 * intrinsics used by hifiasm Levenshtein_distance.h and Correct.{h,cpp} on
 * Apple Silicon (macOS arm64), Linux aarch64, and non-x86 architectures while
 * preserving native SSE4.2 headers untouched on x86_64.
 */

#ifndef KD_SIMD_NEON_H
#define KD_SIMD_NEON_H

#include <stdint.h>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)

#include <emmintrin.h>
#include <nmmintrin.h>
#include <smmintrin.h>
#include <immintrin.h>

#define KD_SIMD_BACKEND "x86_64-sse4.2"

#elif defined(__aarch64__) || defined(_M_ARM64)

#include <arm_neon.h>

#define KD_SIMD_BACKEND "arm64-neon"

typedef int32x4_t __m128i;

static inline __m128i _mm_setzero_si128(void)
{
    return vdupq_n_s32(0);
}

static inline __m128i _mm_set1_epi32(int32_t a)
{
    return vdupq_n_s32(a);
}

static inline __m128i _mm_set_epi32(int32_t e3, int32_t e2, int32_t e1, int32_t e0)
{
    int32_t vals[4] = { e0, e1, e2, e3 };
    return vld1q_s32(vals);
}

static inline __m128i _mm_and_si128(__m128i a, __m128i b)
{
    return vandq_s32(a, b);
}

/* SSE2 _mm_andnot_si128(a, b) computes (~a) & b; NEON vbicq_s32(b, a) computes b & (~a). */
static inline __m128i _mm_andnot_si128(__m128i a, __m128i b)
{
    return vbicq_s32(b, a);
}

static inline __m128i _mm_or_si128(__m128i a, __m128i b)
{
    return vorrq_s32(a, b);
}

static inline __m128i _mm_xor_si128(__m128i a, __m128i b)
{
    return veorq_s32(a, b);
}

static inline __m128i _mm_add_epi32(__m128i a, __m128i b)
{
    return vaddq_s32(a, b);
}

static inline __m128i _mm_sub_epi32(__m128i a, __m128i b)
{
    return vsubq_s32(a, b);
}

static inline __m128i _mm_cmpgt_epi32(__m128i a, __m128i b)
{
    return vreinterpretq_s32_u32(vcgtq_s32(a, b));
}

static inline __m128i _mm_srli_epi32(__m128i a, int count)
{
    if ((unsigned int)count >= 32u) return vdupq_n_s32(0);
    return vreinterpretq_s32_u32(vshlq_u32(vreinterpretq_u32_s32(a), vdupq_n_s32(-count)));
}

#define _mm_extract_epi32(a, imm) vgetq_lane_s32((a), (imm))

#else

#define KD_SIMD_BACKEND "portable-scalar"

typedef struct {
    int32_t lane[4];
} __m128i;

static inline __m128i _mm_setzero_si128(void)
{
    __m128i r = {{ 0, 0, 0, 0 }};
    return r;
}

static inline __m128i _mm_set1_epi32(int32_t a)
{
    __m128i r = {{ a, a, a, a }};
    return r;
}

static inline __m128i _mm_set_epi32(int32_t e3, int32_t e2, int32_t e1, int32_t e0)
{
    __m128i r = {{ e0, e1, e2, e3 }};
    return r;
}

static inline __m128i _mm_and_si128(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = a.lane[i] & b.lane[i];
    return r;
}

static inline __m128i _mm_andnot_si128(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = (~a.lane[i]) & b.lane[i];
    return r;
}

static inline __m128i _mm_or_si128(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = a.lane[i] | b.lane[i];
    return r;
}

static inline __m128i _mm_xor_si128(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = a.lane[i] ^ b.lane[i];
    return r;
}

static inline __m128i _mm_add_epi32(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = (int32_t)((uint32_t)a.lane[i] + (uint32_t)b.lane[i]);
    return r;
}

static inline __m128i _mm_sub_epi32(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = (int32_t)((uint32_t)a.lane[i] - (uint32_t)b.lane[i]);
    return r;
}

static inline __m128i _mm_cmpgt_epi32(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i) r.lane[i] = (a.lane[i] > b.lane[i]) ? -1 : 0;
    return r;
}

static inline __m128i _mm_srli_epi32(__m128i a, int count)
{
    __m128i r;
    if ((unsigned int)count >= 32u) {
        r.lane[0] = r.lane[1] = r.lane[2] = r.lane[3] = 0;
        return r;
    }
    for (int i = 0; i < 4; ++i) r.lane[i] = (int32_t)(((uint32_t)a.lane[i]) >> count);
    return r;
}

static inline int32_t _mm_extract_epi32(__m128i a, int imm)
{
    return a.lane[imm & 3];
}

#endif

#endif /* KD_SIMD_NEON_H */
