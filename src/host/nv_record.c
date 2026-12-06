#include "host_nv.h"
#include "host_csm.h"
#include "lab_trace.h"

#include <string.h>

enum { GENERATION_OFFSET = 4, COMMAND_OFFSET = 8, STATUS_OFFSET = 10, TAG_OFFSET = 32 };
static const uint8_t record_magic[4] = {'C', 'F', 'N', 1u};

_Static_assert(TAG_OFFSET + HOST_CRYPTO_DIGEST_SIZE == HOST_MEM_SECTOR,
               "A journal record occupies exactly one sector");

static bool sign_record(const HostNv *store, uint8_t *digest)
{
    const HostCryptoJob job = {
        .input = store->record, .input_length = TAG_OFFSET,
        .key = store->key, .key_length = sizeof(store->key),
        .output = digest, .output_capacity = HOST_CRYPTO_DIGEST_SIZE
    };
    LAB_TRACE("nv.hmac");
    return HostCsm_ProcessJob(HOST_CSM_RECORD_MAC, &job) == HOST_CRYPTO_OK;
}

static uint32_t record_generation(const HostNv *store)
{
    const uint8_t *generation = &store->record[GENERATION_OFFSET];
    return ((uint32_t)generation[0] << 24u) | ((uint32_t)generation[1] << 16u) |
           ((uint32_t)generation[2] << 8u) | generation[3];
}

static HostNvData record_data(const HostNv *store)
{
    return (HostNvData){
        .command = {store->record[COMMAND_OFFSET], store->record[COMMAND_OFFSET + 1]},
        .status = {store->record[STATUS_OFFSET], store->record[STATUS_OFFSET + 1]}
    };
}

static bool record_blank(const uint8_t *record)
{
    for (size_t index = 0; index < HOST_MEM_SECTOR; ++index) {
        if (record[index] != 0xffu) {
            return false;
        }
    }
    return true;
}

static bool digest_equal(const uint8_t *first, const uint8_t *second)
{
    volatile uint8_t difference = 0;
    for (size_t index = 0; index < HOST_CRYPTO_DIGEST_SIZE; ++index) {
        difference = (uint8_t)(difference | (first[index] ^ second[index]));
    }
    return difference == 0;
}

static bool inspect_record(HostNv *store, size_t slot_address)
{
    if (record_blank(store->record)) {
        LAB_VALUE("nv.blank", slot_address);
        return true;
    }
    uint8_t actual[HOST_CRYPTO_DIGEST_SIZE];
    if (!sign_record(store, actual)) {
        return false;
    }
    uint32_t generation = record_generation(store);
    bool valid = digest_equal(actual, &store->record[TAG_OFFSET]) &&
                 memcmp(store->record, record_magic, sizeof(record_magic)) == 0 &&
                 generation != 0 && ((generation - 1u) % 2u) * HOST_MEM_SECTOR == slot_address;
    HostCrypto_Clear(actual, sizeof(actual));
    if (!valid) {
        store->corrupt_seen = true;
    } else if (generation > store->generation) {
        LAB_VALUE("nv.pick", generation);
        store->generation = generation;
        store->latest = record_data(store);
    }
    return true;
}

void HostNv_Init(HostNv *store, HostMem *memory, const uint8_t key[HOST_CRYPTO_DIGEST_SIZE])
{
    *store = (HostNv){0};
    (void)HostMemArea_Init(&store->area, memory, 0, HOST_MEM_CAPACITY);
    memcpy(store->key, key, sizeof(store->key));
}

bool HostNv_Load(HostNv *store)
{
    LAB_TRACE("nv.scan");
    if (store->result == HOST_NV_PENDING ||
        !HostMemArea_Read(&store->area, 0, store->record, sizeof(store->record))) {
        return false;
    }
    store->generation = 0;
    store->scanned = false;
    store->corrupt_seen = false;
    store->phase = HOST_NV_SCAN_FIRST;
    store->result = HOST_NV_PENDING;
    return true;
}

bool HostNv_Save(HostNv *store, const HostNvData *data)
{
    if (data == NULL || !store->scanned || store->result == HOST_NV_PENDING ||
        store->generation == UINT32_MAX) {
        return false;
    }
    uint32_t generation = store->generation + 1u;
    memset(store->record, 0, sizeof(store->record));
    memcpy(store->record, record_magic, sizeof(record_magic));
    uint8_t *encoded = &store->record[GENERATION_OFFSET];
    encoded[0] = (uint8_t)(generation >> 24u);
    encoded[1] = (uint8_t)(generation >> 16u);
    encoded[2] = (uint8_t)(generation >> 8u);
    encoded[3] = (uint8_t)generation;
    memcpy(&store->record[COMMAND_OFFSET], data->command, sizeof(data->command));
    memcpy(&store->record[STATUS_OFFSET], data->status, sizeof(data->status));
    store->target_address = ((generation - 1u) % 2u) * HOST_MEM_SECTOR;
    LAB_VALUE("nv.erase_slot", store->target_address);
    if (!sign_record(store, &store->record[TAG_OFFSET]) ||
        !HostMemArea_Erase(&store->area, store->target_address, HOST_MEM_SECTOR)) {
        return false;
    }
    store->phase = HOST_NV_ERASING;
    store->result = HOST_NV_PENDING;
    return true;
}

static bool advance_phase(HostNv *store)
{
    switch (store->phase) {
    case HOST_NV_SCAN_FIRST:
        store->phase = HOST_NV_SCAN_SECOND;
        return inspect_record(store, 0) &&
               HostMemArea_Read(&store->area, HOST_MEM_SECTOR, store->record, sizeof(store->record));
    case HOST_NV_SCAN_SECOND:
        if (!inspect_record(store, HOST_MEM_SECTOR)) {
            return false;
        }
        if (store->generation != 0) {
            store->result = HOST_NV_OK;
        } else {
            store->result = store->corrupt_seen ? HOST_NV_CORRUPT : HOST_NV_EMPTY;
        }
        store->scanned = store->result != HOST_NV_CORRUPT;
        return true;
    case HOST_NV_ERASING:
        store->phase = HOST_NV_WRITING;
        LAB_TRACE("nv.write");
        return HostMemArea_Write(&store->area, store->target_address, store->record, sizeof(store->record));
    case HOST_NV_WRITING:
        store->phase = HOST_NV_VERIFYING;
        LAB_TRACE("nv.verify");
        return HostMemArea_Compare(&store->area, store->target_address, store->record, sizeof(store->record));
    case HOST_NV_VERIFYING:
        LAB_TRACE("nv.commit");
        store->generation = record_generation(store);
        store->latest = record_data(store);
        store->result = HOST_NV_OK;
        return true;
    }
    return false;
}

void HostNv_MainFunction(HostNv *store)
{
    if (store->result != HOST_NV_PENDING) {
        return;
    }
    HostMem_MainFunction(store->area.driver);
    HostMemResult result = HostMem_GetJobResult(store->area.driver);
    if (result != HOST_MEM_PENDING && (result != HOST_MEM_OK || !advance_phase(store))) {
        store->result = HOST_NV_FAILED;
        store->scanned = false;
    }
}

HostNvResult HostNv_GetResult(const HostNv *store)
{
    return store->result;
}

bool HostNv_GetData(const HostNv *store, HostNvData *data)
{
    if (store->result != HOST_NV_OK || data == NULL) {
        return false;
    }
    *data = store->latest;
    return true;
}

void HostNv_Clear(HostNv *store)
{
    HostCrypto_Clear(store, sizeof(*store));
}
