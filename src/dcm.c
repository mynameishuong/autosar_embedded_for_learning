#include "internal.h"

#define UDS_READ_DATA_BY_IDENTIFIER 0x22u
#define UDS_POSITIVE_RESPONSE_OFFSET 0x40u
#define UDS_NEGATIVE_RESPONSE 0x7Fu
#define UDS_NRC_SERVICE_NOT_SUPPORTED 0x11u
#define UDS_NRC_INCORRECT_LENGTH 0x13u
#define UDS_NRC_REQUEST_OUT_OF_RANGE 0x31u
#define ISO_TP_MAX_SINGLE_FRAME_PAYLOAD 7u

static void Dcm_SendNegativeResponse(AutosarEcu *ecu, uint8_t service, uint8_t code)
{
    LAB_VALUE("dcm.nrc", code);
    const uint8_t response[AUTOSAR_CAN_MAX_DATA_SIZE] = {3u, UDS_NEGATIVE_RESPONSE, service, code};

    PduR_DcmTransmit(ecu, response, sizeof(response));
}

static void Dcm_ReadDataByIdentifier(AutosarEcu *ecu, const uint8_t *payload, uint8_t length)
{
    LAB_VALUE("dcm.length", length);
    if (length != 3u) {
        Dcm_SendNegativeResponse(ecu, UDS_READ_DATA_BY_IDENTIFIER, UDS_NRC_INCORRECT_LENGTH);
        return;
    }

    const uint16_t did = (uint16_t)(((uint16_t)payload[1] << 8u) | payload[2]);
    uint8_t response[AUTOSAR_CAN_MAX_DATA_SIZE] = {
        5u, UDS_READ_DATA_BY_IDENTIFIER + UDS_POSITIVE_RESPONSE_OFFSET, payload[1], payload[2]
    };

    LAB_VALUE("dcm.did", did);
    switch (did) {
    case AUTOSAR_DID_FAN_STATUS:
        LAB_VALUE("dcm.fan", ecu->rte.duty_percent);
        response[4] = ecu->rte.duty_percent;
        response[5] = (uint8_t)ecu->rte.input_status;
        break;
    case AUTOSAR_DID_TIMEOUT_STATUS:
        LAB_VALUE("dcm.dem", ecu->dem.timeout_occurrences);
        response[4] = (uint8_t)ecu->dem.timeout_active;
        response[5] = ecu->dem.timeout_occurrences;
        break;
    default:
        Dcm_SendNegativeResponse(ecu, UDS_READ_DATA_BY_IDENTIFIER, UDS_NRC_REQUEST_OUT_OF_RANGE);
        return;
    }

    PduR_DcmTransmit(ecu, response, sizeof(response));
}

bool Dcm_RxIndication(AutosarEcu *ecu, const AutosarFrame *frame)
{
    LAB_VALUE("dcm.single_frame", frame->dlc);
    if (frame->dlc < 2u) {
        return false;
    }

    const uint8_t length = frame->data[0];
    if (length == 0u || length > ISO_TP_MAX_SINGLE_FRAME_PAYLOAD || length >= frame->dlc) {
        return false;
    }

    const uint8_t service = frame->data[1];
    LAB_VALUE("dcm.sid", service);
    if (service == UDS_READ_DATA_BY_IDENTIFIER) {
        Dcm_ReadDataByIdentifier(ecu, &frame->data[1], length);
    } else {
        Dcm_SendNegativeResponse(ecu, service, UDS_NRC_SERVICE_NOT_SUPPORTED);
    }
    return true;
}
