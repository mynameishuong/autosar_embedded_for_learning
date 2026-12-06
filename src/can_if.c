#include "internal.h"

#include <stddef.h>
#include <string.h>

bool CanIf_Receive(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame)
{
    LAB_TRACE("can.validate");
    if (frame == NULL || frame->dlc > AUTOSAR_CAN_MAX_DATA_SIZE) {
        return false;
    }

    LAB_VALUE("can.route", frame->id);
    switch (frame->id) {
    case AUTOSAR_CAN_INPUT_ID:
        return PduR_CanIfRxIndication(ecu, now_ms, RX_PDU_CABIN_FAN_REQUEST, frame);
    case AUTOSAR_CAN_DIAG_REQUEST_ID:
        return PduR_CanIfRxIndication(ecu, now_ms, RX_PDU_DIAGNOSTIC_REQUEST, frame);
    default:
        return false;
    }
}

void CanIf_Transmit(AutosarEcu *ecu, AutosarTxPdu pdu, const uint8_t *data, uint8_t length)
{
    if (ecu->transmit == NULL) {
        return;
    }

    AutosarFrame frame = {0};
    frame.id = pdu == TX_PDU_CABIN_FAN_STATUS ? AUTOSAR_CAN_STATUS_ID : AUTOSAR_CAN_DIAG_RESPONSE_ID;
    frame.dlc = length;
    memcpy(frame.data, data, length);
    LAB_VALUE("can.transmit", frame.id);
    ecu->transmit(ecu->transmit_user, &frame);
}
