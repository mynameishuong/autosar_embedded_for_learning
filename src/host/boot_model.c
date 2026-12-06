#include "boot_model.h"
#include "host_csm.h"
#include "lab_trace.h"

#include <string.h>

/* Test fixture key for the PC demo. A production trust anchor is provisioned separately. */
static const uint8_t fixture_key[HOST_CRYPTO_DIGEST_SIZE] = {0x42, 0x6f, 0x6f, 0x74, 0x01};

static void write_word(uint8_t *to, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        to[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint32_t read_word(const uint8_t *from)
{
    return (uint32_t)from[0] | ((uint32_t)from[1] << 8u) |
           ((uint32_t)from[2] << 16u) | ((uint32_t)from[3] << 24u);
}

static bool sign_image(const BootImage *image, uint8_t *tag)
{
    uint8_t message[8u + BOOT_IMAGE_BYTES];
    write_word(message, image->base);
    write_word(message + 4, image->version);
    memcpy(message + 8, image->payload, sizeof(image->payload));
    const HostCryptoJob job = {.input = message, .input_length = sizeof(message),
        .key = fixture_key, .key_length = sizeof(fixture_key),
        .output = tag, .output_capacity = HOST_CRYPTO_DIGEST_SIZE};
    LAB_TRACE("boot.mac");
    return HostCsm_ProcessJob(HOST_CSM_RECORD_MAC, &job) == HOST_CRYPTO_OK;
}

bool Boot_PrepareFixture(BootStore *store)
{
    *store = (BootStore){.confirmed = {true, false}};
    for (unsigned index = 0; index < 2; ++index) {
        BootImage *image = &store->slots[index];
        image->base = index == 0 ? BOOT_SLOT_A : BOOT_SLOT_B;
        image->version = index + 1u;
        write_word(image->payload, BOOT_SRAM_TOP);
        write_word(image->payload + 4, image->base + 9u);
        image->payload[8] = (uint8_t)image->version;
        if (!sign_image(image, image->tag)) {
            return false;
        }
    }
    return true;
}

bool Boot_CheckImage(const BootImage *image, uint32_t slot_base)
{
    LAB_VALUE("boot.slot", slot_base);
    if (image->base != slot_base || image->version == 0 ||
        (slot_base != BOOT_SLOT_A && slot_base != BOOT_SLOT_B)) {
        return false;
    }
    const uint32_t stack = read_word(image->payload);
    const uint32_t reset = read_word(image->payload + 4);
    LAB_VALUE("boot.vector", reset);
    if (stack <= BOOT_SRAM_TOP - BOOT_STACK_SIZE || stack > BOOT_SRAM_TOP || stack % 8u != 0 ||
        (reset & 1u) == 0 || reset - 1u < slot_base + 8u ||
        reset - 1u >= slot_base + sizeof(image->payload)) {
        return false;
    }
    uint8_t computed[HOST_CRYPTO_DIGEST_SIZE];
    if (!sign_image(image, computed)) {
        return false;
    }
    volatile uint8_t difference = 0;
    for (size_t index = 0; index < sizeof(computed); ++index) {
        difference = (uint8_t)(difference | (computed[index] ^ image->tag[index]));
    }
    LAB_VALUE("boot.verify", difference == 0);
    return difference == 0;
}

BootDecision Boot_Select(const BootStore *store, bool maintenance)
{
    if (maintenance) {
        LAB_TRACE("boot.maintenance");
        return (BootDecision){.reason = BOOT_MAINTENANCE};
    }
    const bool valid_a = Boot_CheckImage(&store->slots[0], BOOT_SLOT_A);
    const bool valid_b = Boot_CheckImage(&store->slots[1], BOOT_SLOT_B);
    const bool exhausted = !store->confirmed[1] && store->attempts[1] >= BOOT_TRIAL_LIMIT;
    LAB_VALUE("boot.attempts", store->attempts[1]);
    if (valid_b && !exhausted &&
        (!valid_a || store->slots[1].version >= store->slots[0].version)) {
        LAB_TRACE("boot.choose_b");
        return (BootDecision){BOOT_B, BOOT_SELECTED, valid_a, valid_b};
    }
    if (valid_a && store->confirmed[0]) {
        LAB_TRACE("boot.choose_a");
        return (BootDecision){BOOT_A, exhausted && valid_b ? BOOT_ROLLBACK : BOOT_FALLBACK, valid_a, valid_b};
    }
    LAB_TRACE("boot.recovery");
    return (BootDecision){BOOT_NONE, BOOT_RECOVERY, valid_a, valid_b};
}

bool Boot_PrepareHandoff(BootStore *store, BootDecision decision, BootHandoff *handoff)
{
    LAB_VALUE("boot.handoff", decision.slot);
    if ((decision.slot != BOOT_A && decision.slot != BOOT_B) || handoff == NULL) {
        return false;
    }
    const size_t index = (size_t)decision.slot - 1u;
    if ((index == 0 && !decision.valid_a) || (index == 1 && !decision.valid_b) ||
        (!store->confirmed[index] && store->attempts[index] >= BOOT_TRIAL_LIMIT)) {
        return false;
    }
    const BootImage *image = &store->slots[index];
    if (!store->confirmed[index]) {
        LAB_VALUE("boot.trial", store->attempts[index] + 1u);
        ++store->attempts[index];
    }
    /* Host model records a Cortex-M handoff. A target would also quiesce IRQ/DMA and jump. */
    LAB_VALUE("boot.vtor", image->base);
    handoff->vtor = image->base;
    LAB_VALUE("boot.msp", read_word(image->payload));
    handoff->msp = read_word(image->payload);
    LAB_VALUE("boot.reset_vector", read_word(image->payload + 4));
    handoff->reset_vector = read_word(image->payload + 4);
    return true;
}

void Boot_InitRam(BootRam *ram, uint32_t init_word)
{
    LAB_TRACE("boot.copy_data");
    ram->data_word = init_word;
    LAB_TRACE("boot.zero_bss");
    ram->bss_word = 0;
    /* .noinit is excluded from startup copy/zero tables. */
}

bool Boot_Confirm(BootStore *store, BootSlot running, bool healthy)
{
    if (!healthy || (running != BOOT_A && running != BOOT_B)) {
        return false;
    }
    size_t index = (size_t)running - 1u;
    LAB_VALUE("boot.confirm", running);
    store->confirmed[index] = true;
    store->attempts[index] = 0;
    return true;
}
