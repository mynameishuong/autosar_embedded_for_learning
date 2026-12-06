#include "host_bus.h"
#include "lab_trace.h"

#include <string.h>

static bool scheduled(HostBusKind kind)
{
    return kind == HOST_BUS_TTCAN || kind == HOST_BUS_FLEXRAY;
}

bool HostBus_Init(HostBus *bus, const HostBusConfig *config)
{
    if (config == NULL || (unsigned)config->kind > HOST_BUS_ETH ||
        (scheduled(config->kind) && (config->first_us >= config->last_us ||
                                    config->last_us > config->cycle_us))) {
        return false;
    }
    *bus = (HostBus){.config = *config};
    return true;
}

void HostBus_SetOnline(HostBus *bus, bool online)
{
    bus->online = online;
    if (!online) {
        bus->head = 0;
        bus->count = 0;
    }
}

static bool frame_valid(HostBusKind kind, const HostBusFrame *frame)
{
    switch (kind) {
    case HOST_BUS_CAN:
    case HOST_BUS_TTCAN:
        return frame->id <= 0x7ffu && frame->length <= 8u;
    case HOST_BUS_CAN_XL:
        return frame->id <= 0x7ffu && frame->length >= 1u && frame->length <= HOST_BUS_MAX_PAYLOAD;
    case HOST_BUS_LIN:
        return frame->id <= 0x3du && frame->length >= 1u && frame->length <= 8u;
    case HOST_BUS_FLEXRAY:
        return frame->id != 0 && frame->id <= 0x7ffu && frame->length <= 254u &&
               frame->length % 2u == 0;
    case HOST_BUS_ETH:
        return frame->length >= 14u && frame->length <= 1514u;
    }
    return false;
}

static void lin_protect(HostBusFrame *frame)
{
    unsigned id = frame->id;
    unsigned p0 = (id ^ (id >> 1u) ^ (id >> 2u) ^ (id >> 4u)) & 1u;
    unsigned p1 = (~((id >> 1u) ^ (id >> 3u) ^ (id >> 4u) ^ (id >> 5u))) & 1u;
    frame->lin_pid = (uint8_t)(id | (p0 << 6u) | (p1 << 7u));
    unsigned sum = id < 0x3cu ? frame->lin_pid : 0;
    for (size_t i = 0; i < frame->length; ++i) {
        sum += frame->data[i];
        if (sum > 255u) {
            sum -= 255u;
        }
    }
    frame->lin_checksum = (uint8_t)(~sum);
}

HostBusResult HostBus_Send(const HostBus *from, HostBus *to, uint64_t time_us, const HostBusFrame *frame)
{
    const HostBusConfig *config = &from->config;
    if (frame == NULL || from == to || config->kind != to->config.kind ||
        !frame_valid(config->kind, frame)) {
        return HOST_BUS_INVALID;
    }
    if (!from->online || !to->online) {
        return HOST_BUS_OFFLINE;
    }
    if (scheduled(config->kind)) {
        uint64_t phase = time_us % config->cycle_us;
        if (frame->id != config->scheduled_id || phase < config->first_us || phase >= config->last_us) {
            return HOST_BUS_OUTSIDE_SLOT;
        }
    }
    if (to->count == HOST_BUS_QUEUE_DEPTH) {
        return HOST_BUS_FULL;
    }
    size_t tail = (to->head + to->count) % HOST_BUS_QUEUE_DEPTH;
    LAB_VALUE("bus.send", frame->id);
    to->queue[tail] = (HostBusFrame){.id = frame->id, .length = frame->length};
    memcpy(to->queue[tail].data, frame->data, frame->length);
    if (config->kind == HOST_BUS_LIN) {
        lin_protect(&to->queue[tail]);
    }
    ++to->count;
    return HOST_BUS_OK;
}

bool HostBus_Read(HostBus *bus, HostBusFrame *frame)
{
    if (frame == NULL || bus->count == 0) {
        return false;
    }
    LAB_VALUE("bus.read", bus->head);
    *frame = bus->queue[bus->head];
    bus->head = (bus->head + 1) % HOST_BUS_QUEUE_DEPTH;
    --bus->count;
    return true;
}

bool HostSpi_Transfer(HostSpiRegisters *device, const uint8_t *tx, uint8_t *rx, size_t length)
{
    if (tx == NULL || rx == NULL || length < 2) {
        return false;
    }
    unsigned address = tx[0] & 0x7fu;
    bool reading = (tx[0] & 0x80u) != 0;
    if (address >= HOST_SPI_REGISTERS || length - 1 > HOST_SPI_REGISTERS - address) {
        return false;
    }
    rx[0] = 0;
    for (size_t index = 1; index < length; ++index) {
        uint8_t sent = tx[index];
        rx[index] = device->data[address];
        if (!reading) {
            device->data[address] = sent;
        }
        ++address;
    }
    return true;
}
