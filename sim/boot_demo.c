#include "autosar.h"
#include "boot_model.h"
#include "host_osek.h"
#include "lab_trace.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { INIT, RX, COM, DIAG, HEALTH };
enum { RX_EVENT = 1 };

typedef enum { TRIAL, FALLBACK, ROLLBACK, MAINTENANCE, RECOVERY } BootMode;

typedef struct {
    BootStore store;
    BootDecision decision;
    BootHandoff handoff;
    BootRam boot_ram, app_ram;
    HostOs os;
    AutosarEcu ecu;
    AutosarFrame rx, diag, last_tx;
    bool ecu_ready;
    bool ok;
} Demo;

static const char *const slot_names[] = {"-", "A", "B"};
static const char *const reasons[] = {"selected", "fallback", "rollback", "maintenance", "recovery"};

static void receive_tx(void *context, const AutosarFrame *frame)
{
    Demo *demo = context;
    demo->last_tx = *frame;
}

static void init_task(HostOs *os, void *context)
{
    Demo *demo = context;
    LAB_TRACE("app.init");
    Autosar_Init(&demo->ecu, os->now_ms, receive_tx, demo);
    demo->ecu_ready = true;
    demo->ok = HostOs_ActivateTask(os, RX) == HOST_OS_OK &&
               HostOs_SetRelAlarm(os, 0, COM, 100, 100, 0) == HOST_OS_OK &&
               HostOs_SetRelAlarm(os, 1, HEALTH, 100, 0, 0) == HOST_OS_OK;
    (void)HostOs_TerminateTask(os);
}

static void rx_task(HostOs *os, void *context)
{
    Demo *demo = context;
    uint32_t events = 0;
    if (HostOs_GetEvent(os, RX, &events) != HOST_OS_OK) {
        demo->ok = false;
        (void)HostOs_TerminateTask(os);
        return;
    }
    if (events & RX_EVENT) {
        (void)HostOs_ClearEvent(os, RX_EVENT);
        LAB_TRACE("app.rx_task");
        demo->ok = Autosar_Receive(&demo->ecu, os->now_ms, &demo->rx);
    }
    (void)HostOs_WaitEvent(os, RX_EVENT);
}

static void com_task(HostOs *os, void *context)
{
    Demo *demo = context;
    LAB_VALUE("app.com_task", os->now_ms);
    Autosar_Tick(&demo->ecu, os->now_ms);
    (void)HostOs_TerminateTask(os);
}

static void diag_task(HostOs *os, void *context)
{
    Demo *demo = context;
    LAB_VALUE("app.diag_task", os->now_ms);
    demo->ok = Autosar_Receive(&demo->ecu, os->now_ms, &demo->diag);
    (void)HostOs_TerminateTask(os);
}

static void health_task(HostOs *os, void *context)
{
    Demo *demo = context;
    const bool healthy = demo->ok && demo->ecu_ready && demo->ecu.com.has_input &&
                         demo->last_tx.id == AUTOSAR_CAN_STATUS_ID;
    LAB_VALUE("app.health", healthy);
    demo->ok = Boot_Confirm(&demo->store, demo->decision.slot, healthy);
    (void)HostOs_TerminateTask(os);
}

static const HostTaskConfig task_config[] = {
    [INIT] = {"InitTask", 5, false, init_task},
    [RX] = {"RxTask", 4, true, rx_task},
    [COM] = {"ComTask", 3, false, com_task},
    [DIAG] = {"DiagTask", 2, false, diag_task},
    [HEALTH] = {"HealthTask", 1, false, health_task},
};

static bool stage(bool stepped)
{
    if (stepped && getchar() != '\n') return false;
#ifdef AUTOSAR_LAB_TRACE
    LabTrace_Reset();
#endif
    return true;
}

static void emit(const char *label, const Demo *demo)
{
    printf("{\"stage\":\"%s\",\"ms\":%" PRIu32 ",\"slot\":\"%s\",\"reason\":\"%s\"",
           label, demo->os.now_ms, slot_names[demo->decision.slot], reasons[demo->decision.reason]);
    printf(",\"validA\":%s,\"validB\":%s,\"confirmedB\":%s,\"attemptsB\":%u",
           demo->decision.valid_a ? "true" : "false", demo->decision.valid_b ? "true" : "false",
           demo->store.confirmed[1] ? "true" : "false", (unsigned)demo->store.attempts[1]);
    printf(",\"vtor\":%" PRIu32 ",\"msp\":%" PRIu32 ",\"resetVector\":%" PRIu32,
           demo->handoff.vtor, demo->handoff.msp, demo->handoff.reset_vector);
    printf(",\"bootRam\":[%" PRIu32 ",%" PRIu32 ",%" PRIu32 "],\"appRam\":[%" PRIu32 ",%" PRIu32 ",%" PRIu32 "]",
           demo->boot_ram.data_word, demo->boot_ram.bss_word, demo->boot_ram.noinit_word,
           demo->app_ram.data_word, demo->app_ram.bss_word, demo->app_ram.noinit_word);
    printf(",\"osStarted\":%s,\"duty\":%u,\"signal\":%u,\"tasks\":[",
           demo->os.started ? "true" : "false",
           (unsigned)demo->ecu.rte.duty_percent, (unsigned)demo->ecu.rte.input_status);
    for (size_t index = 0; index < demo->os.count; ++index) {
        const HostTaskConfig *config = &task_config[index];
        const HostTaskState *task = &demo->os.tasks[index];
        printf("%s{\"name\":\"%s\",\"priority\":%u,\"extended\":%s,\"state\":%u,\"runs\":%u,\"events\":%" PRIu32 "}",
               index ? "," : "", config->name, (unsigned)config->priority, config->extended ? "true" : "false",
               (unsigned)task->state, task->dispatches, task->events);
    }
    printf("],\"alarms\":[");
    if (demo->os.started) {
        for (size_t index = 0; index < 2; ++index) {
            const HostAlarm *alarm = &demo->os.alarms[index];
            printf("%s{\"id\":%u,\"task\":\"%s\",\"armed\":%s,\"due\":%" PRIu32 ",\"cycle\":%" PRIu32 "}",
                   index ? "," : "", (unsigned)index, task_config[alarm->target].name,
                   alarm->armed ? "true" : "false", alarm->deadline, alarm->period);
        }
    }
    printf("],\"lastTx\":");
    if (demo->last_tx.dlc != 0) {
        printf("{\"id\":\"%03X\",\"data\":\"", (unsigned)demo->last_tx.id);
        for (uint8_t index = 0; index < demo->last_tx.dlc; ++index) printf("%02X", (unsigned)demo->last_tx.data[index]);
        printf("\"}");
    } else {
        printf("null");
    }
    puts("}");
    (void)fflush(stdout);
}

static bool send_did(Demo *demo, uint8_t low_byte)
{
    demo->diag = (AutosarFrame){AUTOSAR_CAN_DIAG_REQUEST_ID, 4u, {3u, 0x22u, 0xf2u, low_byte}};
    LAB_VALUE("app.diag_irq", low_byte);
    return HostOs_ActivateTask(&demo->os, DIAG) == HOST_OS_OK && HostOs_Dispatch(&demo->os) && demo->ok;
}

static bool application(Demo *demo, bool stepped)
{
    if (!stage(stepped)) return false;
    LAB_TRACE("app.reset_handler");
    Boot_InitRam(&demo->app_ram, 0xCAFEu);
    emit("app_crt", demo);

    if (!stage(stepped) || !HostOs_Start(&demo->os, task_config, HOST_OS_TASKS, INIT, demo) || !demo->ok) {
        return false;
    }
    emit("start_os", demo);

    if (!stage(stepped) || !HostOs_Advance(&demo->os, 20)) return false;
    demo->rx = (AutosarFrame){AUTOSAR_CAN_INPUT_ID, 2u, {70u, 1u}};
    LAB_TRACE("app.can_irq");
    if (HostOs_SetEvent(&demo->os, RX, RX_EVENT) != HOST_OS_OK || !HostOs_Dispatch(&demo->os) || !demo->ok) {
        return false;
    }
    emit("rx20", demo);

    if (!stage(stepped) || !HostOs_Advance(&demo->os, 100) || !demo->ok) return false;
    emit("cycle100", demo);
    if (!stage(stepped) || !HostOs_Advance(&demo->os, 110) || !send_did(demo, 0)) return false;
    emit("diag110", demo);
    if (!stage(stepped) || !HostOs_Advance(&demo->os, 200)) return false;
    emit("cycle200", demo);
    if (!stage(stepped) || !HostOs_Advance(&demo->os, 300)) return false;
    emit("cycle300", demo);
    if (!stage(stepped) || !HostOs_Advance(&demo->os, 320) || !send_did(demo, 1)) return false;
    emit("diag320", demo);
    if (!stage(stepped) || !HostOs_Advance(&demo->os, 400)) return false;
    emit("cycle400", demo);
    return true;
}

static bool unconfirmed_attempt(Demo *demo, bool stepped, const char *attempt, const char *reset)
{
    if (!stage(stepped)) return false;
    demo->decision = Boot_Select(&demo->store, false);
    if (demo->decision.slot != BOOT_B || !Boot_PrepareHandoff(&demo->store, demo->decision, &demo->handoff)) {
        return false;
    }
    emit(attempt, demo);
    if (!stage(stepped)) return false;
    LAB_TRACE("boot.watchdog");
    demo->decision = (BootDecision){0};
    demo->handoff = (BootHandoff){0};
    Boot_InitRam(&demo->boot_ram, 0xB001u);
    emit(reset, demo);
    return true;
}

static bool run(BootMode mode, bool stepped)
{
    Demo demo = {.boot_ram = {0, UINT32_MAX, 1}, .app_ram = {0, UINT32_MAX, 1}};
    if (!Boot_PrepareFixture(&demo.store)) return false;
    if (mode == FALLBACK || mode == RECOVERY) demo.store.slots[1].payload[16] ^= 1u;
    if (mode == RECOVERY) demo.store.slots[0].payload[16] ^= 1u;
#ifdef AUTOSAR_LAB_TRACE
    LabTrace_SetWalking(stepped);
#endif
    if (!stage(stepped)) return false;
    LAB_TRACE("boot.power_on");
    emit("power", &demo);
    if (!stage(stepped)) return false;
    Boot_InitRam(&demo.boot_ram, 0xB001u);
    emit("boot_crt", &demo);
    if (mode == ROLLBACK &&
        (!unconfirmed_attempt(&demo, stepped, "attempt1", "watchdog1") ||
         !unconfirmed_attempt(&demo, stepped, "attempt2", "watchdog2"))) {
        return false;
    }
    if (!stage(stepped)) return false;
    demo.decision = Boot_Select(&demo.store, mode == MAINTENANCE);
    emit("select", &demo);
    if (!stage(stepped)) return false;
    if (demo.decision.slot == BOOT_NONE) {
        LAB_TRACE("boot.stay");
        emit("recovery", &demo);
        return true;
    }
    if (!Boot_PrepareHandoff(&demo.store, demo.decision, &demo.handoff)) return false;
    emit("handoff", &demo);
    return application(&demo, stepped);
}

static void print_layout(void)
{
    struct Region { const char *name, *kind; uint32_t address, length; };
    const uint32_t reserve = BOOT_SLOT_B + BOOT_SLOT_SIZE;
    const struct Region regions[] = {
        {"Bootloader", "flash", BOOT_FLASH_BASE, BOOT_CODE_SIZE},
        {"Boot metadata", "flash", BOOT_META_BASE, BOOT_META_SIZE},
        {"Application slot A", "flash", BOOT_SLOT_A, BOOT_SLOT_SIZE},
        {"Application slot B", "flash", BOOT_SLOT_B, BOOT_SLOT_SIZE},
        {"Flash reserve", "flash", reserve, BOOT_FLASH_BASE + BOOT_FLASH_SIZE - reserve},
        {".data", "ram", BOOT_SRAM_BASE, BOOT_DATA_SIZE},
        {".bss", "ram", BOOT_SRAM_BASE + BOOT_DATA_SIZE, BOOT_BSS_SIZE},
        {".noinit", "ram", BOOT_SRAM_BASE + BOOT_DATA_SIZE + BOOT_BSS_SIZE, BOOT_NOINIT_SIZE},
        {"MSP / OS stacks", "ram", BOOT_SRAM_TOP - BOOT_STACK_SIZE, BOOT_STACK_SIZE},
    };
    putchar('[');
    for (size_t index = 0; index < sizeof(regions) / sizeof(regions[0]); ++index) {
        const struct Region *r = &regions[index];
        printf("%s{\"name\":\"%s\",\"kind\":\"%s\",\"address\":%" PRIu32 ",\"length\":%" PRIu32 "}",
               index ? "," : "", r->name, r->kind, r->address, r->length);
    }
    puts("]");
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--layout") == 0) {
        print_layout();
        return 0;
    }
    const char *mode_names[] = {"trial", "fallback", "rollback", "maintenance", "recovery"};
    const bool stepped = argc > 1 && strcmp(argv[1], "--walk") == 0;
    const int first = stepped ? 2 : 1;
    const char *requested = argc == first ? "trial" : argv[first];
    if (argc > first + 1) return 2;
    for (unsigned index = 0; index < sizeof(mode_names) / sizeof(mode_names[0]); ++index) {
        if (strcmp(requested, mode_names[index]) == 0) {
            return run((BootMode)index, stepped) ? 0 : 1;
        }
    }
    return 2;
}
