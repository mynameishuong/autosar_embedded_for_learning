#include "host_secure.h"
#include "host_csm.h"
#include "lab_trace.h"

#include <string.h>

enum { VERSION = 1, SOURCE = 1, DESTINATION = 2, SEQUENCE = 3, LENGTH = 7 };

static void encode_sequence(uint8_t *bytes, uint32_t sequence)
{
    bytes[0] = (uint8_t)(sequence >> 24u);
    bytes[1] = (uint8_t)(sequence >> 16u);
    bytes[2] = (uint8_t)(sequence >> 8u);
    bytes[3] = (uint8_t)sequence;
}

static uint32_t decode_sequence(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24u) | ((uint32_t)bytes[1] << 16u) |
           ((uint32_t)bytes[2] << 8u) | (uint32_t)bytes[3];
}

static void make_nonce(const HostSecure *channel, const uint8_t *header, uint8_t *nonce)
{
    memcpy(nonce, channel->session, HOST_SECURE_SESSION_SIZE);
    memcpy(&nonce[HOST_SECURE_SESSION_SIZE], &header[SOURCE], 6u);
}

void HostSecure_Init(HostSecure *channel, uint8_t node, uint8_t peer,
                     const uint8_t key[HOST_CRYPTO_AES_KEY_SIZE],
                     const uint8_t session[HOST_SECURE_SESSION_SIZE])
{
    *channel = (HostSecure){.node = node, .peer = peer};
    memcpy(channel->key, key, sizeof(channel->key));
    memcpy(channel->session, session, sizeof(channel->session));
}

HostSecureResult HostSecure_Seal(HostSecure *channel, const uint8_t *input, size_t length,
                                uint8_t *packet, size_t capacity, size_t *written)
{
    if (channel->node == channel->peer || input == NULL || packet == NULL || written == NULL ||
        length == 0 || length > HOST_SECURE_MAX_PAYLOAD ||
        capacity < HOST_SECURE_HEADER_SIZE + length + HOST_CRYPTO_TAG_SIZE) {
        return HOST_SECURE_INVALID;
    }
    if (channel->tx_sequence == UINT32_MAX) {
        return HOST_SECURE_EXHAUSTED;
    }
    const uint32_t sequence = channel->tx_sequence + 1u;
    uint8_t header[HOST_SECURE_HEADER_SIZE] = {VERSION, channel->node, channel->peer};
    header[LENGTH] = (uint8_t)length;
    encode_sequence(&header[SEQUENCE], sequence);
    uint8_t nonce[HOST_CRYPTO_NONCE_SIZE];
    make_nonce(channel, header, nonce);

    const HostCryptoJob job = {
        .input = input, .input_length = length,
        .key = channel->key, .key_length = sizeof(channel->key), .nonce = nonce,
        .aad = header, .aad_length = sizeof(header),
        .output = &packet[sizeof(header)], .output_capacity = length,
        .generated_tag = &packet[sizeof(header) + length]
    };
    /* Consume the nonce even when the provider returns an error. */
    LAB_VALUE("secure.seal", sequence);
    channel->tx_sequence = sequence;
    if (HostCsm_ProcessJob(HOST_CSM_WIRELESS_SEAL, &job) != HOST_CRYPTO_OK) {
        return HOST_SECURE_BACKEND_ERROR;
    }
    memcpy(packet, header, sizeof(header));
    *written = sizeof(header) + length + HOST_CRYPTO_TAG_SIZE;
    return HOST_SECURE_OK;
}

HostSecureResult HostSecure_Open(HostSecure *channel, const HostRadioFrame *frame,
                                uint8_t *output, size_t capacity, size_t *written)
{
    LAB_TRACE("secure.check");
    if (frame == NULL || output == NULL || written == NULL ||
        frame->length <= HOST_SECURE_HEADER_SIZE + HOST_CRYPTO_TAG_SIZE ||
        frame->length > HOST_RADIO_MTU || frame->source != channel->peer ||
        frame->destination != channel->node || channel->node == channel->peer) {
        return HOST_SECURE_INVALID;
    }
    const uint8_t *header = frame->data;
    const size_t length = header[LENGTH];
    const uint32_t sequence = decode_sequence(&header[SEQUENCE]);
    if (header[0] != VERSION || header[SOURCE] != frame->source ||
        header[DESTINATION] != frame->destination || sequence == 0 || capacity < length ||
        frame->length != HOST_SECURE_HEADER_SIZE + length + HOST_CRYPTO_TAG_SIZE) {
        return HOST_SECURE_INVALID;
    }
    uint8_t nonce[HOST_CRYPTO_NONCE_SIZE];
    uint8_t plaintext[HOST_SECURE_MAX_PAYLOAD];
    make_nonce(channel, header, nonce);
    const HostCryptoJob job = {
        .input = &header[HOST_SECURE_HEADER_SIZE],
        .input_length = length, .key = channel->key, .key_length = sizeof(channel->key),
        .nonce = nonce, .aad = header, .aad_length = HOST_SECURE_HEADER_SIZE,
        .expected_tag = &header[HOST_SECURE_HEADER_SIZE + length],
        .output = plaintext, .output_capacity = sizeof(plaintext)
    };
    LAB_VALUE("secure.open", sequence);
    HostCryptoResult result = HostCsm_ProcessJob(HOST_CSM_WIRELESS_OPEN, &job);
    if (result != HOST_CRYPTO_OK) {
        LAB_TRACE("secure.reject");
        return result == HOST_CRYPTO_AUTH_FAILED ? HOST_SECURE_AUTH_FAILED : HOST_SECURE_BACKEND_ERROR;
    }
    if (sequence <= channel->rx_sequence) {
        HostCrypto_Clear(plaintext, sizeof(plaintext));
        return HOST_SECURE_REPLAY;
    }
    LAB_VALUE("secure.accept", length);
    memcpy(output, plaintext, length);
    HostCrypto_Clear(plaintext, sizeof(plaintext));
    channel->rx_sequence = sequence;
    *written = length;
    return HOST_SECURE_OK;
}

void HostSecure_Clear(HostSecure *channel)
{
    HostCrypto_Clear(channel, sizeof(*channel));
}
