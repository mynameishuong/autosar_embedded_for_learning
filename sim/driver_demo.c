#include "autosar.h"
#include "host_board.h"
#include "host_bus.h"
#include "host_csm.h"
#include "host_nv.h"
#include "host_secure.h"
#include "lab_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PANEL = 1, ECU = 2, MAX_NV_TICKS = 16 };

static bool start_stage(bool stepped)
{
    const bool ready = !stepped || getchar() == '\n';
#ifdef AUTOSAR_LAB_TRACE
    if (ready && stepped) {
        LabTrace_Reset();
    }
#endif
    return ready;
}

static void report_calls(bool stepped)
{
#ifdef AUTOSAR_LAB_TRACE
    if (stepped) {
        printf("@TRACE ");
        LabTrace_PrintJson();
        putchar('\n');
    }
#else
    (void)stepped;
#endif
}

static bool run_nv(HostNv *store, HostNvResult expected)
{
    LAB_TRACE("driver.nv_schedule");
    for (unsigned tick = 0; tick < MAX_NV_TICKS && HostNv_GetResult(store) == HOST_NV_PENDING; ++tick) {
        HostNv_MainFunction(store);
    }
    return HostNv_GetResult(store) == expected;
}

static bool radio_exchange(HostRadio *from, HostRadio *to, const uint8_t *packet,
                           size_t length, HostRadioFrame *received)
{
    LAB_VALUE("driver.radio", length);
    if (!HostRadio_Transmit(from, to->address, packet, length)) {
        return false;
    }
    HostRadio_MainFunction(from, to);
    return HostRadio_GetTxResult(from) == HOST_RADIO_DELIVERED && HostRadio_Receive(to, received);
}

static void capture_status(void *user, const AutosarFrame *frame)
{
    if (frame->id == AUTOSAR_CAN_STATUS_ID) {
        *(AutosarFrame *)user = *frame;
    }
}

static bool run_cabin_bus(const uint8_t *command, uint8_t *response)
{
    LAB_TRACE("driver.bridge_can");
    const HostBusConfig config = {.kind = HOST_BUS_CAN};
    HostBus panel, ecu;
    if (!HostBus_Init(&panel, &config) || !HostBus_Init(&ecu, &config)) {
        return false;
    }
    HostBus_SetOnline(&panel, true);
    HostBus_SetOnline(&ecu, true);
    HostBusFrame bus_frame = {.id = AUTOSAR_CAN_INPUT_ID, .length = 2, .data = {command[0], command[1]}};
    if (HostBus_Send(&panel, &ecu, 20000u, &bus_frame) != HOST_BUS_OK ||
        !HostBus_Read(&ecu, &bus_frame)) {
        return false;
    }
    const AutosarFrame rx = {bus_frame.id, (uint8_t)bus_frame.length, {bus_frame.data[0], bus_frame.data[1]}};
    AutosarFrame status = {0};
    AutosarEcu cabin;
    Autosar_Init(&cabin, 0, capture_status, &status);
    if (!Autosar_Receive(&cabin, 20u, &rx)) {
        return false;
    }
    Autosar_Tick(&cabin, 100u);
    if (status.dlc != 2u) {
        return false;
    }
    bus_frame = (HostBusFrame){.id = status.id, .length = status.dlc, .data = {status.data[0], status.data[1]}};
    if (HostBus_Send(&ecu, &panel, 100000u, &bus_frame) != HOST_BUS_OK ||
        !HostBus_Read(&panel, &bus_frame)) {
        return false;
    }
    response[0] = bus_frame.data[0];
    response[1] = bus_frame.data[1];
    return true;
}

static bool exchange_command(HostRadio *panel, HostRadio *ecu, HostSecure *client,
                             HostSecure *server, const HostNvData *input, HostNvData *result,
                             bool stepped)
{
    uint8_t packet[HOST_RADIO_MTU];
    size_t length = 0;
    if (!start_stage(stepped) ||
        HostSecure_Seal(client, input->command, sizeof(input->command),
                        packet, sizeof(packet), &length) != HOST_SECURE_OK) {
        return false;
    }

    HostRadioFrame received;
    size_t decoded = 0;
    packet[length - 1] ^= 1u;
    if (!radio_exchange(panel, ecu, packet, length, &received) ||
        HostSecure_Open(server, &received, result->command, sizeof(result->command), &decoded) !=
            HOST_SECURE_AUTH_FAILED) {
        return false;
    }
    report_calls(stepped);
    puts("RX rejected invalid authentication tag");

    if (!start_stage(stepped)) {
        return false;
    }
    packet[length - 1] ^= 1u;
    if (!radio_exchange(panel, ecu, packet, length, &received) ||
        HostSecure_Open(server, &received, result->command, sizeof(result->command), &decoded) !=
            HOST_SECURE_OK || decoded != sizeof(result->command)) {
        return false;
    }
    report_calls(stepped);
    printf("RX authenticated %d C enable=%u\n",
           (int)result->command[0] - 40, (unsigned)result->command[1]);

    if (!start_stage(stepped) || !run_cabin_bus(result->command, result->status)) {
        return false;
    }
    report_calls(stepped);
    printf("CAN 321 %02X%02X -> 322 %02X%02X\n",
           (unsigned)result->command[0], (unsigned)result->command[1],
           (unsigned)result->status[0], (unsigned)result->status[1]);
    return true;
}

static bool persist_and_restore(HostNv *store, HostMem *memory, HostMemImage *image,
                                const uint8_t *storage_key, HostNvData *data, bool stepped)
{
    if (!start_stage(stepped) || !HostNv_Load(store) || !run_nv(store, HOST_NV_EMPTY) ||
        !HostNv_Save(store, data) || !run_nv(store, HOST_NV_OK)) {
        return false;
    }
    report_calls(stepped);
    puts("FLASH write and readback verified");

    if (!start_stage(stepped)) {
        return false;
    }
    HostNv_Clear(store);
    HostMem_Init(memory, image);
    HostNv_Init(store, memory, storage_key);
    if (!HostNv_Load(store) || !run_nv(store, HOST_NV_OK) || !HostNv_GetData(store, data)) {
        return false;
    }
    report_calls(stepped);
    printf("RESTART recovered duty=%u status=%u\n", (unsigned)data->status[0], (unsigned)data->status[1]);
    return true;
}

static bool apply_pwm(uint8_t duty, bool stepped)
{
    HostBoard board;
    bool level;
    LAB_VALUE("driver.actuate", duty);
    if (!HostMcu_Init(&board, 1000000u) || !HostPort_Configure(&board, 0, HOST_PIN_PWM) ||
        !HostPwm_Configure(&board, 0, 1000u, duty) || !HostPwm_Read(&board, 0, &level)) {
        return false;
    }
    report_calls(stepped);
    printf("PWM configured duty=%u period=1000 us\n", (unsigned)duty);
    return true;
}

static bool exchange_response(HostRadio *ecu, HostRadio *panel, HostSecure *server,
                              HostSecure *client, const HostNvData *data, bool stepped)
{
    uint8_t packet[HOST_RADIO_MTU];
    uint8_t decoded[sizeof(data->status)];
    size_t length = 0;
    HostRadioFrame received;
    LAB_TRACE("driver.reply");
    if (HostSecure_Seal(server, data->status, sizeof(data->status), packet, sizeof(packet), &length) !=
            HOST_SECURE_OK || !radio_exchange(ecu, panel, packet, length, &received) ||
        HostSecure_Open(client, &received, decoded, sizeof(decoded), &length) != HOST_SECURE_OK ||
        length != sizeof(decoded) || decoded[0] != data->status[0] || decoded[1] != data->status[1]) {
        return false;
    }
    report_calls(stepped);
    printf("TX decrypted duty=%u status=%u\n", (unsigned)decoded[0], (unsigned)decoded[1]);
    return true;
}

static bool run_session(const HostNvData *input, bool stepped)
{
    if (!start_stage(stepped)) {
        return false;
    }
    uint8_t secrets[HOST_CRYPTO_AES_KEY_SIZE + HOST_SECURE_SESSION_SIZE + HOST_CRYPTO_DIGEST_SIZE];
    const HostCryptoJob rng = {
        .output = secrets, .output_capacity = sizeof(secrets)
    };
    LAB_TRACE("driver.boot");
    if (HostCsm_ProcessJob(HOST_CSM_ENTROPY, &rng) != HOST_CRYPTO_OK) {
        HostCrypto_Clear(secrets, sizeof(secrets));
        return false;
    }
    const uint8_t *session = &secrets[HOST_CRYPTO_AES_KEY_SIZE];
    const uint8_t *storage_key = &session[HOST_SECURE_SESSION_SIZE];
    HostSecure client, server;
    HostSecure_Init(&client, PANEL, ECU, secrets, session);
    HostSecure_Init(&server, ECU, PANEL, secrets, session);
    HostRadio panel, ecu;
    HostRadio_Init(&panel, HOST_RADIO_WETH, PANEL);
    HostRadio_Init(&ecu, HOST_RADIO_WETH, ECU);
    HostRadio_SetOnline(&panel, true);
    HostRadio_SetOnline(&ecu, true);
    HostMemImage image;
    HostMem memory;
    HostMem_Format(&image);
    HostMem_Init(&memory, &image);
    HostNv store;
    HostNv_Init(&store, &memory, storage_key);

    report_calls(stepped);
    puts("BOOT two radio endpoints, CNG session, flash image");
    HostNvData data = {0};
    bool ok = exchange_command(&panel, &ecu, &client, &server, input, &data, stepped) &&
              persist_and_restore(&store, &memory, &image, storage_key, &data, stepped) &&
              start_stage(stepped) && apply_pwm(data.status[0], stepped) &&
              start_stage(stepped) && exchange_response(&ecu, &panel, &server, &client, &data, stepped);
    HostSecure_Clear(&client);
    HostSecure_Clear(&server);
    HostNv_Clear(&store);
    HostCrypto_Clear(secrets, sizeof(secrets));
    return ok;
}

static bool parse_argument(const char *text, long minimum, long maximum, long *value)
{
    char *end;
    long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0' || parsed < minimum || parsed > maximum) {
        return false;
    }
    *value = parsed;
    return true;
}

int main(int argc, char **argv)
{
    bool stepped = argc > 1 && strcmp(argv[1], "--step") == 0;
#ifdef AUTOSAR_LAB_TRACE
    if (argc > 1 && strcmp(argv[1], "--walk") == 0) {
        LabTrace_SetWalking(true);
        stepped = true;
    }
#endif
    const int first = stepped ? 2 : 1;
    long temperature = 30;
    long enabled = 1;
    if (argc != first && (argc != first + 2 || !parse_argument(argv[first], -40, 125, &temperature) ||
                          !parse_argument(argv[first + 1], 0, 1, &enabled))) {
        fputs("Usage: driver_demo [--step] [temperature_C -40..125 and enable 0..1]\n", stderr);
        return 2;
    }
    if (stepped && setvbuf(stdout, NULL, _IONBF, 0) != 0) {
        fputs("Could not enable immediate step output.\n", stderr);
        return 2;
    }
    const HostNvData input = {.command = {(uint8_t)(temperature + 40), (uint8_t)enabled}};
    if (!run_session(&input, stepped)) {
        fputs("Driver loop failed. See the last completed stage in the trace.\n", stderr);
        return 1;
    }
    return 0;
}
