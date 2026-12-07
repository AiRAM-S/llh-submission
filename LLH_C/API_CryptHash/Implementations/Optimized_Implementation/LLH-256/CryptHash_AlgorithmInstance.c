/*
The software is provided by the Institute of Commercial Cryptography Standards
(ICCS), and is used for algorithm submissions in the Next-generation Commercial
Cryptographic Algorithms Program (NGCC).

ICCS doesn't represent or warrant that the operation of the software will be
uninterrupted or error-free in all cases. ICCS will take no responsibility for
the use of the software or the results thereof, if the software is used for any
other purposes.
*/

/*
 * LLH-256 optimized API wrapper for the GB vector backends.
 *
 * The scalar pipeline is included below; AVX2 and optional AVX-512 assembly
 * backends are separate translation units selected by the build and CPU.
 * Internal names use the llh_ namespace to coexist with the other instances.
 *
 * Local adaptations to the GB package:
 * - all backend rotation tables follow the June 30 LLH specification;
 * - API tail bits arrive MSB-first and are placed in low-bit order before
 *   padding high bits with ones (section 2.2.1: two bits 10 become 0xFD).
 * The public interface, argument checks and independent KAT remain unchanged.
 */

#include "CryptHash_AlgorithmInstance.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LLH_CRYPT_HASH_SUCCESS 0
#define LLH_CRYPT_HASH_UNSUPPORTED_DIGEST -1
#define LLH_CRYPT_HASH_INVALID_ARG -2
#define HIGH_N_BIT_MASK(N) ((unsigned char)((~0U) << (8 - (N))))

/* LLH-256 core configuration and internal symbol names. */

#define W 32

/* Keeps the core's generic names out of the global namespace. */
#define hash_init llh_hash_init
#define hash_absorb llh_hash_absorb
#define hash_final llh_hash_final
#define hash_message llh_hash_message
#define hash llh_hash
#define hash_i2 llh_hash_i2
#include "llh_core.c"

/*
 * Official API entry for the current LLH instance.
 *
 * This function is the public entry used by the KAT generator and external
 * callers. It enforces the LLH-256 digest length, validates the message length,
 * and dispatches to the fast byte-aligned path or the bit-precise fallback path
 * when the input length is not a multiple of 8 bits.
 *
 * Byte-aligned inputs use the one-shot fast path; non-byte-aligned inputs are
 * handled with the bit-level absorb/final logic to preserve the original
 * API_CryptHash semantics (MSB-first handling for trailing partial bytes).
 */
static unsigned char reverse_low_bits(unsigned char x, unsigned int n)
{
    unsigned char y = 0;

    for (unsigned int i = 0; i < n; i++) {
        y = (unsigned char)((y << 1) | (x & 1U));
        x = (unsigned char)(x >> 1);
    }

    return y;
}

int CryptHash(int digest_len_bits,
              const unsigned char *msg,
              unsigned long long msg_len_bits,
              unsigned char *digest)
{
    size_t full_bytes;
    unsigned int rem_bits;

    if (!digest) {
        return LLH_CRYPT_HASH_INVALID_ARG;
    }
    if (digest_len_bits != DIGEST_BIT_LENGTH) {
        return LLH_CRYPT_HASH_UNSUPPORTED_DIGEST;
    }
    if (msg_len_bits > 0ULL && msg == NULL) {
        return LLH_CRYPT_HASH_INVALID_ARG;
    }
    if ((msg_len_bits / 8ULL) > (unsigned long long)SIZE_MAX) {
        return LLH_CRYPT_HASH_INVALID_ARG;
    }

    full_bytes = (size_t)(msg_len_bits / 8ULL);
    rem_bits = (unsigned int)(msg_len_bits & 0x7ULL);

    if (rem_bits == 0U) {
        hash_i2(msg, full_bytes, digest);
        return LLH_CRYPT_HASH_SUCCESS;
    }

    {
        unsigned char last_byte;
        unsigned char tail;
        HashCtx ctx;

        /* One pipeline for every tier; the vector backends are chosen inside
         * the core, so this branch no longer needs its own _i2 entry points. */
        hash_init(&ctx, (uint64_t)msg_len_bits);
        if (full_bytes > 0U) {
            hash_absorb(&ctx, msg, full_bytes);
        }

        tail = (unsigned char)(msg[full_bytes] >> (8U - rem_bits));
        tail = reverse_low_bits(tail, rem_bits);
        last_byte = (unsigned char)(tail | (unsigned char)(0xFFU << rem_bits));
        hash_absorb(&ctx, &last_byte, 1);
        hash_final(&ctx, digest);
    }

    return LLH_CRYPT_HASH_SUCCESS;
}
