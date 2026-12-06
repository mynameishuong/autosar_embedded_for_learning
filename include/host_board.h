#ifndef HOST_BOARD_H
#define HOST_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#define HOST_BOARD_PINS 8u
#define HOST_ADC_MAX 4095u

typedef enum {
    HOST_PIN_UNUSED,
    HOST_PIN_INPUT,
    HOST_PIN_OUTPUT,
    HOST_PIN_ANALOG,
    HOST_PIN_PWM,
    HOST_PIN_CAPTURE
} HostPinMode;

typedef struct {
    HostPinMode mode;
    bool level;
    uint16_t analog;
    uint32_t period_us;
    uint8_t duty_percent;
} HostPin;

typedef struct {
    uint64_t now_us;
    uint32_t clock_hz;
    bool running;
    HostPin pins[HOST_BOARD_PINS];
    struct { uint64_t due; bool armed; bool elapsed; } timer;
    struct { uint64_t due; uint8_t pin; bool level; bool armed; } compare;
    struct { uint64_t due; uint32_t timeout; bool expired; } watchdog;
} HostBoard;

typedef struct {
    uint32_t previous_us;
    uint32_t latest_us;
    uint8_t samples;
} HostCapture;

typedef struct {
    uint32_t rpm;
    uint32_t age_us;
} HostTachSample;

bool HostMcu_Init(HostBoard *board, uint32_t clock_hz);
bool HostMcu_Advance(HostBoard *board, uint64_t time_us);
bool HostGpt_Start(HostBoard *board, uint32_t delay_us);
bool HostGpt_Elapsed(const HostBoard *board);
bool HostWdg_Start(HostBoard *board, uint32_t timeout_us);
bool HostWdg_Service(HostBoard *board);
bool HostWdg_Expired(const HostBoard *board);
bool HostPort_Configure(HostBoard *board, uint8_t pin, HostPinMode mode);
bool HostDio_Write(HostBoard *board, uint8_t pin, bool level);
bool HostDio_Read(const HostBoard *board, uint8_t pin, bool *level);
bool HostAdc_SetInput(HostBoard *board, uint8_t pin, uint16_t raw);
bool HostAdc_Read(const HostBoard *board, uint8_t pin, uint16_t *raw);
bool HostPwm_Configure(HostBoard *board, uint8_t pin, uint32_t period_us, uint8_t duty_percent);
bool HostPwm_Read(const HostBoard *board, uint8_t pin, bool *level);
bool HostOcu_Schedule(HostBoard *board, uint8_t pin, uint32_t delay_us, bool level);
bool HostIcu_Capture(const HostBoard *board, uint8_t pin, HostCapture *capture, uint32_t edge_us);
/* Single-task snapshot from capture data. Edges and current time use uint32_t wrap. */
bool HostCddTach_Read(const HostCapture *capture, uint32_t now_us, uint8_t pulses_per_revolution,
                     uint32_t max_age_us, HostTachSample *sample);

#endif
