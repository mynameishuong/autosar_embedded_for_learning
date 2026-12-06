#include "internal.h"

bool Com_RxIndication(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame)
{
    LAB_VALUE("com.validate", frame->dlc);
    if (frame->dlc != 2u || frame->data[0] > CABIN_FAN_MAX_ENCODED_TEMPERATURE ||
        (frame->data[1] & ~CABIN_FAN_ENABLE_MASK) != 0u) {
        LAB_TRACE("com.reject");
        return false;
    }

    LAB_VALUE("com.decode", frame->data[0]);
    ecu->com.temperature_c = (int16_t)((int)frame->data[0] - CABIN_FAN_TEMPERATURE_OFFSET);
    ecu->com.fan_enabled = (frame->data[1] & CABIN_FAN_ENABLE_MASK) != 0u;
    LAB_VALUE("com.refresh", now_ms);
    ecu->com.last_input_ms = now_ms;
    ecu->com.has_input = true;
    ecu->com.timed_out = false;
    return true;
}

void Com_MainFunction(AutosarEcu *ecu, uint32_t now_ms)
{
    const uint32_t elapsed_ms = now_ms - ecu->com.last_input_ms;

    LAB_VALUE("com.deadline", elapsed_ms);
    if (elapsed_ms >= AUTOSAR_INPUT_TIMEOUT_MS) {
        LAB_TRACE("com.expire");
        ecu->com.timed_out = true;
    }
}

void Com_SendFanStatus(AutosarEcu *ecu)
{
    LAB_VALUE("com.pack", ecu->rte.duty_percent);
    const uint8_t data[] = {ecu->rte.duty_percent, (uint8_t)ecu->rte.input_status};

    PduR_ComTransmit(ecu, data, sizeof(data));
}
