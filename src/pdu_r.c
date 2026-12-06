#include "internal.h"

bool PduR_CanIfRxIndication(AutosarEcu *ecu, uint32_t now_ms, AutosarRxPdu pdu,
                          const AutosarFrame *frame)
{
    switch (pdu) {
    case RX_PDU_CABIN_FAN_REQUEST:
        LAB_TRACE("pdur.com");
        return Com_RxIndication(ecu, now_ms, frame);
    case RX_PDU_DIAGNOSTIC_REQUEST:
        LAB_TRACE("pdur.dcm");
        return Dcm_RxIndication(ecu, frame);
    }
    return false;
}

void PduR_ComTransmit(AutosarEcu *ecu, const uint8_t *data, uint8_t length)
{
    LAB_TRACE("pdur.status");
    CanIf_Transmit(ecu, TX_PDU_CABIN_FAN_STATUS, data, length);
}

void PduR_DcmTransmit(AutosarEcu *ecu, const uint8_t *data, uint8_t length)
{
    LAB_TRACE("pdur.diagnostic");
    CanIf_Transmit(ecu, TX_PDU_DIAGNOSTIC_RESPONSE, data, length);
}
