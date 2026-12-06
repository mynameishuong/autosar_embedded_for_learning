#include "host_board.h"
#include "lab_trace.h"

#include <stddef.h>

bool HostMcu_Init(HostBoard *board, uint32_t clock_hz)
{
    if (clock_hz == 0) {
        return false;
    }
    LAB_VALUE("board.clock", clock_hz);
    *board = (HostBoard){.clock_hz = clock_hz, .running = true};
    return true;
}

bool HostMcu_Advance(HostBoard *board, uint64_t time_us)
{
    if (!board->running || time_us < board->now_us) {
        return false;
    }
    board->now_us = time_us;
    if (board->watchdog.timeout != 0 && time_us >= board->watchdog.due) {
        board->watchdog.expired = true;
        board->running = false;
        return true;
    }
    if (board->timer.armed && time_us >= board->timer.due) {
        board->timer.armed = false;
        board->timer.elapsed = true;
    }
    if (board->compare.armed && time_us >= board->compare.due) {
        board->pins[board->compare.pin].level = board->compare.level;
        board->compare.armed = false;
    }
    return true;
}

static bool valid_delay(const HostBoard *board, uint32_t delay_us)
{
    return board->running && delay_us != 0 && delay_us <= UINT64_MAX - board->now_us;
}

bool HostGpt_Start(HostBoard *board, uint32_t delay_us)
{
    if (!valid_delay(board, delay_us)) {
        return false;
    }
    board->timer.due = board->now_us + delay_us;
    board->timer.armed = true;
    board->timer.elapsed = false;
    return true;
}

bool HostGpt_Elapsed(const HostBoard *board)
{
    return board->timer.elapsed;
}

bool HostWdg_Start(HostBoard *board, uint32_t timeout_us)
{
    if (!valid_delay(board, timeout_us)) {
        return false;
    }
    board->watchdog.timeout = timeout_us;
    board->watchdog.due = board->now_us + timeout_us;
    return true;
}

bool HostWdg_Service(HostBoard *board)
{
    return HostWdg_Start(board, board->watchdog.timeout);
}

bool HostWdg_Expired(const HostBoard *board)
{
    return board->watchdog.expired;
}

static bool pin_mode(const HostBoard *board, uint8_t pin, HostPinMode expected)
{
    return board->running && pin < HOST_BOARD_PINS && board->pins[pin].mode == expected;
}

bool HostPort_Configure(HostBoard *board, uint8_t pin, HostPinMode mode)
{
    if (!board->running || pin >= HOST_BOARD_PINS || (unsigned)mode > HOST_PIN_CAPTURE ||
        (board->compare.armed && board->compare.pin == pin)) {
        return false;
    }
    LAB_VALUE("board.pin", pin);
    board->pins[pin] = (HostPin){.mode = mode};
    return true;
}

bool HostDio_Write(HostBoard *board, uint8_t pin, bool level)
{
    if (!pin_mode(board, pin, HOST_PIN_OUTPUT)) {
        return false;
    }
    board->pins[pin].level = level;
    return true;
}

bool HostDio_Read(const HostBoard *board, uint8_t pin, bool *level)
{
    if (level == NULL || (!pin_mode(board, pin, HOST_PIN_INPUT) &&
                          !pin_mode(board, pin, HOST_PIN_OUTPUT))) {
        return false;
    }
    *level = board->pins[pin].level;
    return true;
}

bool HostAdc_SetInput(HostBoard *board, uint8_t pin, uint16_t raw)
{
    if (!pin_mode(board, pin, HOST_PIN_ANALOG) || raw > HOST_ADC_MAX) {
        return false;
    }
    board->pins[pin].analog = raw;
    return true;
}

bool HostAdc_Read(const HostBoard *board, uint8_t pin, uint16_t *raw)
{
    if (raw == NULL || !pin_mode(board, pin, HOST_PIN_ANALOG)) {
        return false;
    }
    *raw = board->pins[pin].analog;
    return true;
}

bool HostPwm_Configure(HostBoard *board, uint8_t pin, uint32_t period_us, uint8_t duty_percent)
{
    if (!pin_mode(board, pin, HOST_PIN_PWM) || period_us == 0 || duty_percent > 100u) {
        return false;
    }
    board->pins[pin].period_us = period_us;
    LAB_VALUE("board.pwm", duty_percent);
    board->pins[pin].duty_percent = duty_percent;
    return true;
}

bool HostPwm_Read(const HostBoard *board, uint8_t pin, bool *level)
{
    if (level == NULL || !pin_mode(board, pin, HOST_PIN_PWM) || board->pins[pin].period_us == 0) {
        return false;
    }
    const HostPin *configured = &board->pins[pin];
    *level = (board->now_us % configured->period_us) * 100u <
             (uint64_t)configured->period_us * configured->duty_percent;
    return true;
}

bool HostOcu_Schedule(HostBoard *board, uint8_t pin, uint32_t delay_us, bool level)
{
    if (board->compare.armed || !pin_mode(board, pin, HOST_PIN_OUTPUT) || !valid_delay(board, delay_us)) {
        return false;
    }
    board->compare.due = board->now_us + delay_us;
    board->compare.pin = pin;
    board->compare.level = level;
    board->compare.armed = true;
    return true;
}

bool HostIcu_Capture(const HostBoard *board, uint8_t pin, HostCapture *capture, uint32_t edge_us)
{
    if (capture == NULL || !pin_mode(board, pin, HOST_PIN_CAPTURE)) {
        return false;
    }
    if (capture->samples != 0) {
        uint32_t delta = edge_us - capture->latest_us;
        if (delta == 0 || delta > UINT32_MAX / 2u) {
            return false;
        }
        capture->previous_us = capture->latest_us;
    }
    capture->latest_us = edge_us;
    if (capture->samples < 2u) {
        ++capture->samples;
    }
    return true;
}
