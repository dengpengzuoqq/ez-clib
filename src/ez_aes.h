#pragma once

#include <stdint.h>
#include <stddef.h>

#define AES128_KEY_BITS		128
#define AES192_KEY_BITS		192
#define AES256_KEY_BITS		256

#define AES128_KEY_SIZE		(AES128_KEY_BITS/8)
#define AES192_KEY_SIZE		(AES192_KEY_BITS/8)
#define AES256_KEY_SIZE		(AES256_KEY_BITS/8)

#define AES_BLOCK_SIZE		16

#define AES128_ROUNDS		10
#define AES192_ROUNDS		12
#define AES256_ROUNDS		14
#define AES_MAX_ROUNDS		AES256_ROUNDS

typedef struct {
    uint32_t rk[4 * (AES_MAX_ROUNDS + 1)];
    size_t rounds;
} AES_KEY;

int aes_set_encrypt_key(AES_KEY *key, const uint8_t *raw_key, size_t raw_key_len);
int aes_ni_128_set_encrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t raw_key_len);

int aes_set_decrypt_key(AES_KEY *key, const uint8_t *raw_key, size_t raw_key_len);
int aes_ni_128_set_decrypt_key(AES_KEY *aes_key, const uint8_t *key, size_t raw_key_len);

// aes/ecb encrypt
void aes_encrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]);
void aes_ni_128_encrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]) ;

// aes/ecb decrypt
void aes_decrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]);
void aes_ni_128_decrypt(const AES_KEY *key, const uint8_t in[AES_BLOCK_SIZE], uint8_t out[AES_BLOCK_SIZE]);

// Check if AES-NI instructions are available (returns 1 if supported, 0 otherwise)
int aes_ni_is_supported(void);
