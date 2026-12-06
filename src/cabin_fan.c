#include "internal.h"

uint8_t CabinFan_CalculateDuty(int16_t temperature_c, bool enabled, AutosarInputStatus status)
{
    LAB_VALUE("fan.input", temperature_c);
    if (status != AUTOSAR_INPUT_OK || !enabled || temperature_c <= CABIN_FAN_OFF_TEMPERATURE_C) {
        LAB_TRACE("fan.off");
        return 0u;
    }
    if (temperature_c >= CABIN_FAN_FULL_TEMPERATURE_C) {
        LAB_TRACE("fan.full");
        return 100u;
    }
    LAB_TRACE("fan.linear");
    return (uint8_t)((temperature_c - CABIN_FAN_OFF_TEMPERATURE_C) * CABIN_FAN_DUTY_PER_DEGREE);
}
