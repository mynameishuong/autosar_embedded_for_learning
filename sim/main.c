#include "autosar.h"
#include "lab_trace.h"

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t now_ms;
    bool inspect;
    bool emitted;
    bool walk;
    const AutosarFrame *input;
} TraceClock;

static void print_hex_payload(const AutosarFrame *frame)
{
    for (uint8_t index = 0; index < frame->dlc; ++index) {
        printf("%02X", (unsigned)frame->data[index]);
    }
}

static void print_frame(uint32_t now_ms, const char *direction,
                        const AutosarFrame *frame)
{
    printf("%" PRIu32 " %s %03X", now_ms, direction, (unsigned)frame->id);
    if (frame->dlc == 0u) {
        printf(" -");
    } else {
        putchar(' ');
        print_hex_payload(frame);
    }
    putchar('\n');
}

static void print_json_frame(const AutosarFrame *frame)
{
    printf("{\"id\":\"%03X\",\"data\":\"", (unsigned)frame->id);
    print_hex_payload(frame);
    printf("\"}");
}

static void log_transmit(void *user, const AutosarFrame *frame)
{
    TraceClock *clock = user;
    if (clock->walk) {
        printf("@TX ");
        print_json_frame(frame);
        putchar('\n');
    } else if (clock->inspect) {
        if (clock->emitted) {
            putchar(',');
        }
        print_json_frame(frame);
        clock->emitted = true;
    } else {
        print_frame(clock->now_ms, "TX", frame);
    }
}

static void print_event_header(const TraceClock *clock)
{
    printf("{\"ms\":%" PRIu32 ",\"input\":", clock->now_ms);
    if (clock->input == NULL) {
        printf("null");
    } else {
        print_json_frame(clock->input);
    }
    printf(",\"tx\":[");
}

static void inspect_begin(TraceClock *clock, const AutosarFrame *input)
{
#ifdef AUTOSAR_LAB_TRACE
    LabTrace_Reset();
#endif
    clock->emitted = false;
    clock->input = input;
    if (!clock->walk) {
        print_event_header(clock);
    }
}

static void inspect_end(const TraceClock *clock, const AutosarEcu *ecu, const char *accepted)
{
    if (clock->walk) {
        print_event_header(clock);
    }
    printf("],\"accepted\":%s,\"duty\":%u,\"state\":%u,\"timeoutCount\":%u,\"temperature\":",
           accepted, (unsigned)ecu->rte.duty_percent, (unsigned)ecu->rte.input_status,
           (unsigned)ecu->dem.timeout_occurrences);
    if (ecu->com.has_input) {
        printf("%d,\"enabled\":%s,\"lastInputMs\":%" PRIu32,
               (int)ecu->com.temperature_c, ecu->com.fan_enabled ? "true" : "false",
               ecu->com.last_input_ms);
    } else {
        printf("null,\"enabled\":null,\"lastInputMs\":null");
    }
#ifdef AUTOSAR_LAB_TRACE
    printf(",\"calls\":");
    LabTrace_PrintJson();
#endif
    printf("}\n");
}

static bool parse_number(const char *token, int base, uint32_t max, uint32_t *value)
{
    if (token == NULL || *token == '\0' || *token == '+' || *token == '-') {
        return false;
    }

    char *end;
    errno = 0;
    unsigned long parsed = strtoul(token, &end, base);
    if (errno == ERANGE || *end != '\0' || parsed > max) {
        return false;
    }
    *value = (uint32_t)parsed;
    return true;
}

static int hex_nibble(char digit)
{
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }
    if (digit >= 'A' && digit <= 'F') {
        return digit - 'A' + 10;
    }
    if (digit >= 'a' && digit <= 'f') {
        return digit - 'a' + 10;
    }
    return -1;
}

static bool parse_frame(const char *id, const char *payload, AutosarFrame *frame)
{
    uint32_t numeric_id;
    if (!parse_number(id, 16, 0x7ffu, &numeric_id) || payload == NULL) {
        return false;
    }
    frame->id = (uint16_t)numeric_id;
    if (strcmp(payload, "-") == 0) {
        return true;
    }

    size_t length = strlen(payload);
    if (length > 2u * sizeof(frame->data) || length % 2u != 0u) {
        return false;
    }
    frame->dlc = (uint8_t)(length / 2u);
    for (uint8_t index = 0; index < frame->dlc; ++index) {
        int high = hex_nibble(payload[2u * index]);
        int low = hex_nibble(payload[2u * index + 1u]);
        if (high < 0 || low < 0) {
            return false;
        }
        frame->data[index] = (uint8_t)(16 * high + low);
    }
    return true;
}

static bool handle_line(AutosarEcu *ecu, TraceClock *clock, char *line)
{
    const char *whitespace = " \t\r\n\v\f";
    char *comment = strchr(line, '#');
    if (comment != NULL) {
        *comment = '\0';
    }
    const char *timestamp = strtok(line, whitespace);
    if (timestamp == NULL) {
        return true;
    }

    const char *action = strtok(NULL, whitespace);
    uint32_t now_ms;
    if (!parse_number(timestamp, 10, UINT32_MAX, &now_ms) ||
        now_ms < clock->now_ms || action == NULL) {
        return false;
    }

    if (strcmp(action, "tick") == 0 && strtok(NULL, whitespace) == NULL) {
        clock->now_ms = now_ms;
        if (clock->inspect) {
            inspect_begin(clock, NULL);
        }
        Autosar_Tick(ecu, now_ms);
        if (clock->inspect) {
            inspect_end(clock, ecu, "null");
        }
        return true;
    }

    if (strcmp(action, "rx") == 0) {
        const char *id = strtok(NULL, whitespace);
        const char *payload = strtok(NULL, whitespace);
        AutosarFrame frame = {0};
        if (!parse_frame(id, payload, &frame) || strtok(NULL, whitespace) != NULL) {
            return false;
        }
        clock->now_ms = now_ms;
        if (clock->inspect) {
            inspect_begin(clock, &frame);
        }
        const bool accepted = Autosar_Receive(ecu, now_ms, &frame);
        if (clock->inspect) {
            inspect_end(clock, ecu, accepted ? "true" : "false");
        } else if (!accepted) {
            print_frame(now_ms, "RX_REJECT", &frame);
        }
        return true;
    }
    return false;
}

static int run_trace(FILE *input, bool inspect, bool walk)
{
    TraceClock clock = {.inspect = inspect, .walk = walk};
    AutosarEcu ecu;
    Autosar_Init(&ecu, 0u, log_transmit, &clock);
#ifdef AUTOSAR_LAB_TRACE
    LabTrace_SetWalking(walk);
#endif

    char line[256];
    unsigned long line_number = 0;
    while (fgets(line, sizeof(line), input) != NULL) {
        ++line_number;
        if ((strchr(line, '\n') == NULL && !feof(input)) ||
            !handle_line(&ecu, &clock, line)) {
            fprintf(stderr, "Invalid trace at line %lu. Use '<ms> tick' or "
                            "'<ms> rx <hex CAN ID> <hex payload or ->'.\n",
                    line_number);
            return 2;
        }
        if (inspect && fflush(stdout) == EOF) {
            fprintf(stderr, "Could not write the inspected event.\n");
            return 2;
        }
    }

    if (ferror(input) || fflush(stdout) == EOF) {
        fprintf(stderr, "Could not read or write the trace.\n");
        return 2;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--inspect") == 0) {
        return run_trace(stdin, true, false);
    }
#ifdef AUTOSAR_LAB_TRACE
    if (argc == 2 && strcmp(argv[1], "--walk") == 0) {
        return run_trace(stdin, true, true);
    }
#endif
    if (argc > 2) {
        fprintf(stderr, "Usage: autosar_sim [path-to-trace | - | --inspect]\n");
        return 2;
    }
    if (argc == 1 || strcmp(argv[1], "-") == 0) {
        return run_trace(stdin, false, false);
    }

    FILE *input = fopen(argv[1], "r");
    if (input == NULL) {
        perror(argv[1]);
        return 2;
    }
    int result = run_trace(input, false, false);
    fclose(input);
    return result;
}
