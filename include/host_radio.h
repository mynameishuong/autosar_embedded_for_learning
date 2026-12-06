#ifndef HOST_RADIO_H
#define HOST_RADIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_RADIO_MTU 64u
#define HOST_RADIO_RX_SLOTS 4u

typedef enum {
    HOST_RADIO_WETH,
    HOST_RADIO_CV2X
} HostRadioProfile;

typedef enum {
    HOST_RADIO_IDLE,
    HOST_RADIO_PENDING,
    HOST_RADIO_DELIVERED,
    HOST_RADIO_LINK_DOWN,
    HOST_RADIO_RX_FULL
} HostRadioResult;

typedef struct {
    uint8_t source;
    uint8_t destination;
    size_t length;
    uint8_t data[HOST_RADIO_MTU];
} HostRadioFrame;

typedef struct {
    uint8_t address;
    HostRadioProfile profile;
    bool online;
    HostRadioResult result;
    HostRadioFrame tx;
    HostRadioFrame rx[HOST_RADIO_RX_SLOTS];
    size_t rx_head;
    size_t rx_count;
} HostRadio;

void HostRadio_Init(HostRadio *radio, HostRadioProfile profile, uint8_t address);
void HostRadio_SetOnline(HostRadio *radio, bool online);
/* The driver copies payload before returning. Delivery is checked separately. */
bool HostRadio_Transmit(HostRadio *radio, uint8_t destination, const uint8_t *data, size_t length);
void HostRadio_MainFunction(HostRadio *radio, HostRadio *peer);
HostRadioResult HostRadio_GetTxResult(const HostRadio *radio);
bool HostRadio_Receive(HostRadio *radio, HostRadioFrame *frame);

#endif
