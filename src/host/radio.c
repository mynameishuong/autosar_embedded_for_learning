#include "host_radio.h"
#include "lab_trace.h"

#include <string.h>

void HostRadio_Init(HostRadio *radio, HostRadioProfile profile, uint8_t address)
{
    LAB_VALUE("radio.node", address);
    *radio = (HostRadio){.address = address, .profile = profile};
}

void HostRadio_SetOnline(HostRadio *radio, bool online)
{
    radio->online = online;
    if (!online) {
        radio->rx_head = 0;
        radio->rx_count = 0;
        if (radio->result == HOST_RADIO_PENDING) {
            radio->result = HOST_RADIO_LINK_DOWN;
        }
    }
}

bool HostRadio_Transmit(HostRadio *radio, uint8_t destination, const uint8_t *data, size_t length)
{
    if (!radio->online || radio->result == HOST_RADIO_PENDING ||
        destination == radio->address || data == NULL || length == 0 || length > HOST_RADIO_MTU) {
        return false;
    }
    LAB_VALUE("radio.queue", destination);
    radio->tx = (HostRadioFrame){.source = radio->address, .destination = destination,
                                 .length = length};
    memcpy(radio->tx.data, data, length);
    radio->result = HOST_RADIO_PENDING;
    return true;
}

void HostRadio_MainFunction(HostRadio *radio, HostRadio *peer)
{
    if (radio->result != HOST_RADIO_PENDING) {
        return;
    }
    if (!peer->online || radio->profile != peer->profile || radio->tx.destination != peer->address) {
        radio->result = HOST_RADIO_LINK_DOWN;
        return;
    }
    if (peer->rx_count == HOST_RADIO_RX_SLOTS) {
        radio->result = HOST_RADIO_RX_FULL;
        return;
    }
    size_t tail = (peer->rx_head + peer->rx_count) % HOST_RADIO_RX_SLOTS;
    LAB_VALUE("radio.deliver", tail);
    peer->rx[tail] = radio->tx;
    ++peer->rx_count;
    radio->result = HOST_RADIO_DELIVERED;
}

HostRadioResult HostRadio_GetTxResult(const HostRadio *radio)
{
    return radio->result;
}

bool HostRadio_Receive(HostRadio *radio, HostRadioFrame *frame)
{
    if (frame == NULL || radio->rx_count == 0) {
        return false;
    }
    LAB_VALUE("radio.receive", radio->rx_head);
    *frame = radio->rx[radio->rx_head];
    radio->rx_head = (radio->rx_head + 1) % HOST_RADIO_RX_SLOTS;
    --radio->rx_count;
    return true;
}
