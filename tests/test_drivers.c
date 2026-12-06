#include "host_board.h"
#include "host_bus.h"
#include "host_csm.h"
#include "host_nv.h"
#include "host_secure.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #condition); \
            return false;                                                        \
        }                                                                        \
    } while (0)

static bool crypto_vectors(void)
{
    static const uint8_t abc_digest[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
    };
    static const uint8_t rfc4231_mac[32] = {
        0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53, 0x5c, 0xa8, 0xaf, 0xce, 0xaf, 0x0b, 0xf1, 0x2b,
        0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83, 0x3d, 0xa7, 0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7
    };
    uint8_t output[HOST_CRYPTO_DIGEST_SIZE];
    HostCryptoJob job = {
        .primitive = HOST_CRYPTO_SHA256, .input = (const uint8_t *)"abc", .input_length = 3,
        .output = output, .output_capacity = sizeof(output)
    };
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_OK);
    CHECK(memcmp(output, abc_digest, sizeof(output)) == 0);
    uint8_t key[20];
    memset(key, 0x0b, sizeof(key));
    job.primitive = HOST_CRYPTO_HMAC_SHA256;
    job.input = (const uint8_t *)"Hi There";
    job.input_length = 8;
    job.key = key;
    job.key_length = sizeof(key);
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_OK);
    CHECK(memcmp(output, rfc4231_mac, sizeof(output)) == 0);
    job.output_capacity = sizeof(output) - 1;
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_INVALID);
    job = (HostCryptoJob){.primitive = HOST_CRYPTO_RANDOM, .output = output, .output_capacity = 16};
    output[16] = 0x5au;
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_OK && output[16] == 0x5au);
    return true;
}

static bool aes_gcm_known_answer(void)
{
    const uint8_t key[HOST_CRYPTO_AES_KEY_SIZE] = {0};
    const uint8_t nonce[HOST_CRYPTO_NONCE_SIZE] = {0};
    const uint8_t input[16] = {0};
    const uint8_t expected_cipher[16] = {
        0x03,0x88,0xda,0xce,0x60,0xb6,0xa3,0x92,0xf3,0x28,0xc2,0xb9,0x71,0xb2,0xfe,0x78
    };
    const uint8_t expected_tag[16] = {
        0xab,0x6e,0x47,0xd4,0x2c,0xec,0x13,0xbd,0xf5,0x3a,0x67,0xb2,0x12,0x57,0xbd,0xdf
    };
    uint8_t cipher[sizeof(input)], tag[HOST_CRYPTO_TAG_SIZE], recovered[sizeof(input)];
    HostCryptoJob job = {
        .primitive = HOST_CRYPTO_AES_GCM_SEAL, .input = input, .input_length = sizeof(input),
        .key = key, .key_length = sizeof(key), .nonce = nonce,
        .output = cipher, .output_capacity = sizeof(cipher), .generated_tag = tag
    };
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_OK);
    CHECK(memcmp(cipher, expected_cipher, sizeof(cipher)) == 0);
    CHECK(memcmp(tag, expected_tag, sizeof(tag)) == 0);
    job.primitive = HOST_CRYPTO_AES_GCM_OPEN;
    job.input = cipher;
    job.expected_tag = tag;
    job.output = recovered;
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_OK && memcmp(recovered, input, sizeof(input)) == 0);
    tag[0] ^= 1u;
    memset(recovered, 0x5a, sizeof(recovered));
    CHECK(HostCrypto_ProcessJob(&job) == HOST_CRYPTO_AUTH_FAILED);
    for (size_t i = 0; i < sizeof(recovered); ++i) {
        CHECK(recovered[i] == 0x5au);
    }
    return true;
}

typedef struct {
    unsigned count;
    HostCryptoResult result;
} CryptoCompletion;

static void record_completion(void *context, HostCryptoResult result)
{
    CryptoCompletion *completion = context;
    ++completion->count;
    completion->result = result;
}

static bool csm_async_dispatch(void)
{
    HostCsmQueue queue = {0};
    CryptoCompletion completed = {0};
    uint8_t output[HOST_CRYPTO_DIGEST_SIZE] = {0};
    HostCryptoJob job = {.input = (const uint8_t *)"abc", .input_length = 3,
                         .output = output, .output_capacity = sizeof(output)};
    CHECK(HostCryIf_ProcessJob(1, &job) == HOST_CRYPTO_INVALID);
    CHECK(HostCsm_Submit(&queue, HOST_CSM_HASH, &job, record_completion, &completed));
    CHECK(!HostCsm_Submit(&queue, HOST_CSM_HASH, &job, record_completion, &completed));
    CHECK(completed.count == 0 && output[0] == 0);
    HostCsm_MainFunction(&queue);
    CHECK(completed.count == 1 && completed.result == HOST_CRYPTO_OK && output[0] == 0xba);
    HostCsm_MainFunction(&queue);
    CHECK(completed.count == 1);
    return true;
}

static bool flash_operations(void)
{
    HostMemImage image;
    HostMem memory;
    HostMem_Format(&image);
    HostMem_Init(&memory, &image);
    HostMemArea area;
    CHECK(HostMemArea_Init(&area, &memory, HOST_MEM_SECTOR, HOST_MEM_SECTOR));
    uint8_t input[24] = {0};
    uint8_t result[sizeof(input)];
    CHECK(!HostMem_Write(&memory, 1, input, sizeof(input)));
    CHECK(!HostMem_Erase(&memory, HOST_MEM_PAGE, HOST_MEM_SECTOR));
    CHECK(!HostMem_Read(&memory, 1, result, SIZE_MAX));
    CHECK(!HostMemArea_Read(&area, HOST_MEM_SECTOR - 1u, result, sizeof(result)));
    CHECK(HostMemArea_Write(&area, 0, input, HOST_MEM_PAGE));
    HostMem_MainFunction(&memory);
    CHECK(image.bytes[HOST_MEM_SECTOR] == 0 && image.bytes[0] == 0xff);
    CHECK(HostMem_Write(&memory, 0, input, sizeof(input)));
    CHECK(!HostMem_Read(&memory, 0, result, sizeof(result)));
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_PENDING);
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_OK);
    CHECK(HostMem_Read(&memory, 0, result, sizeof(result)));
    HostMem_MainFunction(&memory);
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_OK && memcmp(input, result, sizeof(input)) == 0);

    input[sizeof(input) - 1] = 1u;
    CHECK(HostMem_Write(&memory, 0, input, sizeof(input)));
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_NOT_ERASED);
    CHECK(HostMem_BlankCheck(&memory, 0, sizeof(input)));
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_INCONSISTENT);
    CHECK(HostMem_Erase(&memory, 0, HOST_MEM_SECTOR));
    for (size_t i = 0; i < HOST_MEM_SECTOR / HOST_MEM_STEP; ++i) {
        HostMem_MainFunction(&memory);
    }
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_OK);
    CHECK(HostMem_BlankCheck(&memory, 0, sizeof(input)));
    HostMem_MainFunction(&memory);
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_OK);
    return true;
}

static HostNvResult finish_nv(HostNv *store)
{
    for (unsigned i = 0; i < 16 && HostNv_GetResult(store) == HOST_NV_PENDING; ++i) {
        HostNv_MainFunction(store);
    }
    return HostNv_GetResult(store);
}

static bool journal_recovers_earlier_generation(void)
{
    uint8_t key[HOST_CRYPTO_DIGEST_SIZE] = {4};
    HostMemImage image;
    HostMem memory;
    HostNv store;
    HostMem_Format(&image);
    HostMem_Init(&memory, &image);
    HostNv_Init(&store, &memory, key);
    const HostNvData first = {.command = {70, 1}, .status = {25, 1}};
    const HostNvData second = {.command = {80, 1}, .status = {75, 1}};
    CHECK(!HostNv_Save(&store, &first));
    CHECK(HostNv_Load(&store) && finish_nv(&store) == HOST_NV_EMPTY);
    CHECK(HostNv_Save(&store, &first) && finish_nv(&store) == HOST_NV_OK);
    CHECK(HostNv_Save(&store, &second));
    for (unsigned i = 0; i < 5; ++i) {
        HostNv_MainFunction(&store);
    }
    CHECK(HostNv_GetResult(&store) == HOST_NV_PENDING);
    HostMem_Init(&memory, &image);
    HostNv_Clear(&store);
    HostNv_Init(&store, &memory, key);
    HostNvData actual;
    CHECK(HostNv_Load(&store) && finish_nv(&store) == HOST_NV_OK);
    CHECK(HostNv_GetData(&store, &actual) && actual.status[0] == 25);
    CHECK(HostNv_Save(&store, &second) && finish_nv(&store) == HOST_NV_OK);
    CHECK(HostNv_Load(&store) && finish_nv(&store) == HOST_NV_OK);
    CHECK(HostNv_GetData(&store, &actual) && actual.status[0] == 75);
    image.bytes[HOST_MEM_SECTOR + 10u] ^= 1u;
    CHECK(HostNv_Load(&store) && finish_nv(&store) == HOST_NV_OK);
    CHECK(HostNv_GetData(&store, &actual) && actual.status[0] == 25);
    image.bytes[10u] ^= 1u;
    CHECK(HostNv_Load(&store) && finish_nv(&store) == HOST_NV_CORRUPT);
    CHECK(!HostNv_Save(&store, &first));
    HostNv_Clear(&store);
    return true;
}

static bool radio_queue_and_link(void)
{
    HostRadio a, b;
    HostRadio_Init(&a, HOST_RADIO_CV2X, 1);
    HostRadio_Init(&b, HOST_RADIO_CV2X, 2);
    uint8_t data[] = {99};
    CHECK(!HostRadio_Transmit(&a, 2, data, sizeof(data)));
    HostRadio_SetOnline(&a, true);
    CHECK(HostRadio_Transmit(&a, 2, data, sizeof(data)));
    HostRadio_MainFunction(&a, &b);
    CHECK(HostRadio_GetTxResult(&a) == HOST_RADIO_LINK_DOWN);
    HostRadio_SetOnline(&b, true);
    for (uint8_t value = 0; value < HOST_RADIO_RX_SLOTS; ++value) {
        data[0] = value;
        CHECK(HostRadio_Transmit(&a, 2, data, sizeof(data)));
        data[0] = 99;
        HostRadio_MainFunction(&a, &b);
        CHECK(HostRadio_GetTxResult(&a) == HOST_RADIO_DELIVERED);
    }
    CHECK(HostRadio_Transmit(&a, 2, data, sizeof(data)));
    HostRadio_MainFunction(&a, &b);
    CHECK(HostRadio_GetTxResult(&a) == HOST_RADIO_RX_FULL);
    HostRadioFrame frame;
    for (uint8_t value = 0; value < HOST_RADIO_RX_SLOTS; ++value) {
        CHECK(HostRadio_Receive(&b, &frame) && frame.data[0] == value && frame.source == 1);
    }
    CHECK(!HostRadio_Receive(&b, &frame));
    return true;
}

static bool secure_channel_auth_and_replay(void)
{
    const uint8_t key[HOST_CRYPTO_AES_KEY_SIZE] = {7};
    const uint8_t session[HOST_SECURE_SESSION_SIZE] = {8};
    const uint8_t data[] = {70, 1};
    HostSecure a, b;
    HostSecure_Init(&a, 1, 2, key, session);
    HostSecure_Init(&b, 2, 1, key, session);
    HostRadioFrame frame = {.source = 1, .destination = 2};
    CHECK(HostSecure_Seal(&a, data, sizeof(data), frame.data, sizeof(frame.data), &frame.length) ==
          HOST_SECURE_OK);
    uint8_t result[sizeof(data)] = {0};
    size_t received = 0;
    frame.data[6] ^= 2u;
    CHECK(HostSecure_Open(&b, &frame, result, sizeof(result), &received) == HOST_SECURE_AUTH_FAILED);
    CHECK(received == 0 && result[0] == 0 && b.rx_sequence == 0);
    frame.data[6] ^= 2u;
    CHECK(HostSecure_Open(&b, &frame, result, sizeof(result), &received) == HOST_SECURE_OK);
    CHECK(received == sizeof(result) && memcmp(result, data, sizeof(data)) == 0);
    CHECK(HostSecure_Open(&b, &frame, result, sizeof(result), &received) == HOST_SECURE_REPLAY);
    a.tx_sequence = UINT32_MAX;
    CHECK(HostSecure_Seal(&a, data, sizeof(data), frame.data, sizeof(frame.data), &frame.length) ==
          HOST_SECURE_EXHAUSTED);
    HostSecure_Clear(&a);
    HostSecure_Clear(&b);
    return true;
}

static bool eeprom_and_memory_self_tests(void)
{
    HostMemImage image;
    HostMem memory;
    HostMem_Format(&image);
    HostMem_InitEeprom(&memory, &image);
    uint8_t data = 0;
    CHECK(HostMem_Write(&memory, 3, &data, 1));
    HostMem_MainFunction(&memory);
    data = 0xff;
    CHECK(HostMem_Write(&memory, 3, &data, 1));
    HostMem_MainFunction(&memory);
    CHECK(HostMem_GetJobResult(&memory) == HOST_MEM_OK && image.bytes[3] == 0xff);
    CHECK(!HostMem_Erase(&memory, 0, HOST_MEM_SECTOR));

    HostMem_Init(&memory, &image);
    memcpy(image.bytes, "123456789", 9);
    CHECK(HostFlsTst_Check(&memory, 0, 9, 0xcbf43926u));
    CHECK(!HostFlsTst_Check(&memory, 0, 9, 0xcbf43927u));
    uint8_t scratch[] = {1, 2, 3};
    CHECK(HostRamTst_Check(scratch, sizeof(scratch)));
    CHECK(scratch[0] == 1 && scratch[1] == 2 && scratch[2] == 3);
    return true;
}

static bool board_timing_io_and_cdd(void)
{
    HostBoard board;
    CHECK(!HostMcu_Init(&board, 0));
    CHECK(HostMcu_Init(&board, 1000000u));
    CHECK(HostPort_Configure(&board, 0, HOST_PIN_OUTPUT));
    CHECK(HostPort_Configure(&board, 1, HOST_PIN_ANALOG));
    CHECK(HostPort_Configure(&board, 2, HOST_PIN_PWM));
    CHECK(HostPort_Configure(&board, 3, HOST_PIN_CAPTURE));
    CHECK(!HostDio_Write(&board, 1, true));
    CHECK(HostDio_Write(&board, 0, false));
    CHECK(!HostAdc_SetInput(&board, 1, 4096));
    CHECK(HostAdc_SetInput(&board, 1, 2048));
    uint16_t adc = 0;
    CHECK(HostAdc_Read(&board, 1, &adc) && adc == 2048);
    CHECK(HostPwm_Configure(&board, 2, 100, 25));
    bool level;
    CHECK(HostPwm_Read(&board, 2, &level) && level);
    CHECK(HostGpt_Start(&board, 25) && HostWdg_Start(&board, 100));
    CHECK(HostOcu_Schedule(&board, 0, 25, true));
    CHECK(!HostPort_Configure(&board, 0, HOST_PIN_ANALOG));
    CHECK(HostMcu_Advance(&board, 25) && HostGpt_Elapsed(&board));
    CHECK(HostDio_Read(&board, 0, &level) && level);
    CHECK(HostPwm_Read(&board, 2, &level) && !level);

    HostCapture capture = {0};
    HostTachSample sample = {0};
    CHECK(HostIcu_Capture(&board, 3, &capture, UINT32_MAX - 4999u));
    CHECK(!HostCddTach_Read(&capture, 5000u, 2, 1000, &sample));
    CHECK(HostIcu_Capture(&board, 3, &capture, 5000u));
    CHECK(!HostIcu_Capture(&board, 3, &capture, 5000u));
    CHECK(HostCddTach_Read(&capture, 5050u, 2, 1000, &sample));
    CHECK(sample.rpm == 3000u && sample.age_us == 50);
    CHECK(!HostCddTach_Read(&capture, 6001u, 2, 1000, &sample));
    CHECK(HostWdg_Service(&board));
    CHECK(HostMcu_Advance(&board, 124) && !HostWdg_Expired(&board));
    CHECK(HostMcu_Advance(&board, 125) && HostWdg_Expired(&board));
    CHECK(!HostDio_Write(&board, 0, true));
    return true;
}

static bool bus_profiles_and_spi(void)
{
    HostBus a, b;
    HostBusConfig config = {.kind = HOST_BUS_LIN};
    CHECK(HostBus_Init(&a, &config) && HostBus_Init(&b, &config));
    HostBus_SetOnline(&a, true);
    HostBus_SetOnline(&b, true);
    HostBusFrame frame = {.id = 0x12, .length = 2, .data = {0x0f, 0x01}};
    CHECK(HostBus_Send(&a, &b, 0, &frame) == HOST_BUS_OK && HostBus_Read(&b, &frame));
    CHECK(frame.lin_pid == 0x92u && frame.lin_checksum == 0x5du);
    frame.id = 0x3c;
    CHECK(HostBus_Send(&a, &b, 0, &frame) == HOST_BUS_OK && HostBus_Read(&b, &frame));
    CHECK(frame.lin_checksum == 0xefu);
    frame.id = 0x64;
    CHECK(HostBus_Send(&a, &b, 0, &frame) == HOST_BUS_INVALID);

    config = (HostBusConfig){.kind = HOST_BUS_FLEXRAY, .scheduled_id = 4, .cycle_us = 100,
                             .first_us = 10, .last_us = 20};
    for (unsigned profile = HOST_BUS_FLEXRAY; profile <= HOST_BUS_TTCAN; ++profile) {
        config.kind = (HostBusKind)profile;
        CHECK(HostBus_Init(&a, &config) && HostBus_Init(&b, &config));
        HostBus_SetOnline(&a, true);
        HostBus_SetOnline(&b, true);
        frame.id = 4;
        CHECK(HostBus_Send(&a, &b, 109, &frame) == HOST_BUS_OUTSIDE_SLOT);
        CHECK(HostBus_Send(&a, &b, 110, &frame) == HOST_BUS_OK);
        CHECK(HostBus_Send(&a, &b, 120, &frame) == HOST_BUS_OUTSIDE_SLOT);
    }
    for (unsigned profile = HOST_BUS_CAN; profile <= HOST_BUS_CAN_XL; ++profile) {
        config.kind = (HostBusKind)profile;
        CHECK(HostBus_Init(&a, &config) && HostBus_Init(&b, &config));
        HostBus_SetOnline(&a, true);
        HostBus_SetOnline(&b, true);
        frame.length = HOST_BUS_MAX_PAYLOAD;
        CHECK(HostBus_Send(&a, &b, 0, &frame) ==
              (profile == HOST_BUS_CAN ? HOST_BUS_INVALID : HOST_BUS_OK));
    }
    config.kind = HOST_BUS_ETH;
    CHECK(HostBus_Init(&a, &config) && HostBus_Init(&b, &config));
    HostBus_SetOnline(&a, true);
    HostBus_SetOnline(&b, true);
    frame.length = 13;
    CHECK(HostBus_Send(&a, &b, 0, &frame) == HOST_BUS_INVALID);
    frame.length = 14;
    CHECK(HostBus_Send(&a, &b, 0, &frame) == HOST_BUS_OK);

    HostSpiRegisters registers = {0};
    const uint8_t write[] = {4, 0x35, 0x81};
    const uint8_t read[] = {0x84, 0, 0};
    uint8_t response[sizeof(write)] = {0};
    CHECK(HostSpi_Transfer(&registers, write, response, sizeof(write)));
    CHECK(HostSpi_Transfer(&registers, read, response, sizeof(read)));
    CHECK(response[1] == 0x35 && response[2] == 0x81);
    return true;
}

int main(void)
{
    bool (*const tests[])(void) = {
        crypto_vectors, aes_gcm_known_answer, csm_async_dispatch, flash_operations,
        journal_recovers_earlier_generation, radio_queue_and_link, secure_channel_auth_and_replay,
        eeprom_and_memory_self_tests, board_timing_io_and_cdd, bus_profiles_and_spi
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (!tests[i]()) {
            return 1;
        }
    }
    printf("Passed %zu host driver tests\n", sizeof(tests) / sizeof(tests[0]));
    return 0;
}
