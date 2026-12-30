// The AVX2 operations of nnue.cpp for CPUs without AVX2, two 128 bit halves
// at a time. Every function gives exactly the result of the instruction it stands for.
// Works with plain SSE2, uses SSSE3 and SSE4.1 where the build allows them.
#pragma once
#ifndef __AVX2__
#include <cstdint>
#include <emmintrin.h>
#ifdef __SSSE3__
#include <tmmintrin.h>
#endif
#ifdef __SSE4_1__
#include <smmintrin.h>
#endif

struct Vec256 { __m128i a, b; };
struct Vec256f { __m128 a, b; };

#define VEC_TWO(name, op) \
    static inline Vec256 name(Vec256 x, Vec256 y) { return {op(x.a, y.a), op(x.b, y.b)}; }
VEC_TWO(vecAdd16, _mm_add_epi16)
VEC_TWO(vecSub16, _mm_sub_epi16)
VEC_TWO(vecAdd32, _mm_add_epi32)
VEC_TWO(vecAdd64, _mm_add_epi64)
VEC_TWO(vecAnd, _mm_and_si128)
VEC_TWO(vecEq32, _mm_cmpeq_epi32)
VEC_TWO(vecMadd16, _mm_madd_epi16)
VEC_TWO(vecMax16, _mm_max_epi16)
VEC_TWO(vecMin16, _mm_min_epi16)
VEC_TWO(vecMulhiU16, _mm_mulhi_epu16)
VEC_TWO(vecMullo16, _mm_mullo_epi16)
VEC_TWO(vecPacks32, _mm_packs_epi32)
VEC_TWO(vecPackus16, _mm_packus_epi16)

#ifdef __SSE4_1__
VEC_TWO(vecMax32, _mm_max_epi32)
VEC_TWO(vecMin32, _mm_min_epi32)
#else
static inline __m128i halfPick(__m128i mask, __m128i x, __m128i y)
{
    return _mm_or_si128(_mm_and_si128(mask, x), _mm_andnot_si128(mask, y));
}
static inline __m128i halfMax32(__m128i x, __m128i y) { return halfPick(_mm_cmpgt_epi32(x, y), x, y); }
static inline __m128i halfMin32(__m128i x, __m128i y) { return halfPick(_mm_cmpgt_epi32(x, y), y, x); }
VEC_TWO(vecMax32, halfMax32)
VEC_TWO(vecMin32, halfMin32)
#endif

#ifdef __SSSE3__
VEC_TWO(vecMaddubs, _mm_maddubs_epi16)
VEC_TWO(vecShuffle8, _mm_shuffle_epi8)
#else
// unsigned bytes of x times signed bytes of y, neighbours added with saturation
static inline __m128i halfMaddubs(__m128i x, __m128i y)
{
    const __m128i zero = _mm_setzero_si128();
    return _mm_packs_epi32(
        _mm_madd_epi16(_mm_unpacklo_epi8(x, zero), _mm_srai_epi16(_mm_unpacklo_epi8(y, y), 8)),
        _mm_madd_epi16(_mm_unpackhi_epi8(x, zero), _mm_srai_epi16(_mm_unpackhi_epi8(y, y), 8)));
}
VEC_TWO(vecMaddubs, halfMaddubs)
// Only for what nnue.cpp does with it: x repeats one group of four bytes, and the
// mask widens either its bytes 0 and 1 (0x80018000) or its bytes 2 and 3 (0x80038002).
static inline Vec256 vecShuffle8(Vec256 x, Vec256 mask)
{
    const __m128i v = _mm_unpacklo_epi8(x.a, _mm_setzero_si128());
    const __m128i r = uint32_t(_mm_cvtsi128_si32(mask.a)) == 0x80018000u ? _mm_shuffle_epi32(v, 0x00)
                                                                        : _mm_shuffle_epi32(v, 0x55);
    return {r, r};
}
#endif
#undef VEC_TWO

static inline Vec256 vecLoad(const Vec256 *p) { return {_mm_load_si128(&p->a), _mm_load_si128(&p->b)}; }
static inline Vec256 vecLoadu(const Vec256 *p)
{
    return {_mm_loadu_si128((const __m128i *)p), _mm_loadu_si128((const __m128i *)p + 1)};
}
static inline void vecStore(Vec256 *p, Vec256 x) { _mm_store_si128(&p->a, x.a); _mm_store_si128(&p->b, x.b); }
static inline Vec256 vecZero() { return {_mm_setzero_si128(), _mm_setzero_si128()}; }
static inline Vec256 vecSet16(short v) { return {_mm_set1_epi16(v), _mm_set1_epi16(v)}; }
static inline Vec256 vecSet32(int v) { return {_mm_set1_epi32(v), _mm_set1_epi32(v)}; }
static inline Vec256 vecSrl32(Vec256 x, int n) { return {_mm_srli_epi32(x.a, n), _mm_srli_epi32(x.b, n)}; }
static inline Vec256f vecAsFloat(Vec256 x) { return {_mm_castsi128_ps(x.a), _mm_castsi128_ps(x.b)}; }
static inline int vecSigns(Vec256f x) { return _mm_movemask_ps(x.a) | _mm_movemask_ps(x.b) << 4; }
static inline __m128i vecLow(Vec256 x) { return x.a; }
static inline __m128i vecHalf(Vec256 x, int i) { return i ? x.b : x.a; }
static inline Vec256 vecWiden32(__m128i x)
{
    const __m128i sign = _mm_cmpgt_epi32(_mm_setzero_si128(), x);
    return {_mm_unpacklo_epi32(x, sign), _mm_unpackhi_epi32(x, sign)};
}
// the only order in use swaps the two middle quarters
template<int Order>
static inline Vec256 vecPermute64(Vec256 x)
{
    static_assert(Order == 0xD8, "not written for another order");
    return {_mm_unpacklo_epi64(x.a, x.b), _mm_unpackhi_epi64(x.a, x.b)};
}
static inline long long vecExtractHigh64(__m128i x) { return _mm_cvtsi128_si64(_mm_unpackhi_epi64(x, x)); }

#define __m256i Vec256
#define _mm256_add_epi16 vecAdd16
#define _mm256_add_epi32 vecAdd32
#define _mm256_add_epi64 vecAdd64
#define _mm256_and_si256 vecAnd
#define _mm256_castsi256_ps vecAsFloat
#define _mm256_castsi256_si128 vecLow
#define _mm256_cmpeq_epi32 vecEq32
#define _mm256_cvtepi32_epi64 vecWiden32
#define _mm256_extracti128_si256 vecHalf
#define _mm256_load_si256 vecLoad
#define _mm256_loadu_si256 vecLoadu
#define _mm256_madd_epi16 vecMadd16
#define _mm256_maddubs_epi16 vecMaddubs
#define _mm256_max_epi16 vecMax16
#define _mm256_max_epi32 vecMax32
#define _mm256_min_epi16 vecMin16
#define _mm256_min_epi32 vecMin32
#define _mm256_movemask_ps vecSigns
#define _mm256_mulhi_epu16 vecMulhiU16
#define _mm256_mullo_epi16 vecMullo16
#define _mm256_packs_epi32 vecPacks32
#define _mm256_packus_epi16 vecPackus16
#define _mm256_permute4x64_epi64(x, order) vecPermute64<order>(x)
#define _mm256_set1_epi16 vecSet16
#define _mm256_set1_epi32 vecSet32
#define _mm256_setzero_si256 vecZero
#define _mm256_shuffle_epi8 vecShuffle8
#define _mm256_srli_epi32 vecSrl32
#define _mm256_store_si256 vecStore
#define _mm256_sub_epi16 vecSub16
#undef _mm_extract_epi64
#define _mm_extract_epi64(x, i) vecExtractHigh64(x)
#ifndef __POPCNT__
#define _mm_popcnt_u32 __builtin_popcount
#endif
#endif
