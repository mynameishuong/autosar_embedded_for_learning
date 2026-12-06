#ifndef BOOT_MODEL_H
#define BOOT_MODEL_H

#include "host_crypto.h"

#include <stdbool.h>
#include <stdint.h>

#define BOOT_FLASH_BASE UINT32_C(0x08000000)
#define BOOT_FLASH_SIZE UINT32_C(0x00080000)
#define BOOT_CODE_SIZE UINT32_C(0x00010000)
#define BOOT_META_SIZE UINT32_C(0x00002000)
#define BOOT_META_BASE (BOOT_FLASH_BASE + BOOT_CODE_SIZE)
#define BOOT_SLOT_A (BOOT_META_BASE + BOOT_META_SIZE)
#define BOOT_SLOT_SIZE UINT32_C(0x00030000)
#define BOOT_SLOT_B (BOOT_SLOT_A + BOOT_SLOT_SIZE)
#define BOOT_SRAM_BASE UINT32_C(0x20000000)
#define BOOT_SRAM_TOP UINT32_C(0x20020000)
#define BOOT_DATA_SIZE UINT32_C(0x800)
#define BOOT_BSS_SIZE UINT32_C(0x1800)
#define BOOT_NOINIT_SIZE UINT32_C(0x100)
#define BOOT_STACK_SIZE UINT32_C(0x4000)
#define BOOT_IMAGE_BYTES 32u
#define BOOT_TRIAL_LIMIT 2u

typedef enum { BOOT_NONE, BOOT_A, BOOT_B } BootSlot;
typedef enum { BOOT_SELECTED, BOOT_FALLBACK, BOOT_ROLLBACK, BOOT_MAINTENANCE, BOOT_RECOVERY } BootReason;

typedef struct {
    uint32_t base;
    uint32_t version;
    uint8_t payload[BOOT_IMAGE_BYTES];
    uint8_t tag[HOST_CRYPTO_DIGEST_SIZE];
} BootImage;

typedef struct {
    BootImage slots[2];
    bool confirmed[2];
    uint8_t attempts[2];
} BootStore;

typedef struct {
    BootSlot slot;
    BootReason reason;
    bool valid_a;
    bool valid_b;
} BootDecision;

typedef struct {
    uint32_t vtor;
    uint32_t msp;
    uint32_t reset_vector;
} BootHandoff;

typedef struct {
    uint32_t data_word;
    uint32_t bss_word;
    uint32_t noinit_word;
} BootRam;

bool Boot_PrepareFixture(BootStore *store);
bool Boot_CheckImage(const BootImage *image, uint32_t slot_base);
BootDecision Boot_Select(const BootStore *store, bool maintenance);
bool Boot_PrepareHandoff(BootStore *store, BootDecision decision, BootHandoff *handoff);
void Boot_InitRam(BootRam *ram, uint32_t init_word);
bool Boot_Confirm(BootStore *store, BootSlot running, bool healthy);

#endif
