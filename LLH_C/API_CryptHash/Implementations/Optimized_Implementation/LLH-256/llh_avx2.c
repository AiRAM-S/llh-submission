/*
 * AVX2 implementation of the LLH-256 permutation and block loop.
 *
 * The x86 self-assessment guide (section 3.2.2) defines the baseline x86
 * platform as "64-bit base ISA with AVX2" and lists AVX2 as the SIMD level a
 * performance-optimised implementation may rely on. The hand-written kernels
 * in asm/llh_avx512.asm need AVX-512, so this translation unit provides the
 * AVX2 tier that runs on the baseline platform. Run-time dispatch order is
 * AVX-512 assembly -> this AVX2 tier -> portable C.
 *
 * Every function is compiled with target("avx2"), so the rest of the program
 * may be built without -mavx2 and the portable C fallback stays executable on
 * machines that have neither AVX-512 nor AVX2. These functions must only be
 * called after llh_runtime_has_avx2() reported support.
 *
 * Calling convention note: vector values are never passed or returned by value
 * across non-inlined functions, they travel through pointers. MinGW GCC 8
 * mishandles the by-value __m256i convention once a function is not inlined
 * (for example at -Os); pointer parameters avoid that defect entirely.
 *
 * The column layout matches the AVX-512 kernels:
 *   c0 = { s0,  s4,  s8, s12, s16, s20, 0, 0 }
 *   c1 = { s1,  s5,  s9, s13, s17, s21, 0, 0 }
 *   c2 = { s2,  s6, s10, s14, s18, s22, 0, 0 }
 *   c3 = { s3,  s7, s11, s15, s19, s23, 0, 0 }
 *
 * The control flow is serial and identical to the AVX-512 kernels and to the C
 * reference: blocks are absorbed in order, rounds run 0..15 in order, and each
 * block performs save -> permute -> capacity feedback -> rate XOR in order.
 */

#include <immintrin.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define LLH_AVX2_TARGET __attribute__((target("avx2")))
#define LLH_AVX2_INLINE \
    __attribute__((target("avx2"))) __attribute__((always_inline)) static inline
#else
#define LLH_AVX2_TARGET
#define LLH_AVX2_INLINE static
#endif

#if !defined(__x86_64__) && !defined(_M_X64)
/* Nothing to build on non-x86 targets; the C fallback covers them. */
typedef int llh_avx2_translation_unit_placeholder;
#else

#define LLH_AVX2_RATE_BYTES 32
#define LLH_AVX2_ROUNDS 16

static const uint32_t LLH_AVX2_SHIFT[4][8] = {
    { 3u, 8u, 21u, 10u, 7u, 12u, 0u, 0u },
    { 16u, 29u, 18u, 15u, 20u, 1u, 0u, 0u },
    { 13u, 2u, 31u, 4u, 17u, 6u, 0u, 0u },
    { 26u, 23u, 28u, 9u, 30u, 27u, 0u, 0u }
};

/* 32 - left shift amount; a count of 32 produces zero, which lane 0 needs. */
static const uint32_t LLH_AVX2_SHIFT_R[4][8] = {
    { 29u, 24u, 11u, 22u, 25u, 20u, 32u, 32u },
    { 16u, 3u, 14u, 17u, 12u, 31u, 32u, 32u },
    { 19u, 30u, 1u, 28u, 15u, 26u, 32u, 32u },
    { 6u, 9u, 4u, 23u, 2u, 5u, 32u, 32u }
};

static const uint32_t LLH_AVX2_BUILD[4][8] = {
    { 1u, 2u, 3u, 5u, 0u, 4u, 6u, 7u },
    { 2u, 0u, 4u, 1u, 5u, 3u, 6u, 7u },
    { 4u, 5u, 1u, 2u, 3u, 0u, 6u, 7u },
    { 5u, 3u, 0u, 4u, 2u, 1u, 6u, 7u }
};

static const uint32_t LLH_AVX2_FAMILY_ROT[3][8] = {
    { 1u, 2u, 3u, 4u, 5u, 0u, 6u, 7u },
    { 2u, 3u, 4u, 5u, 0u, 1u, 6u, 7u },
    { 3u, 4u, 5u, 0u, 1u, 2u, 6u, 7u }
};

static const uint32_t LLH_AVX2_COMPLEMENT[8] = {
    0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0u
};

static const uint32_t LLH_AVX2_CAPACITY[8] = {
    0u, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u
};

static const uint32_t LLH_AVX2_LOW2[8] = {
    0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0u, 0u, 0u, 0u
};

static const uint32_t LLH_AVX2_RATE_IDX[4][8] = {
    { 0u, 4u, 0u, 0u, 0u, 0u, 0u, 0u },
    { 1u, 5u, 0u, 0u, 0u, 0u, 0u, 0u },
    { 2u, 6u, 0u, 0u, 0u, 0u, 0u, 0u },
    { 3u, 7u, 0u, 0u, 0u, 0u, 0u, 0u }
};

static const uint32_t LLH_AVX2_RC[LLH_AVX2_ROUNDS][8] = {
    { 0u, 0u, 0u, 0u, 0u, 0xB7E15162u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x8AED2A6Au, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0xBF715880u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x9CF4F3C7u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x62E7160Fu, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x38B4DA56u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0xA784D904u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x5190CFEFu, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x324E7738u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x926CFBE5u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0xF4BF8D8Du, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x8C31D763u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0xDA06C80Au, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0xBB1185EBu, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x4F7C7B57u, 0u, 0u },
    { 0u, 0u, 0u, 0u, 0u, 0x57F59584u, 0u, 0u }
};

LLH_AVX2_INLINE __m256i llh_avx2_load8(const uint32_t table[8])
{
    return _mm256_loadu_si256((const __m256i *)(const void *)table);
}

#define LLH_XOR3(a, b, c) _mm256_xor_si256(_mm256_xor_si256((a), (b)), (c))

/*
 * Same boolean function as the AVX-512 kernels' vpternlogd 0x6C. The truth
 * table of 0x6C is b ^ (a & c), i.e. XOR-AND rather than a majority; the two
 * AVX2 instructions below reproduce it bit-exactly.
 */
#define LLH_XORAND(a, b, c) _mm256_xor_si256((b), _mm256_and_si256((a), (c)))

#define LLH_ROTL_VAR(v, left, right) \
    _mm256_or_si256(_mm256_sllv_epi32((v), (left)), _mm256_srlv_epi32((v), (right)))

/* f = build( column ^ mixed ^ complement ), mixed = rot2 ^ (rot1 & rot3) */
LLH_AVX2_INLINE __m256i llh_avx2_bool_build(
    __m256i column,
    __m256i rot1_idx,
    __m256i rot2_idx,
    __m256i rot3_idx,
    __m256i complement,
    __m256i build_perm)
{
    const __m256i rot1 = _mm256_permutevar8x32_epi32(column, rot1_idx);
    const __m256i rot2 = _mm256_permutevar8x32_epi32(column, rot2_idx);
    const __m256i rot3 = _mm256_permutevar8x32_epi32(column, rot3_idx);
    const __m256i mixed = LLH_XORAND(rot1, rot2, rot3);
    const __m256i complemented = LLH_XOR3(column, mixed, complement);

    return _mm256_permutevar8x32_epi32(complemented, build_perm);
}

/* Rounds run strictly 0..15; c[] holds the four state columns. */
LLH_AVX2_TARGET
static void llh_avx2_permute_columns(__m256i c[4])
{
    /*
     * The three family-rotation indices and the complement mask are the same in
     * every round, so they stay in registers for the whole permutation. The
     * linear-mix index differs per column, and vpermd needs its index in a
     * register, so those four are loaded per round: reloading four beats
     * reloading the shared ones sixteen times.
     */
    const __m256i rot1_idx = llh_avx2_load8(LLH_AVX2_FAMILY_ROT[0]);
    const __m256i rot2_idx = llh_avx2_load8(LLH_AVX2_FAMILY_ROT[1]);
    const __m256i rot3_idx = llh_avx2_load8(LLH_AVX2_FAMILY_ROT[2]);
    const __m256i complement = llh_avx2_load8(LLH_AVX2_COMPLEMENT);
    int round;

    for (round = 0; round < LLH_AVX2_ROUNDS; round++) {
        const __m256i f0 = llh_avx2_bool_build(c[0], rot1_idx, rot2_idx,
                                               rot3_idx, complement,
                                               llh_avx2_load8(LLH_AVX2_BUILD[0]));
        const __m256i f1 = llh_avx2_bool_build(c[1], rot1_idx, rot2_idx,
                                               rot3_idx, complement,
                                               llh_avx2_load8(LLH_AVX2_BUILD[1]));
        const __m256i f2 = llh_avx2_bool_build(c[2], rot1_idx, rot2_idx,
                                               rot3_idx, complement,
                                               llh_avx2_load8(LLH_AVX2_BUILD[2]));
        const __m256i f3 = llh_avx2_bool_build(c[3], rot1_idx, rot2_idx,
                                               rot3_idx, complement,
                                               llh_avx2_load8(LLH_AVX2_BUILD[3]));

        const __m256i m0 = LLH_XOR3(f1, f2, f3);
        const __m256i m1 = LLH_XOR3(f0, f2, f3);
        const __m256i m2 = LLH_XOR3(f0, f1, f3);
        const __m256i m3 = LLH_XOR3(f0, f1, f2);

        c[0] = LLH_ROTL_VAR(m0, llh_avx2_load8(LLH_AVX2_SHIFT[0]),
                            llh_avx2_load8(LLH_AVX2_SHIFT_R[0]));
        c[1] = LLH_ROTL_VAR(m1, llh_avx2_load8(LLH_AVX2_SHIFT[1]),
                            llh_avx2_load8(LLH_AVX2_SHIFT_R[1]));
        c[2] = LLH_ROTL_VAR(m2, llh_avx2_load8(LLH_AVX2_SHIFT[2]),
                            llh_avx2_load8(LLH_AVX2_SHIFT_R[2]));
        c[3] = _mm256_xor_si256(
            LLH_ROTL_VAR(m3, llh_avx2_load8(LLH_AVX2_SHIFT[3]),
                         llh_avx2_load8(LLH_AVX2_SHIFT_R[3])),
            llh_avx2_load8(LLH_AVX2_RC[round]));
    }
}

/* rate word k -> column (k & 3), lane (k >> 2); the remaining lanes get 0 */
LLH_AVX2_TARGET
static void llh_avx2_rate_xor(__m256i c[4], const void *block)
{
    const __m256i low2 = llh_avx2_load8(LLH_AVX2_LOW2);
    const __m256i words = _mm256_loadu_si256((const __m256i *)block);
    int col;

    for (col = 0; col < 4; col++) {
        const __m256i picked =
            _mm256_permutevar8x32_epi32(words, llh_avx2_load8(LLH_AVX2_RATE_IDX[col]));

        c[col] = _mm256_xor_si256(c[col], _mm256_and_si256(picked, low2));
    }
}

/* save -> permute -> capacity feedback, matching hash_process_block_i2() */
LLH_AVX2_TARGET
static void llh_avx2_block_transition(__m256i c[4])
{
    const __m256i p0 = c[0];
    const __m256i p1 = c[1];
    const __m256i p2 = c[2];
    const __m256i p3 = c[3];
    const __m256i capacity = llh_avx2_load8(LLH_AVX2_CAPACITY);

    llh_avx2_permute_columns(c);

    c[0] = _mm256_xor_si256(c[0], _mm256_and_si256(p0, capacity));
    c[1] = _mm256_xor_si256(c[1], _mm256_and_si256(p1, capacity));
    c[2] = _mm256_xor_si256(c[2], _mm256_and_si256(p2, capacity));
    c[3] = _mm256_xor_si256(c[3], _mm256_and_si256(p3, capacity));
}

LLH_AVX2_TARGET
static void llh_avx2_init_columns(__m256i c[4], uint64_t len_bits)
{
    const __m256i zero = _mm256_setzero_si256();

    c[0] = zero;
    c[1] = zero;
    c[2] = _mm256_setr_epi32(0, 0, 0, 0, 0, (int)(uint32_t)len_bits, 0, 0);
    c[3] = _mm256_setr_epi32(0, 0, 0, 0, 0, (int)(uint32_t)(len_bits >> 32), 0, 0);
}

LLH_AVX2_TARGET
static void llh_avx2_squeeze(const __m256i c[4], uint8_t *out)
{
    const __m256i t0 = _mm256_unpacklo_epi32(c[0], c[1]);
    const __m256i t1 = _mm256_unpacklo_epi32(c[2], c[3]);
    const __m256i u0 = _mm256_unpacklo_epi64(t0, t1);
    const __m256i u1 = _mm256_unpackhi_epi64(t0, t1);
    const __m256i words = _mm256_permute2x128_si256(u0, u1, 0x20);

    _mm256_storeu_si256((__m256i *)(void *)out, words);
}

/* Absorbs one block built from `valid` message bytes plus 0xFF fill. */
LLH_AVX2_TARGET
static void llh_avx2_absorb_tail(__m256i c[4], const uint8_t *data, size_t valid)
{
    uint8_t block[LLH_AVX2_RATE_BYTES];

    memset(block, 0xFF, sizeof(block));
    memcpy(block, data, valid);

    llh_avx2_block_transition(c);
    llh_avx2_rate_xor(c, block);
}

LLH_AVX2_TARGET
void llh_permutation_columns_avx2(void *columns)
{
    uint8_t *base = (uint8_t *)columns;
    __m256i c[4];

    c[0] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 0));
    c[1] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 32));
    c[2] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 64));
    c[3] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 96));

    llh_avx2_permute_columns(c);

    _mm256_storeu_si256((__m256i *)(void *)(base + 0), c[0]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 32), c[1]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 64), c[2]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 96), c[3]);
}

LLH_AVX2_TARGET
void llh_absorb_columns_avx2(void *columns, const uint8_t *data, size_t len)
{
    uint8_t *base = (uint8_t *)columns;
    __m256i c[4];
    size_t blocks = len / LLH_AVX2_RATE_BYTES;
    size_t tail = len % LLH_AVX2_RATE_BYTES;
    size_t i;

    c[0] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 0));
    c[1] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 32));
    c[2] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 64));
    c[3] = _mm256_loadu_si256((const __m256i *)(const void *)(base + 96));

    for (i = 0; i < blocks; i++) {
        llh_avx2_block_transition(c);
        llh_avx2_rate_xor(c, data + i * LLH_AVX2_RATE_BYTES);
    }

    if (tail != 0u) {
        llh_avx2_absorb_tail(c, data + blocks * LLH_AVX2_RATE_BYTES, tail);
    }

    _mm256_storeu_si256((__m256i *)(void *)(base + 0), c[0]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 32), c[1]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 64), c[2]);
    _mm256_storeu_si256((__m256i *)(void *)(base + 96), c[3]);
}

LLH_AVX2_TARGET
void llh_hash_avx2(const uint8_t *data, size_t len, uint64_t len_bits, uint8_t *out)
{
    __m256i c[4];
    size_t blocks = len / LLH_AVX2_RATE_BYTES;
    size_t tail = len % LLH_AVX2_RATE_BYTES;
    size_t i;

    llh_avx2_init_columns(c, len_bits);

    for (i = 0; i < blocks; i++) {
        llh_avx2_block_transition(c);
        llh_avx2_rate_xor(c, data + i * LLH_AVX2_RATE_BYTES);
    }

    if (tail != 0u) {
        llh_avx2_absorb_tail(c, data + blocks * LLH_AVX2_RATE_BYTES, tail);
    }

    llh_avx2_permute_columns(c);
    llh_avx2_squeeze(c, out);
}

#endif /* x86-64 */
