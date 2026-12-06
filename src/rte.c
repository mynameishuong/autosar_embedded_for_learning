#include "internal.h"

void Rte_RunCabinFan(AutosarEcu *ecu)
{
    LAB_TRACE("rte.select");
    AutosarInputStatus status = AUTOSAR_INPUT_WAITING;

    if (ecu->com.timed_out) {
        status = AUTOSAR_INPUT_TIMEOUT;
    } else if (ecu->com.has_input) {
        status = AUTOSAR_INPUT_OK;
    }

    ecu->rte.input_status = status;
    LAB_VALUE("rte.fan", status);
    ecu->rte.duty_percent = CabinFan_CalculateDuty(ecu->com.temperature_c, ecu->com.fan_enabled, status);
}
