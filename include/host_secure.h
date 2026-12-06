#ifndef HOST_SECURE_H
#define HOST_SECURE_H

#include "host_crypto.h"
#include "host_radio.h"

#define HOST_SECURE_SESSION_SIZE 6u
#define HOST_SECURE_HEADER_SIZE 8u
#define HOST_SECURE_MAX_PAYLOAD (HOST_RADIO_MTU - HOST_SECURE_HEADER_SIZE - HOST_CRYPTO_TAG_SIZE)

typedef enum {
    HOST_SECURE_OK,
    HOST_SECURE_INVALID,
    HOST_SECURE_AUTH_FAILED,
    HOST_SECURE_REPLAY,
    HOST_SECURE_EXHAUSTED,
    HOST_SECURE_BACKEND_ERROR
} HostSecureResult;

typedef struct {
    uint8_t key[HOST_CRYPTO_AES_KEY_SIZE];
    uint8_t session[HOST_SECURE_SESSION_SIZE];
    uint8_t node;
    uint8_t peer;
    uint32_t tx_sequence;
    uint32_t rx_sequence;
} HostSecure;

/* Start only with a new key/session combination. The two peers share both. */
void HostSecure_Init(HostSecure *channel, uint8_t node, uint8_t peer,
                     const uint8_t key[HOST_CRYPTO_AES_KEY_SIZE],
                     const uint8_t session[HOST_SECURE_SESSION_SIZE]);
HostSecureResult HostSecure_Seal(HostSecure *channel, const uint8_t *input, size_t length,
                                uint8_t *packet, size_t capacity, size_t *written);
HostSecureResult HostSecure_Open(HostSecure *channel, const HostRadioFrame *frame,
                                uint8_t *output, size_t capacity, size_t *written);
void HostSecure_Clear(HostSecure *channel);

#endif
