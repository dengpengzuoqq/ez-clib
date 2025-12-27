#include <cpuid.h>
#include <immintrin.h>
#include <string.h>
#include "ez_aes.h"

static int aes_ni_available = 0;
static int aes_ni_checked = 0;

static __inline int has_aes_ni(void) {
    unsigned int eax, ebx, ecx, edx;
    if (__get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
        return (ecx & bit_AES) != 0;
    }
    return 0;
}

void aes_ni_128_encrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]) {
    __m128i data = _mm_loadu_si128((const __m128i *) in);
    __m128i key_data;

    /* Initial round key addition */
    key_data = _mm_loadu_si128((const __m128i *) key->rk);
    data = _mm_xor_si128(data, key_data);

    /* Main rounds */
    for (int i = 1; i < key->rounds; i++) {
        key_data = _mm_loadu_si128((const __m128i *) (key->rk + 4 * i));
        data = _mm_aesenc_si128(data, key_data);
    }

    /* Final round */
    key_data = _mm_loadu_si128((const __m128i *) (key->rk + 4 * key->rounds));
    data = _mm_aesenclast_si128(data, key_data);

    _mm_storeu_si128((__m128i *) out, data);
}

void aes_ni_128_decrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]) {
    __m128i data = _mm_loadu_si128((const __m128i *) in);
    __m128i key_data;

    /* Initial round key addition */
    key_data = _mm_loadu_si128((const __m128i *) key->rk);
    data = _mm_xor_si128(data, key_data);

    /* Main rounds */
    for (int i = 1; i < key->rounds; i++) {
        key_data = _mm_loadu_si128((const __m128i *) (key->rk + 4 * i));
        data = _mm_aesdec_si128(data, key_data);
    }

    /* Final round */
    key_data = _mm_loadu_si128((const __m128i *) (key->rk + 4 * key->rounds));
    data = _mm_aesdeclast_si128(data, key_data);

    _mm_storeu_si128((__m128i *) out, data);
}

int aes_ni_is_supported(void) {
    if (!aes_ni_checked) {
        aes_ni_available = has_aes_ni();
        aes_ni_checked = 1;
    }
    return aes_ni_available;
}

int aes_ni_128_set_encrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t keylen) {
    __m128i key_schedule[11];
    __m128i temp;

    aes_key->rounds = AES128_ROUNDS;

    key_schedule[0] = _mm_loadu_si128((const __m128i *) key);
    _mm_storeu_si128((__m128i *) aes_key->rk, key_schedule[0]);

    // Round 1
    temp = key_schedule[0];
    temp = _mm_aeskeygenassist_si128(temp, 0x01);
    temp = _mm_shuffle_epi32(temp, 0xff);
    key_schedule[1] = _mm_xor_si128(key_schedule[0], _mm_slli_si128(key_schedule[0], 4));
    key_schedule[1] = _mm_xor_si128(key_schedule[1], _mm_slli_si128(key_schedule[1], 4));
    key_schedule[1] = _mm_xor_si128(key_schedule[1], _mm_slli_si128(key_schedule[1], 4));
    key_schedule[1] = _mm_xor_si128(key_schedule[1], temp);
    _mm_storeu_si128((__m128i *) (aes_key->rk + 4), key_schedule[1]);

    // Round 2
    temp = key_schedule[1];
    temp = _mm_aeskeygenassist_si128(temp, 0x02);
    temp = _mm_shuffle_epi32(temp, 0xff);
    key_schedule[2] = _mm_xor_si128(key_schedule[1], _mm_slli_si128(key_schedule[1], 4));
    key_schedule[2] = _mm_xor_si128(key_schedule[2], _mm_slli_si128(key_schedule[2], 4));
    key_schedule[2] = _mm_xor_si128(key_schedule[2], _mm_slli_si128(key_schedule[2], 4));
    key_schedule[2] = _mm_xor_si128(key_schedule[2], temp);
    _mm_storeu_si128((__m128i *) (aes_key->rk + 8), key_schedule[2]);

    // Round 3
    temp = key_schedule[2];
    temp = _mm_aeskeygenassist_si128(temp, 0x04);
    temp = _mm_shuffle_epi32(temp, 0xff);
    key_schedule[3] = _mm_xor_si128(key_schedule[2], _mm_slli_si128(key_schedule[2], 4));
    key_schedule[3] = _mm_xor_si128(key_schedule[3], _mm_slli_si128(key_schedule[3], 4));
    key_schedule[3] = _mm_xor_si128(key_schedule[3], _mm_slli_si128(key_schedule[3], 4));
    key_schedule[3] = _mm_xor_si128(key_schedule[3], temp);
    _mm_storeu_si128((__m128i *) (aes_key->rk + 12), key_schedule[3]);

    // Continue with remaining rounds...
    for (int i = 4; i <= 10; i++) {
        temp = key_schedule[i - 1];
        switch (i) {
            case 4: temp = _mm_aeskeygenassist_si128(temp, 0x08);
                break;
            case 5: temp = _mm_aeskeygenassist_si128(temp, 0x10);
                break;
            case 6: temp = _mm_aeskeygenassist_si128(temp, 0x20);
                break;
            case 7: temp = _mm_aeskeygenassist_si128(temp, 0x40);
                break;
            case 8: temp = _mm_aeskeygenassist_si128(temp, 0x80);
                break;
            case 9: temp = _mm_aeskeygenassist_si128(temp, 0x1b);
                break;
            case 10: temp = _mm_aeskeygenassist_si128(temp, 0x36);
                break;
        }
        temp = _mm_shuffle_epi32(temp, 0xff);
        key_schedule[i] = _mm_xor_si128(key_schedule[i - 1], _mm_slli_si128(key_schedule[i-1], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], _mm_slli_si128(key_schedule[i], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], _mm_slli_si128(key_schedule[i], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], temp);
        _mm_storeu_si128((__m128i *) (aes_key->rk + 4 * i), key_schedule[i]);
    }

    return 1;
}

int aes_ni_128_set_decrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t keylen) {
    int ret = 0;
    AES_KEY enc_key;
    size_t i;

    // First generate encrypt key schedule using AES-NI
    if (!aes_ni_128_set_encrypt_key(&enc_key, key, keylen)) {
        goto end;
    }

    // Copy rounds
    aes_key->rounds = enc_key.rounds;

    // For AES-NI decryption, we need to:
    // 1. Reverse the key order
    // 2. Apply inverse mix columns to intermediate round keys using aesimc instruction
    for (i = 0; i <= enc_key.rounds; i++) {
        __m128i round_key;
        
        // Load the corresponding encryption round key in reverse order
        round_key = _mm_loadu_si128((const __m128i *) &enc_key.rk[4 * (enc_key.rounds - i)]);
        
        // Apply inverse mix columns to intermediate rounds (not first and last)
        if (i > 0 && i < enc_key.rounds) {
            round_key = _mm_aesimc_si128(round_key);
        }
        
        // Store the transformed round key
        _mm_storeu_si128((__m128i *) &aes_key->rk[4 * i], round_key);
    }

    ret = 1;

end:
    memset(&enc_key, 0, sizeof(AES_KEY));
    return ret;
}

int aes_ni_256_set_encrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t keylen) {
    __m128i key_schedule[15];  // AES-256 needs 15 round keys
    __m128i temp;

    if (keylen != AES256_KEY_SIZE) {
        return 0;
    }

    aes_key->rounds = AES256_ROUNDS;

    // Load first 128-bit key word
    key_schedule[0] = _mm_loadu_si128((const __m128i *) key);
    _mm_storeu_si128((__m128i *) aes_key->rk, key_schedule[0]);

    // Load second 128-bit key word
    key_schedule[1] = _mm_loadu_si128((const __m128i *) (key + 16));
    _mm_storeu_si128((__m128i *) (aes_key->rk + 4), key_schedule[1]);

    // Generate remaining round keys
    for (int i = 2; i <= 14; i++) {
        temp = key_schedule[i - 1];
        
        if (i % 2 == 0) {
            // Even rounds: use keygenassist with rotation and substitution
            switch (i) {
                case 2: temp = _mm_aeskeygenassist_si128(temp, 0x01); break;
                case 4: temp = _mm_aeskeygenassist_si128(temp, 0x02); break;
                case 6: temp = _mm_aeskeygenassist_si128(temp, 0x04); break;
                case 8: temp = _mm_aeskeygenassist_si128(temp, 0x08); break;
                case 10: temp = _mm_aeskeygenassist_si128(temp, 0x10); break;
                case 12: temp = _mm_aeskeygenassist_si128(temp, 0x20); break;
                case 14: temp = _mm_aeskeygenassist_si128(temp, 0x40); break;
            }
            temp = _mm_shuffle_epi32(temp, 0xff);
        }
        
        // Generate new round key
        key_schedule[i] = _mm_xor_si128(key_schedule[i - 2], _mm_slli_si128(key_schedule[i - 2], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], _mm_slli_si128(key_schedule[i], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], _mm_slli_si128(key_schedule[i], 4));
        key_schedule[i] = _mm_xor_si128(key_schedule[i], temp);
        
        // Store the round key
        _mm_storeu_si128((__m128i *) (aes_key->rk + 4 * i), key_schedule[i]);
    }

    return 1;
}

int aes_ni_256_set_decrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t keylen) {
    int ret = 0;
    AES_KEY enc_key;
    size_t i;

    // First generate encrypt key schedule using AES-NI
    if (!aes_ni_256_set_encrypt_key(&enc_key, key, keylen)) {
        goto end;
    }

    // Copy rounds
    aes_key->rounds = enc_key.rounds;

    // For AES-NI decryption, we need to:
    // 1. Reverse the key order
    // 2. Apply inverse mix columns to intermediate round keys using aesimc instruction
    for (i = 0; i <= enc_key.rounds; i++) {
        __m128i round_key;
        
        // Load the corresponding encryption round key in reverse order
        round_key = _mm_loadu_si128((const __m128i *) &enc_key.rk[4 * (enc_key.rounds - i)]);
        
        // Apply inverse mix columns to intermediate rounds (not first and last)
        if (i > 0 && i < enc_key.rounds) {
            round_key = _mm_aesimc_si128(round_key);
        }
        
        // Store the transformed round key
        _mm_storeu_si128((__m128i *) &aes_key->rk[4 * i], round_key);
    }

    ret = 1;

end:
    memset(&enc_key, 0, sizeof(AES_KEY));
    return ret;
}
