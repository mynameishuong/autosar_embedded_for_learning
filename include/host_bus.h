#ifndef HOST_BUS_H
#define HOST_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_BUS_MAX_PAYLOAD 2048u
#define HOST_BUS_QUEUE_DEPTH 2u
#define HOST_SPI_REGISTERS 32u

typedef enum {
    HOST_BUS_CAN,
    HOST_BUS_CAN_XL,
    HOST_BUS_LIN,
    HOST_BUS_FLEXRAY,
    HOST_BUS_TTCAN,
    HOST_BUS_ETH
} HostBusKind;

typedef struct {
    HostBusKind kind;
    uint16_t scheduled_id;
    uint32_t cycle_us;
    uint32_t first_us;
    uint32_t last_us;
} HostBusConfig;

typedef struct {
    uint16_t id;
    size_t length;
    uint8_t data[HOST_BUS_MAX_PAYLOAD];
    uint8_t lin_pid;
    uint8_t lin_checksum;
} HostBusFrame;

typedef struct {
    HostBusConfig config;
    bool online;
    HostBusFrame queue[HOST_BUS_QUEUE_DEPTH];
    size_t head;
    size_t count;
} HostBus;

typedef enum {
    HOST_BUS_OK,
    HOST_BUS_INVALID,
    HOST_BUS_OFFLINE,
    HOST_BUS_OUTSIDE_SLOT,
    HOST_BUS_FULL
} HostBusResult;

typedef struct {
    uint8_t data[HOST_SPI_REGISTERS];
} HostSpiRegisters;

bool HostBus_Init(HostBus *bus, const HostBusConfig *config);
void HostBus_SetOnline(HostBus *bus, bool online);
HostBusResult HostBus_Send(const HostBus *from, HostBus *to, uint64_t time_us, const HostBusFrame *frame);
bool HostBus_Read(HostBus *bus, HostBusFrame *frame);
/* Register device protocol: byte 0 has R/W in bit 7 (1 = read), address in bits 0..6.
 * Remaining bytes transfer through consecutive registers. */
bool HostSpi_Transfer(HostSpiRegisters *device, const uint8_t *tx, uint8_t *rx, size_t length);

#endif
