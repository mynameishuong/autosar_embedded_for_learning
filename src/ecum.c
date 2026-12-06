#include "internal.h"

static void EcuM_RunApplication(AutosarEcu *ecu, uint32_t now_ms)
{
    LAB_TRACE("ecum.update");
    Com_MainFunction(ecu, now_ms);
    Dem_SetInputTimeout(ecu, ecu->com.timed_out);
    Rte_RunCabinFan(ecu);
}

void Autosar_Init(AutosarEcu *ecu, uint32_t now_ms, AutosarTransmit transmit, void *user)
{
    LAB_VALUE("ecu.init", now_ms);
    *ecu = (AutosarEcu){0};
    ecu->transmit = transmit;
    ecu->transmit_user = user;
    ecu->com.last_input_ms = now_ms;
    ecu->status_cycle_ms = now_ms;
}

bool Autosar_Receive(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame)
{
    LAB_VALUE("ecu.receive", now_ms);
    EcuM_RunApplication(ecu, now_ms);
    if (!CanIf_Receive(ecu, now_ms, frame)) {
        return false;
    }
    EcuM_RunApplication(ecu, now_ms);
    return true;
}

void Autosar_Tick(AutosarEcu *ecu, uint32_t now_ms)
{
    LAB_VALUE("ecu.tick", now_ms);
    const uint32_t elapsed_ms = now_ms - ecu->status_cycle_ms;

    EcuM_RunApplication(ecu, now_ms);
    LAB_VALUE("ecu.period", elapsed_ms);
    if (ecu->status_sent && elapsed_ms < AUTOSAR_STATUS_PERIOD_MS) {
        return;
    }

    ecu->status_sent = true;
    ecu->status_cycle_ms = now_ms - (elapsed_ms % AUTOSAR_STATUS_PERIOD_MS);
    Com_SendFanStatus(ecu);
}
