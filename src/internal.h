#ifndef AUTOSAR_INTERNAL_H
#define AUTOSAR_INTERNAL_H

#include "autosar.h"
#include "lab_trace.h"

#define CABIN_FAN_TEMPERATURE_OFFSET 40
#define CABIN_FAN_MAX_ENCODED_TEMPERATURE 165u
#define CABIN_FAN_ENABLE_MASK 0x01u
#define CABIN_FAN_OFF_TEMPERATURE_C 25
#define CABIN_FAN_FULL_TEMPERATURE_C 45
#define CABIN_FAN_DUTY_PER_DEGREE 5

typedef enum {
    RX_PDU_CABIN_FAN_REQUEST,
    RX_PDU_DIAGNOSTIC_REQUEST
} AutosarRxPdu;

typedef enum {
    TX_PDU_CABIN_FAN_STATUS,
    TX_PDU_DIAGNOSTIC_RESPONSE
} AutosarTxPdu;

bool CanIf_Receive(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame);
void CanIf_Transmit(AutosarEcu *ecu, AutosarTxPdu pdu, const uint8_t *data, uint8_t length);

bool PduR_CanIfRxIndication(AutosarEcu *ecu, uint32_t now_ms, AutosarRxPdu pdu,
                          const AutosarFrame *frame);
void PduR_ComTransmit(AutosarEcu *ecu, const uint8_t *data, uint8_t length);
void PduR_DcmTransmit(AutosarEcu *ecu, const uint8_t *data, uint8_t length);

bool Com_RxIndication(AutosarEcu *ecu, uint32_t now_ms, const AutosarFrame *frame);
void Com_MainFunction(AutosarEcu *ecu, uint32_t now_ms);
void Com_SendFanStatus(AutosarEcu *ecu);

void Rte_RunCabinFan(AutosarEcu *ecu);
uint8_t CabinFan_CalculateDuty(int16_t temperature_c, bool enabled, AutosarInputStatus status);

void Dem_SetInputTimeout(AutosarEcu *ecu, bool active);
bool Dcm_RxIndication(AutosarEcu *ecu, const AutosarFrame *frame);

#endif
