#include "host_crypto.h"
#include "lab_trace.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

#include <stdbool.h>
#include <string.h>

/* NTSTATUS for an authenticated-decryption tag mismatch. */
#define CNG_AUTH_TAG_MISMATCH ((NTSTATUS)0xC000A002L)

void HostCrypto_Clear(void *buffer, size_t length)
{
    SecureZeroMemory(buffer, length);
}

static HostCryptoResult hash_job(const HostCryptoJob *job, bool hmac)
{
    BCRYPT_ALG_HANDLE algorithm = NULL;
    uint8_t digest[HOST_CRYPTO_DIGEST_SIZE];
    if (job->output_capacity < sizeof(digest) ||
        (hmac && (job->key == NULL || job->key_length == 0 ||
                  job->key_length > HOST_CRYPTO_MAX_DATA))) {
        return HOST_CRYPTO_INVALID;
    }
    const ULONG flags = hmac ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM,
                                                 NULL, flags);
    if (!BCRYPT_SUCCESS(status)) {
        return HOST_CRYPTO_BACKEND_ERROR;
    }
    LAB_VALUE("crypto.hash", job->input_length);
    status = BCryptHash(algorithm, hmac ? (PUCHAR)job->key : NULL,
                        hmac ? (ULONG)job->key_length : 0,
                        (PUCHAR)job->input, (ULONG)job->input_length, digest, sizeof(digest));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (BCRYPT_SUCCESS(status)) {
        memcpy(job->output, digest, sizeof(digest));
    }
    HostCrypto_Clear(digest, sizeof(digest));
    return BCRYPT_SUCCESS(status) ? HOST_CRYPTO_OK : HOST_CRYPTO_BACKEND_ERROR;
}

static HostCryptoResult gcm_job(const HostCryptoJob *job, bool open)
{
    if (job->key == NULL || job->key_length != HOST_CRYPTO_AES_KEY_SIZE ||
        job->nonce == NULL || job->output_capacity < job->input_length ||
        job->aad_length > HOST_CRYPTO_MAX_DATA || (job->aad_length != 0 && job->aad == NULL) ||
        (open ? job->expected_tag == NULL : job->generated_tag == NULL)) {
        return HOST_CRYPTO_INVALID;
    }

    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_KEY_HANDLE key = NULL;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_AES_ALGORITHM, NULL, 0);
    if (!BCRYPT_SUCCESS(status)) {
        return HOST_CRYPTO_BACKEND_ERROR;
    }
    status = BCryptSetProperty(algorithm, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                               sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
    if (BCRYPT_SUCCESS(status)) {
        status = BCryptGenerateSymmetricKey(algorithm, &key, NULL, 0, (PUCHAR)job->key,
                                            (ULONG)job->key_length, 0);
    }
    if (!BCRYPT_SUCCESS(status)) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
        return HOST_CRYPTO_BACKEND_ERROR;
    }

    uint8_t tag[HOST_CRYPTO_TAG_SIZE];
    uint8_t output[HOST_CRYPTO_MAX_DATA];
    ULONG written = 0;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = (PUCHAR)job->nonce;
    auth.cbNonce = HOST_CRYPTO_NONCE_SIZE;
    auth.pbAuthData = (PUCHAR)job->aad;
    auth.cbAuthData = (ULONG)job->aad_length;
    auth.pbTag = tag;
    auth.cbTag = sizeof(tag);
    if (open) {
        memcpy(tag, job->expected_tag, sizeof(tag));
        LAB_VALUE("crypto.decrypt", job->input_length);
        status = BCryptDecrypt(key, (PUCHAR)job->input, (ULONG)job->input_length,
                               &auth, NULL, 0, output, sizeof(output), &written, 0);
    } else {
        LAB_VALUE("crypto.encrypt", job->input_length);
        status = BCryptEncrypt(key, (PUCHAR)job->input, (ULONG)job->input_length,
                               &auth, NULL, 0, output, sizeof(output), &written, 0);
    }
    BCryptDestroyKey(key);
    BCryptCloseAlgorithmProvider(algorithm, 0);

    HostCryptoResult result = HOST_CRYPTO_BACKEND_ERROR;
    if (BCRYPT_SUCCESS(status) && written == job->input_length) {
        memcpy(job->output, output, written);
        if (!open) {
            memcpy(job->generated_tag, tag, sizeof(tag));
        }
        result = HOST_CRYPTO_OK;
    } else if (open && status == CNG_AUTH_TAG_MISMATCH) {
        LAB_TRACE("crypto.bad_tag");
        result = HOST_CRYPTO_AUTH_FAILED;
    }
    HostCrypto_Clear(output, sizeof(output));
    HostCrypto_Clear(tag, sizeof(tag));
    return result;
}

HostCryptoResult HostCrypto_ProcessJob(const HostCryptoJob *job)
{
    if (job == NULL || job->output == NULL || job->input_length > HOST_CRYPTO_MAX_DATA ||
        (job->input_length != 0 && job->input == NULL)) {
        return HOST_CRYPTO_INVALID;
    }
    switch (job->primitive) {
    case HOST_CRYPTO_SHA256:
        return hash_job(job, false);
    case HOST_CRYPTO_HMAC_SHA256:
        return hash_job(job, true);
    case HOST_CRYPTO_AES_GCM_SEAL:
        return gcm_job(job, false);
    case HOST_CRYPTO_AES_GCM_OPEN:
        return gcm_job(job, true);
    case HOST_CRYPTO_RANDOM:
        if (job->output_capacity == 0 || job->output_capacity > HOST_CRYPTO_MAX_DATA) {
            return HOST_CRYPTO_INVALID;
        }
        LAB_VALUE("crypto.rng", job->output_capacity);
        return BCRYPT_SUCCESS(BCryptGenRandom(NULL, job->output, (ULONG)job->output_capacity,
                                              BCRYPT_USE_SYSTEM_PREFERRED_RNG))
                   ? HOST_CRYPTO_OK : HOST_CRYPTO_BACKEND_ERROR;
    }
    return HOST_CRYPTO_INVALID;
}
