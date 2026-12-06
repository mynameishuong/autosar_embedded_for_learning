#ifndef AUTOSAR_H
#define AUTOSAR_H

#include <stdbool.h>
#include <stdint.h>

#define AUTOSAR_CAN_MAX_DATA_SIZE 8u
#define AUTOSAR_CAN_INPUT_ID 0x321u
#define AUTOSAR_CAN_STATUS_ID 0x322u
#define AUTOSAR_CAN_DIAG_REQUEST_ID 0x7E0u
#define AUTOSAR_CAN_DIAG_RESPONSE_ID 0x7E8u
#define AUTOSAR_STATUS_PERIOD_MS 100u
#define AUTOSAR_INPUT_TIMEOUT_MS 300u
#define AUTOSAR_DID_FAN_STATUS 0xF200u
#define AUTOSAR_DID_TIMEOUT_STATUS 0xF201u

typedef enum {
    AUTOSAR_INPUT_WAITING = 0,
    AUTOSAR_INPUT_OK = 1,
    AUTOSAR_INPUT_TIMEOUT = 2
} AutosarInputStatus;

typedef struct AutosarFrame {
    uint16_t id;
    uint8_t dlc;
    uint8_t data[AUTOSAR_CAN_MAX_DATA_SIZE];
} AutosarFrame;

/* The frame is valid for the duration of the callback. */
typedef void (*AutosarTransmit)(void *user, const AutosarFrame *frame);

/* Runtime storage owned by the caller. Use only the public functions below
 * to operate on the ECU. */
typedef struct AutosarEcu {
    AutosarTransmit transmit;
    void *transmit_user;
    struct {
        uint32_t last_input_ms;
        int16_t temperature_c;
        bool fan_enabled;
        bool has_input;
        bool timed_out;
    } com;
    struct {
        bool timeout_active;
        uint8_t timeout_occurrences;
    } dem;
    struct {
        uint8_t duty_percent;
        AutosarInputStatus input_status;
    } rte;
    uint32_t status_cycle_ms;
    bool status_sent;
} AutosarEcu;

/* Use a single caller and a monotonically advancing millisecond timebase
 * with uint32_t wrap. Timestamps may repeat. Tick at least once per half of
 * the timestamp range. Callbacks must not re-enter the ECU. A NULL transmit
 * callback disables output delivery. */
void Autosar_Init(AutosarEcu *ecu, uint32_t now_ms, AutosarTransmit transmit, void *user);

/* Apply any elapsed deadline before dispatch. Return true for an accepted
 * signal frame or a complete diagnostic request, including an NRC reply. */
bool Autosar_Receive(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame);

/* Publish status on the first tick and each elapsed 100 ms interval from
 * init. If multiple intervals elapsed, publish one current status. */
void Autosar_Tick(AutosarEcu *ecu, uint32_t now_ms);

#endif
