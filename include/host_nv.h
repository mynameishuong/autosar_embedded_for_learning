#ifndef HOST_NV_H
#define HOST_NV_H

#include "host_crypto.h"
#include "host_mem.h"

typedef struct {
    uint8_t command[2];
    uint8_t status[2];
} HostNvData;

typedef enum {
    HOST_NV_IDLE,
    HOST_NV_PENDING,
    HOST_NV_OK,
    HOST_NV_EMPTY,
    HOST_NV_CORRUPT,
    HOST_NV_FAILED
} HostNvResult;

typedef enum {
    HOST_NV_SCAN_FIRST,
    HOST_NV_SCAN_SECOND,
    HOST_NV_ERASING,
    HOST_NV_WRITING,
    HOST_NV_VERIFYING
} HostNvPhase;

typedef struct {
    HostMemArea area;
    uint8_t key[HOST_CRYPTO_DIGEST_SIZE];
    uint8_t record[HOST_MEM_SECTOR];
    HostNvData latest;
    uint32_t generation;
    size_t target_address;
    HostNvPhase phase;
    HostNvResult result;
    bool scanned;
    bool corrupt_seen;
} HostNv;

/* Own the bound memory driver's job slot until this operation completes. */
void HostNv_Init(HostNv *store, HostMem *memory, const uint8_t key[HOST_CRYPTO_DIGEST_SIZE]);
bool HostNv_Load(HostNv *store);
bool HostNv_Save(HostNv *store, const HostNvData *data);
void HostNv_MainFunction(HostNv *store);
HostNvResult HostNv_GetResult(const HostNv *store);
bool HostNv_GetData(const HostNv *store, HostNvData *data);
/* Finish the operation or reset its HostMem instance before clearing the store. */
void HostNv_Clear(HostNv *store);

#endif
