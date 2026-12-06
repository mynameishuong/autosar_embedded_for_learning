#ifndef HOST_CRYPTO_H
#define HOST_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#define HOST_CRYPTO_DIGEST_SIZE 32u
#define HOST_CRYPTO_AES_KEY_SIZE 16u
#define HOST_CRYPTO_NONCE_SIZE 12u
#define HOST_CRYPTO_TAG_SIZE 16u
#define HOST_CRYPTO_MAX_DATA 256u

typedef enum {
    HOST_CRYPTO_SHA256,
    HOST_CRYPTO_HMAC_SHA256,
    HOST_CRYPTO_AES_GCM_SEAL,
    HOST_CRYPTO_AES_GCM_OPEN,
    HOST_CRYPTO_RANDOM
} HostCryptoPrimitive;

typedef enum {
    HOST_CRYPTO_OK,
    HOST_CRYPTO_INVALID,
    HOST_CRYPTO_AUTH_FAILED,
    HOST_CRYPTO_BACKEND_ERROR
} HostCryptoResult;

typedef struct {
    HostCryptoPrimitive primitive;
    const uint8_t *input;
    size_t input_length;
    const uint8_t *key;
    size_t key_length;
    const uint8_t *nonce;        /* GCM only, exactly HOST_CRYPTO_NONCE_SIZE bytes. */
    const uint8_t *aad;
    size_t aad_length;
    const uint8_t *expected_tag; /* GCM open only. */
    uint8_t *generated_tag;      /* GCM seal only. */
    uint8_t *output;
    size_t output_capacity;
} HostCryptoJob;

/* Synchronous. Hash/MAC write 32 bytes, GCM writes input_length bytes,
 * RANDOM writes output_capacity bytes. Outputs are valid only on OK. */
HostCryptoResult HostCrypto_ProcessJob(const HostCryptoJob *job);
void HostCrypto_Clear(void *buffer, size_t length);

#endif
