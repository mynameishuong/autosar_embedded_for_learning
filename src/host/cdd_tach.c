#include "host_board.h"

#include <stddef.h>

bool HostCddTach_Read(const HostCapture *capture, uint32_t now_us, uint8_t pulses_per_revolution,
                     uint32_t max_age_us, HostTachSample *sample)
{
    if (sample == NULL || capture->samples < 2u || pulses_per_revolution == 0 ||
        max_age_us > UINT32_MAX / 2u) {
        return false;
    }
    uint32_t age = now_us - capture->latest_us;
    uint32_t period = capture->latest_us - capture->previous_us;
    if (age > max_age_us || period == 0) {
        return false;
    }
    sample->rpm = (uint32_t)(60000000u / ((uint64_t)pulses_per_revolution * period));
    sample->age_us = age;
    return true;
}
