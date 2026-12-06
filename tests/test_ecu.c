#include "autosar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t count;
    AutosarFrame last;
} Capture;

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #condition);     \
            return false;                                                             \
        }                                                                             \
    } while (0)

static void capture_frame(void *user, const AutosarFrame *frame)
{
    Capture *capture = user;
    capture->last = *frame;
    ++capture->count;
}

static void print_frame(FILE *stream, uint16_t id, size_t dlc, const uint8_t *data)
{
    fprintf(stream, "%03X DLC %zu", (unsigned int)id, dlc);
    for (size_t i = 0u; i < dlc && i < AUTOSAR_CAN_MAX_DATA_SIZE; ++i) {
        fprintf(stream, " %02X", (unsigned int)data[i]);
    }
}

static bool check_frame(const Capture *capture, size_t count, uint16_t id, size_t dlc,
                        const uint8_t *data, const char *test, int line)
{
    if (capture->count == count && capture->last.id == id && capture->last.dlc == dlc &&
        memcmp(capture->last.data, data, dlc) == 0) {
        return true;
    }

    fprintf(stderr, "%s:%d: expected transmission %zu: ", test, line, count);
    print_frame(stderr, id, dlc, data);
    fprintf(stderr, "\nReceived %zu transmission(s), last: ", capture->count);
    print_frame(stderr, capture->last.id, capture->last.dlc, capture->last.data);
    fputc('\n', stderr);
    return false;
}

#define CHECK_TX(capture, count, id, ...)                                                       \
    do {                                                                                        \
        const uint8_t expected_data[] = {__VA_ARGS__};                                            \
        if (!check_frame(&(capture), (count), (id), sizeof(expected_data), expected_data,          \
                         __func__, __LINE__)) {                                                  \
            return false;                                                                       \
        }                                                                                       \
    } while (0)

static bool send_fan_command(AutosarEcu *ecu, uint32_t now_ms, uint8_t raw_temperature,
                             uint8_t enable)
{
    const AutosarFrame frame = {AUTOSAR_CAN_INPUT_ID, 2u, {raw_temperature, enable}};
    return Autosar_Receive(ecu, now_ms, &frame);
}

static bool read_did(AutosarEcu *ecu, uint32_t now_ms, uint16_t did)
{
    const AutosarFrame frame = {
        AUTOSAR_CAN_DIAG_REQUEST_ID, 4u, {3u, 0x22u, (uint8_t)(did >> 8u), (uint8_t)did}
    };
    return Autosar_Receive(ecu, now_ms, &frame);
}

static bool boot_timeout_and_recovery(void)
{
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 1000u, capture_frame, &capture);
    CHECK(capture.count == 0u);

    Autosar_Tick(&ecu, 1000u);
    CHECK_TX(capture, 1u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_WAITING);
    Autosar_Tick(&ecu, 1299u);
    CHECK_TX(capture, 2u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_WAITING);
    CHECK(read_did(&ecu, 1299u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 3u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 0u, 0u, 0u, 0u);

    CHECK(read_did(&ecu, 1300u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 4u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 1u, 1u, 0u, 0u);
    Autosar_Tick(&ecu, 1300u);
    CHECK_TX(capture, 5u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_TIMEOUT);
    CHECK(read_did(&ecu, 1600u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 6u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 1u, 1u, 0u, 0u);

    CHECK(send_fan_command(&ecu, 1600u, 85u, 1u));
    CHECK(read_did(&ecu, 1600u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 7u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 0u, 1u, 0u, 0u);
    Autosar_Tick(&ecu, 1600u);
    CHECK_TX(capture, 8u, AUTOSAR_CAN_STATUS_ID, 100u, AUTOSAR_INPUT_OK);
    return true;
}

static bool command_validation_and_deadline(void)
{
    const AutosarFrame invalid_frames[] = {
        {AUTOSAR_CAN_STATUS_ID, 2u, {85u, 1u}},
        {0xB21u, 2u, {85u, 1u}},
        {AUTOSAR_CAN_INPUT_ID, 1u, {85u, 1u}},
        {AUTOSAR_CAN_INPUT_ID, 3u, {85u, 1u}},
        {AUTOSAR_CAN_INPUT_ID, 9u, {85u, 1u}},
        {AUTOSAR_CAN_INPUT_ID, 2u, {166u, 1u}},
        {AUTOSAR_CAN_INPUT_ID, 2u, {85u, 3u}},
        {AUTOSAR_CAN_INPUT_ID, 2u, {85u, 0x80u}},
    };
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 0u, capture_frame, &capture);
    CHECK(send_fan_command(&ecu, 20u, 70u, 1u));

    for (size_t i = 0u; i < sizeof(invalid_frames) / sizeof(invalid_frames[0]); ++i) {
        const AutosarFrame *frame = &invalid_frames[i];
        if (Autosar_Receive(&ecu, 100u + (uint32_t)i, frame)) {
            fputs("Unexpectedly accepted command: ", stderr);
            print_frame(stderr, frame->id, frame->dlc, frame->data);
            fputc('\n', stderr);
            return false;
        }
    }
    CHECK(!Autosar_Receive(&ecu, 200u, NULL));
    CHECK(capture.count == 0u);
    CHECK(read_did(&ecu, 319u, AUTOSAR_DID_FAN_STATUS));
    CHECK_TX(capture, 1u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 0u, 25u, 1u, 0u, 0u);

    CHECK(!Autosar_Receive(&ecu, 320u, &invalid_frames[0]));
    CHECK(read_did(&ecu, 320u, AUTOSAR_DID_FAN_STATUS));
    CHECK_TX(capture, 2u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 0u, 0u, 2u, 0u, 0u);
    CHECK(read_did(&ecu, 320u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 3u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 1u, 1u, 0u, 0u);
    return true;
}

static bool duty_curve(void)
{
    const struct {
        uint8_t temperature;
        uint8_t enable;
        uint8_t duty;
    } cases[] = {
        {0u, 1u, 0u},     /* -40 C, minimum signal value */
        {64u, 1u, 0u},    /* 24 C */
        {65u, 1u, 0u},    /* 25 C */
        {66u, 1u, 5u},    /* 26 C */
        {70u, 1u, 25u},   /* 30 C */
        {84u, 1u, 95u},   /* 44 C */
        {85u, 1u, 100u},  /* 45 C */
        {165u, 1u, 100u}, /* 125 C, maximum signal value */
        {165u, 0u, 0u},
    };
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 0u, capture_frame, &capture);

    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const uint32_t now_ms = (uint32_t)i * 100u;
        CHECK(send_fan_command(&ecu, now_ms, cases[i].temperature, cases[i].enable));
        Autosar_Tick(&ecu, now_ms);
        CHECK_TX(capture, i + 1u, AUTOSAR_CAN_STATUS_ID, cases[i].duty, AUTOSAR_INPUT_OK);
    }
    return true;
}

static bool diagnostic_transport_and_nrc(void)
{
    const AutosarFrame invalid_frames[] = {
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 1u, {1u}},
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 2u, {0u, 0x22u}},
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 3u, {3u, 0x22u, 0xF2u}},
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 8u, {8u, 0x22u, 0xF2u, 0u}},
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 8u, {0x10u, 8u, 0x22u, 0xF2u, 0u}},
        {AUTOSAR_CAN_DIAG_REQUEST_ID, 8u, {0x21u, 0x22u, 0xF2u, 0u}},
    };
    const AutosarFrame short_read = {AUTOSAR_CAN_DIAG_REQUEST_ID, 2u, {1u, 0x22u}};
    const AutosarFrame extra_did = {
        AUTOSAR_CAN_DIAG_REQUEST_ID, 6u, {5u, 0x22u, 0xF2u, 0u, 0xF2u, 1u}
    };
    const AutosarFrame unsupported_service = {AUTOSAR_CAN_DIAG_REQUEST_ID, 3u, {2u, 0x10u, 1u}};
    const AutosarFrame padded_read = {
        AUTOSAR_CAN_DIAG_REQUEST_ID, 8u, {3u, 0x22u, 0xF2u, 0u, 0xAAu, 0xAAu, 0xAAu, 0xAAu}
    };
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 0u, capture_frame, &capture);

    for (size_t i = 0u; i < sizeof(invalid_frames) / sizeof(invalid_frames[0]); ++i) {
        const AutosarFrame *frame = &invalid_frames[i];
        if (Autosar_Receive(&ecu, 0u, frame)) {
            fputs("Unexpectedly accepted diagnostic transport frame: ", stderr);
            print_frame(stderr, frame->id, frame->dlc, frame->data);
            fputc('\n', stderr);
            return false;
        }
    }
    CHECK(capture.count == 0u);
    CHECK(Autosar_Receive(&ecu, 0u, &short_read));
    CHECK_TX(capture, 1u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 3u, 0x7Fu, 0x22u, 0x13u, 0u, 0u, 0u, 0u);
    CHECK(Autosar_Receive(&ecu, 0u, &extra_did));
    CHECK_TX(capture, 2u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 3u, 0x7Fu, 0x22u, 0x13u, 0u, 0u, 0u, 0u);
    CHECK(Autosar_Receive(&ecu, 0u, &unsupported_service));
    CHECK_TX(capture, 3u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 3u, 0x7Fu, 0x10u, 0x11u, 0u, 0u, 0u, 0u);
    CHECK(read_did(&ecu, 0u, 0xF2FFu));
    CHECK_TX(capture, 4u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 3u, 0x7Fu, 0x22u, 0x31u, 0u, 0u, 0u, 0u);
    CHECK(Autosar_Receive(&ecu, 0u, &padded_read));
    CHECK_TX(capture, 5u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 0u, 0u, 0u, 0u, 0u);
    return true;
}

static bool timeout_count_saturation(void)
{
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 0u, capture_frame, &capture);
    CHECK(send_fan_command(&ecu, 0u, 85u, 1u));

    /* A valid command at the deadline recovers after recording the event. */
    CHECK(send_fan_command(&ecu, 300u, 85u, 1u));
    CHECK(read_did(&ecu, 300u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 1u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 0u, 1u, 0u, 0u);

    for (uint32_t occurrence = 2u; occurrence <= 256u; ++occurrence) {
        CHECK(send_fan_command(&ecu, 300u * occurrence, 85u, 1u));
    }
    CHECK(read_did(&ecu, 300u * 256u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 2u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 0u, 255u, 0u, 0u);
    CHECK(read_did(&ecu, 300u * 257u, AUTOSAR_DID_TIMEOUT_STATUS));
    CHECK_TX(capture, 3u, AUTOSAR_CAN_DIAG_RESPONSE_ID, 5u, 0x62u, 0xF2u, 1u, 1u, 255u, 0u, 0u);
    return true;
}

static bool cyclic_status_keeps_phase(void)
{
    AutosarEcu ecu;
    Capture capture = {0};
    Autosar_Init(&ecu, 100u, capture_frame, &capture);
    Autosar_Tick(&ecu, 150u);
    CHECK_TX(capture, 1u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_WAITING);
    Autosar_Tick(&ecu, 150u);
    Autosar_Tick(&ecu, 199u);
    CHECK(capture.count == 1u);
    Autosar_Tick(&ecu, 200u);
    CHECK_TX(capture, 2u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_WAITING);
    Autosar_Tick(&ecu, 555u);
    CHECK_TX(capture, 3u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_TIMEOUT);
    Autosar_Tick(&ecu, 599u);
    CHECK(capture.count == 3u);
    Autosar_Tick(&ecu, 600u);
    CHECK_TX(capture, 4u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_TIMEOUT);
    return true;
}

static bool timestamp_wrap_and_independent_instances(void)
{
    const uint32_t start = UINT32_MAX - 49u;
    AutosarEcu ecu;
    AutosarEcu other;
    Capture capture = {0};
    Capture other_capture = {0};
    Autosar_Init(&ecu, start, capture_frame, &capture);
    Autosar_Init(&other, 0u, capture_frame, &other_capture);
    CHECK(send_fan_command(&ecu, start, 70u, 1u));
    Autosar_Tick(&ecu, start);
    CHECK_TX(capture, 1u, AUTOSAR_CAN_STATUS_ID, 25u, AUTOSAR_INPUT_OK);
    CHECK(other_capture.count == 0u);

    Autosar_Tick(&ecu, 49u);
    CHECK(capture.count == 1u);
    CHECK(send_fan_command(&other, 0u, 66u, 1u));
    Autosar_Tick(&other, 0u);
    CHECK_TX(other_capture, 1u, AUTOSAR_CAN_STATUS_ID, 5u, AUTOSAR_INPUT_OK);
    Autosar_Tick(&ecu, 50u);
    CHECK_TX(capture, 2u, AUTOSAR_CAN_STATUS_ID, 25u, AUTOSAR_INPUT_OK);
    Autosar_Tick(&ecu, 249u);
    CHECK_TX(capture, 3u, AUTOSAR_CAN_STATUS_ID, 25u, AUTOSAR_INPUT_OK);
    Autosar_Tick(&ecu, 250u);
    CHECK_TX(capture, 4u, AUTOSAR_CAN_STATUS_ID, 0u, AUTOSAR_INPUT_TIMEOUT);
    Autosar_Tick(&other, 100u);
    CHECK_TX(other_capture, 2u, AUTOSAR_CAN_STATUS_ID, 5u, AUTOSAR_INPUT_OK);
    CHECK(capture.count == 4u);
    return true;
}

int main(void)
{
    bool (*const tests[])(void) = {
        boot_timeout_and_recovery,
        command_validation_and_deadline,
        duty_curve,
        diagnostic_transport_and_nrc,
        timeout_count_saturation,
        cyclic_status_keeps_phase,
        timestamp_wrap_and_independent_instances,
    };

    for (size_t i = 0u; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (!tests[i]()) {
            return EXIT_FAILURE;
        }
    }
    printf("Passed %zu ECU tests\n", sizeof(tests) / sizeof(tests[0]));
    return EXIT_SUCCESS;
}
