/*
 * LLH-256 core: state, round function, hash pipeline and vector-tier dispatch.
 *
 * This file is #included by CryptHash_AlgorithmInstance.c (which defines W and
 * provides the public CryptHash entry), so it is not compiled on its own.
 *
 * Layering
 * --------
 *   portable scalar C99   fallback for this optimized implementation
 *   AVX2 tier             llh_avx2.c          (baseline SIMD of the x86 guide)
 *   AVX-512 tier          asm/llh_256_avx512.asm  (hand-written assembly kernel)
 *
 * This file contains no intrinsics and no inline assembly at all: the tiers are
 * reached through six extern declarations over a plain 128-byte column buffer,
 * and a tier exists only if its object was linked. That keeps the reference
 * version verifiably free of architecture extensions and keeps every vector ABI
 * defect out of the C core.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if !defined(W)
#error "W must be defined before including llh_core.c"
#endif

/*
 * Build-time configuration.
 *
 * LLH_PURE_C            reference version: no vector tier, no CPUID query.
 * LLH_WITH_AVX2         link llh_avx2.c (AVX2 tier).
 * LLH_WITH_AVX512_ASM   link asm/llh_256_avx512.asm (AVX-512 tier).
 *
 * With none of them defined the whole translation unit is portable C99 only, so
 * a plain `gcc -std=c99` build links without extra objects.
 */
#if !defined(LLH_PURE_C)
#define LLH_PURE_C 0
#endif

#if !defined(LLH_WITH_AVX2)
#define LLH_WITH_AVX2 0
#endif

#if !defined(LLH_WITH_AVX512_ASM)
#define LLH_WITH_AVX512_ASM 0
#endif

#if LLH_PURE_C
#define LLH_ENABLE_AVX2_PATH 0
#define LLH_ENABLE_AVX512_ASM 0
#else
#define LLH_ENABLE_AVX2_PATH (LLH_WITH_AVX2 ? 1 : 0)
#define LLH_ENABLE_AVX512_ASM (LLH_WITH_AVX512_ASM ? 1 : 0)
#endif

/*
 * The vector tiers implement exactly the 32-bit word instance. A 64-bit
 * instance (LLH-512) needs its own kernel, so fail loudly instead of silently
 * producing wrong digests.
 */
#if (W != 32) && (LLH_ENABLE_AVX2_PATH || LLH_ENABLE_AVX512_ASM)
#error "the AVX2 and AVX-512 tiers implement the 32-bit word instance (W=32) only"
#endif

/*---------------------------------------------------------------------------
 * Algorithm constants
 *-------------------------------------------------------------------------*/

#define ROWS 24
#define RATE_ROWS 8
#define CAP_ROWS 16

typedef uint32_t word_t;

#define RATE_BITS (RATE_ROWS * W)
#define RATE_BYTES (RATE_BITS / 8)
#define OUTPUT_BYTES RATE_BYTES
#define NR_DEFAULT (8 + (W / 32) * 8)

#define WORD_NOT(a) (~(a))
#define WORD_XOR(a, b) ((a) ^ (b))
#define WORD_AND(a, b) ((a) & (b))

static inline word_t llh_rotl(word_t x, unsigned int n)
{
    n &= 31u;
    return n ? (word_t)((x << n) | (x >> (32u - n))) : x;
}

typedef struct {
    word_t row[ROWS];
} State;

typedef struct {
    State state;
    uint8_t buf[RATE_BYTES];
    size_t buf_len;
} HashCtx;

static const int SIGMA[ROWS] = {
    3, 16, 13, 26, 8, 29, 2, 23,
    21, 18, 31, 28, 10, 15, 4, 9,
    7, 20, 17, 30, 12, 1, 6, 27
};

static const word_t RC[16] = {
    0xB7E15162u, 0x8AED2A6Au, 0xBF715880u, 0x9CF4F3C7u,
    0x62E7160Fu, 0x38B4DA56u, 0xA784D904u, 0x5190CFEFu,
    0x324E7738u, 0x926CFBE5u, 0xF4BF8D8Du, 0x8C31D763u,
    0xDA06C80Au, 0xBB1185EBu, 0x4F7C7B57u, 0x57F59584u
};

/*---------------------------------------------------------------------------
 * Byte order helpers (this instance is little-endian, as the submission
 * requirements specify)
 *-------------------------------------------------------------------------*/

#define LLH_LOAD_U32_LE(src)                                                  \
    ((uint32_t)((src)[0]) | ((uint32_t)((src)[1]) << 8) |                    \
     ((uint32_t)((src)[2]) << 16) | ((uint32_t)((src)[3]) << 24))

#define LLH_STORE_U32_LE(dst, value)                                          \
    do {                                                                      \
        uint8_t *llh_dst_ = (dst);                                            \
        uint32_t llh_value_ = (uint32_t)(value);                              \
        llh_dst_[0] = (uint8_t)llh_value_;                                    \
        llh_dst_[1] = (uint8_t)(llh_value_ >> 8);                             \
        llh_dst_[2] = (uint8_t)(llh_value_ >> 16);                            \
        llh_dst_[3] = (uint8_t)(llh_value_ >> 24);                            \
    } while (0)

static inline word_t load_word(const uint8_t *p)
{
    return LLH_LOAD_U32_LE(p);
}

static inline void store_word(uint8_t *p, word_t w)
{
    LLH_STORE_U32_LE(p, w);
}

/*---------------------------------------------------------------------------
 * Portable scalar round function
 *-------------------------------------------------------------------------*/

#define LLH_MIX_FAMILY(dst, a, b, c, d)                                 \
    do {                                                                \
        state[(dst) + 0] = WORD_XOR(T[(b)], WORD_XOR(T[(c)], T[(d)])); \
        state[(dst) + 1] = WORD_XOR(T[(a)], WORD_XOR(T[(c)], T[(d)])); \
        state[(dst) + 2] = WORD_XOR(T[(a)], WORD_XOR(T[(b)], T[(d)])); \
        state[(dst) + 3] = WORD_XOR(T[(a)], WORD_XOR(T[(b)], T[(c)])); \
    } while (0)

static void llh_round(word_t *state, word_t rc)
{
    word_t T[ROWS];

    T[0] = WORD_NOT(WORD_XOR(state[0], WORD_XOR(state[8], WORD_AND(state[4], state[12]))));
    T[4] = WORD_NOT(WORD_XOR(state[4], WORD_XOR(state[12], WORD_AND(state[8], state[16]))));
    T[8] = WORD_XOR(state[8], WORD_XOR(state[16], WORD_AND(state[12], state[20])));
    T[12] = WORD_NOT(WORD_XOR(state[12], WORD_XOR(state[20], WORD_AND(state[16], state[0]))));
    T[16] = WORD_NOT(WORD_XOR(state[16], WORD_XOR(state[0], WORD_AND(state[20], state[4]))));
    T[20] = WORD_XOR(state[20], WORD_XOR(state[4], WORD_AND(state[0], state[8])));

    T[1] = WORD_NOT(WORD_XOR(state[1], WORD_XOR(state[9], WORD_AND(state[5], state[13]))));
    T[5] = WORD_NOT(WORD_XOR(state[5], WORD_XOR(state[13], WORD_AND(state[9], state[17]))));
    T[9] = WORD_XOR(state[9], WORD_XOR(state[17], WORD_AND(state[13], state[21])));
    T[13] = WORD_NOT(WORD_XOR(state[13], WORD_XOR(state[21], WORD_AND(state[17], state[1]))));
    T[17] = WORD_NOT(WORD_XOR(state[17], WORD_XOR(state[1], WORD_AND(state[21], state[5]))));
    T[21] = WORD_XOR(state[21], WORD_XOR(state[5], WORD_AND(state[1], state[9])));

    T[2] = WORD_NOT(WORD_XOR(state[2], WORD_XOR(state[10], WORD_AND(state[6], state[14]))));
    T[6] = WORD_NOT(WORD_XOR(state[6], WORD_XOR(state[14], WORD_AND(state[10], state[18]))));
    T[10] = WORD_XOR(state[10], WORD_XOR(state[18], WORD_AND(state[14], state[22])));
    T[14] = WORD_NOT(WORD_XOR(state[14], WORD_XOR(state[22], WORD_AND(state[18], state[2]))));
    T[18] = WORD_NOT(WORD_XOR(state[18], WORD_XOR(state[2], WORD_AND(state[22], state[6]))));
    T[22] = WORD_XOR(state[22], WORD_XOR(state[6], WORD_AND(state[2], state[10])));

    T[3] = WORD_NOT(WORD_XOR(state[3], WORD_XOR(state[11], WORD_AND(state[7], state[15]))));
    T[7] = WORD_NOT(WORD_XOR(state[7], WORD_XOR(state[15], WORD_AND(state[11], state[19]))));
    T[11] = WORD_XOR(state[11], WORD_XOR(state[19], WORD_AND(state[15], state[23])));
    T[15] = WORD_NOT(WORD_XOR(state[15], WORD_XOR(state[23], WORD_AND(state[19], state[3]))));
    T[19] = WORD_NOT(WORD_XOR(state[19], WORD_XOR(state[3], WORD_AND(state[23], state[7]))));
    T[23] = WORD_XOR(state[23], WORD_XOR(state[7], WORD_AND(state[3], state[11])));

    LLH_MIX_FAMILY(0, 4, 9, 18, 23);
    LLH_MIX_FAMILY(4, 8, 1, 22, 15);
    LLH_MIX_FAMILY(8, 12, 17, 6, 3);
    LLH_MIX_FAMILY(12, 20, 5, 10, 19);
    LLH_MIX_FAMILY(16, 0, 21, 14, 11);
    LLH_MIX_FAMILY(20, 16, 13, 2, 7);

    for (int i = 0; i < ROWS; i++) {
        state[i] = llh_rotl(state[i], (unsigned int)SIGMA[i]);
    }
    state[23] = WORD_XOR(state[23], rc);
}

static void permutation_scalar(State *s)
{
    for (int round = 0; round < NR_DEFAULT; round++) {
        llh_round(s->row, RC[round]);
    }
}

/*---------------------------------------------------------------------------
 * Vector tier interface
 *---------------------------------------------------------------------------
 * Every tier works on the same 128-byte column buffer:
 *
 *   word[0] = { s0,  s4,  s8, s12, s16, s20, 0, 0 }
 *   word[1] = { s1,  s5,  s9, s13, s17, s21, 0, 0 }
 *   word[2] = { s2,  s6, s10, s14, s18, s22, 0, 0 }
 *   word[3] = { s3,  s7, s11, s15, s19, s23, 0, 0 }
 *
 * Lane 6 and 7 are never read back, so the padding lanes cannot influence the
 * digest. Because the buffer is a plain uint32_t array, no vector type ever
 * crosses a function boundary, which is what keeps the tiers ABI-safe.
 */
#if LLH_ENABLE_AVX512_ASM || LLH_ENABLE_AVX2_PATH
typedef struct {
    uint32_t word[4][8];
} Columns;
#endif

#if LLH_ENABLE_AVX512_ASM
extern void llh_permutation_columns_avx512(void *columns);
extern void llh_absorb_columns_avx512(void *columns, const uint8_t *data, size_t len);
extern void llh_hash_avx512(const uint8_t *data, size_t len, uint64_t len_bits, uint8_t *out);
#endif

#if LLH_ENABLE_AVX2_PATH
extern void llh_permutation_columns_avx2(void *columns);
extern void llh_absorb_columns_avx2(void *columns, const uint8_t *data, size_t len);
extern void llh_hash_avx2(const uint8_t *data, size_t len, uint64_t len_bits, uint8_t *out);
#endif

#if LLH_ENABLE_AVX512_ASM || LLH_ENABLE_AVX2_PATH
static void columns_from_state(const State *state, Columns *out)
{
    int col;
    int lane;

    for (col = 0; col < 4; col++) {
        for (lane = 0; lane < 6; lane++) {
            out->word[col][lane] = state->row[lane * 4 + col];
        }
        out->word[col][6] = 0u;
        out->word[col][7] = 0u;
    }
}

static void state_from_columns(State *state, const Columns *cols)
{
    int col;
    int lane;

    for (lane = 0; lane < 6; lane++) {
        for (col = 0; col < 4; col++) {
            state->row[lane * 4 + col] = cols->word[col][lane];
        }
    }
}
#endif

/*---------------------------------------------------------------------------
 * Run-time tier selection
 *-------------------------------------------------------------------------*/

#define LLH_TIER_SCALAR 0
#define LLH_TIER_AVX2 1
#define LLH_TIER_AVX512 2

#if LLH_ENABLE_AVX512_ASM || LLH_ENABLE_AVX2_PATH
/*
 * Widest tier this CPU supports and this build linked in, queried once. With
 * no vector tier linked the whole helper is compiled out, so the reference
 * version never touches CPUID.
 */
static int llh_tier(void)
{
    static int cached = -1;

    if (cached < 0) {
        int tier = LLH_TIER_SCALAR;

        __builtin_cpu_init();
#if LLH_ENABLE_AVX2_PATH
        if (__builtin_cpu_supports("avx2")) {
            tier = LLH_TIER_AVX2;
        }
#endif
#if LLH_ENABLE_AVX512_ASM
        if (__builtin_cpu_supports("avx512f") &&
            __builtin_cpu_supports("avx512dq") &&
            __builtin_cpu_supports("avx512bw") &&
            __builtin_cpu_supports("avx512vl")) {
            tier = LLH_TIER_AVX512;
        }
#endif
        cached = tier;
    }
    return cached;
}
#endif

/* One 16-round permutation, on whichever tier this CPU and build allow. */
static void permutation_dispatch(State *s)
{
#if LLH_ENABLE_AVX512_ASM
    if (llh_tier() == LLH_TIER_AVX512) {
        Columns cols;

        columns_from_state(s, &cols);
        llh_permutation_columns_avx512(cols.word);
        state_from_columns(s, &cols);
        return;
    }
#endif
#if LLH_ENABLE_AVX2_PATH
    if (llh_tier() >= LLH_TIER_AVX2) {
        Columns cols;

        columns_from_state(s, &cols);
        llh_permutation_columns_avx2(cols.word);
        state_from_columns(s, &cols);
        return;
    }
#endif
    permutation_scalar(s);
}

/*---------------------------------------------------------------------------
 * Absorb / finalise
 *-------------------------------------------------------------------------*/

static void xor_rate(State *s, const uint8_t *block)
{
    for (int i = 0; i < RATE_ROWS; i++) {
        s->row[i] = WORD_XOR(s->row[i], load_word(block + i * (W / 8)));
    }
}

static void squeeze_rate(const State *s, uint8_t *out)
{
    for (int i = 0; i < RATE_ROWS; i++) {
        store_word(out + i * (W / 8), s->row[i]);
    }
}

/*
 * One block transition, matching the algorithm definition:
 *   snapshot the capacity, permute, feed the capacity back, XOR the rate block.
 * Only the capacity words are fed back, so only they are snapshotted.
 */
static void state_transition(State *state, const uint8_t *block)
{
    word_t prev_capacity[CAP_ROWS];
    int i;

    memcpy(prev_capacity, &state->row[RATE_ROWS], sizeof(prev_capacity));

    permutation_dispatch(state);

    for (i = 0; i < CAP_ROWS; i++) {
        state->row[RATE_ROWS + i] =
            WORD_XOR(state->row[RATE_ROWS + i], prev_capacity[i]);
    }
    xor_rate(state, block);
}

/*
 * Absorbs `blocks` complete rate blocks. A vector tier handles the whole run
 * inside one kernel call so the state stays in registers across blocks; the
 * scalar tier walks them one at a time. Both orders are identical.
 */
static void absorb_full_blocks(State *state, const uint8_t *data, size_t blocks)
{
#if LLH_ENABLE_AVX512_ASM
    if (llh_tier() == LLH_TIER_AVX512) {
        Columns cols;

        columns_from_state(state, &cols);
        llh_absorb_columns_avx512(cols.word, data, blocks * RATE_BYTES);
        state_from_columns(state, &cols);
        return;
    }
#endif
#if LLH_ENABLE_AVX2_PATH
    if (llh_tier() >= LLH_TIER_AVX2) {
        Columns cols;

        columns_from_state(state, &cols);
        llh_absorb_columns_avx2(cols.word, data, blocks * RATE_BYTES);
        state_from_columns(state, &cols);
        return;
    }
#endif
    while (blocks-- != 0u) {
        state_transition(state, data);
        data += RATE_BYTES;
    }
}

/*
 * Initialises the hash state with the message length tracked in the last two
 * state words. This is what domain-separates the length encoding, so it must
 * happen before any block is absorbed.
 */
void hash_init(HashCtx *ctx, uint64_t msg_len_bits)
{
    memset(ctx, 0, sizeof(*ctx));

    ctx->state.row[22] = (uint32_t)(msg_len_bits & 0xFFFFFFFFu);
    ctx->state.row[23] = (uint32_t)(msg_len_bits >> 32);
}

void hash_absorb(HashCtx *ctx, const uint8_t *data, size_t len)
{
    if (len == 0u) {
        return;
    }

    if (ctx->buf_len != 0u) {
        size_t take = RATE_BYTES - ctx->buf_len;

        if (take > len) {
            take = len;
        }
        memcpy(ctx->buf + ctx->buf_len, data, take);
        ctx->buf_len += take;
        data += take;
        len -= take;

        if (ctx->buf_len < RATE_BYTES) {
            return;
        }
        state_transition(&ctx->state, ctx->buf);
        ctx->buf_len = 0u;
    }

    if (len >= RATE_BYTES) {
        size_t blocks = len / RATE_BYTES;

        absorb_full_blocks(&ctx->state, data, blocks);
        data += blocks * RATE_BYTES;
        len -= blocks * RATE_BYTES;
    }

    if (len != 0u) {
        memcpy(ctx->buf, data, len);
        ctx->buf_len = len;
    }
}

void hash_final(HashCtx *ctx, uint8_t *out)
{
    uint8_t final_block[RATE_BYTES];

    if (ctx->buf_len != 0u) {
        memcpy(final_block, ctx->buf, ctx->buf_len);
        memset(final_block + ctx->buf_len, 0xFF, RATE_BYTES - ctx->buf_len);
        state_transition(&ctx->state, final_block);
        ctx->buf_len = 0u;
    }

    permutation_dispatch(&ctx->state);
    squeeze_rate(&ctx->state, out);
}

/*---------------------------------------------------------------------------
 * Entry points
 *-------------------------------------------------------------------------*/

/* Buffered hash with an explicit bit length; used by the bit-precise path. */
void hash_message(const uint8_t *msg, size_t msg_len, uint64_t msg_len_bits, uint8_t *out)
{
    HashCtx ctx;

    hash_init(&ctx, msg_len_bits);
    hash_absorb(&ctx, msg, msg_len);
    hash_final(&ctx, out);
}

/* Buffered hash of a byte-aligned message: the portable reference version. */
void hash(const uint8_t *msg, size_t msg_len, uint8_t *out)
{
    hash_message(msg, msg_len, (uint64_t)msg_len * 8ULL, out);
}

/*
 * Byte-aligned one-shot entry used by the public API.
 *
 * A vector tier exposes a fused kernel that runs initialise -> absorb -> final
 * permutation -> squeeze inside one call, which removes every state marshal of
 * the buffered pipeline. On a CPU without a linked tier the call degrades to the
 * portable path with identical semantics.
 */
void hash_i2(const uint8_t *msg, size_t msg_len, uint8_t *out)
{
    uint64_t msg_len_bits = (uint64_t)msg_len * 8ULL;

#if LLH_ENABLE_AVX512_ASM
    if (llh_tier() == LLH_TIER_AVX512) {
        llh_hash_avx512(msg, msg_len, msg_len_bits, out);
        return;
    }
#endif
#if LLH_ENABLE_AVX2_PATH
    if (llh_tier() >= LLH_TIER_AVX2) {
        llh_hash_avx2(msg, msg_len, msg_len_bits, out);
        return;
    }
#endif
    hash_message(msg, msg_len, msg_len_bits, out);
}
