#include "lab_trace.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const char *file;
    unsigned line;
    const char *function;
    const char *operation;
    bool has_value;
    int64_t value;
    unsigned count;
} LabEntry;

/* Each lab process owns one ECU session and runs a single simulation thread. */
static LabEntry entries[120];
static size_t used;
static bool walking;

static void print_entry(const LabEntry *entry);

void LabTrace_SetWalking(bool enabled)
{
    walking = enabled;
}

void LabTrace_Reset(void)
{
    used = 0;
}

void LabTrace_Record(const char *file, unsigned line, const char *function,
                     const char *operation, bool has_value, int64_t value)
{
    if (walking) {
        const LabEntry entry = {file, line, function, operation, has_value, value, 1};
        printf("@CALL ");
        print_entry(&entry);
        putchar('\n');
        /* Resume only after the lab has displayed this source checkpoint. */
        if (fflush(stdout) == EOF || getchar() != '\n') {
            exit(EXIT_FAILURE);
        }
        return;
    }
    if (used != 0) {
        LabEntry *previous = &entries[used - 1];
        if (previous->file == file && previous->line == line && previous->value == value) {
            ++previous->count;
            return;
        }
    }
    if (used < sizeof(entries) / sizeof(entries[0])) {
        entries[used++] = (LabEntry){file, line, function, operation, has_value, value, 1};
    }
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (; *path != '\0'; ++path) {
        if (*path == '/' || *path == '\\') {
            name = path + 1;
        }
    }
    return name;
}

static void print_entry(const LabEntry *item)
{
    printf("{\"file\":\"%s\",\"line\":%u,\"function\":\"%s\",\"op\":\"%s\",\"repeat\":%u",
           base_name(item->file), item->line, item->function, item->operation, item->count);
    if (item->has_value) {
        printf(",\"value\":%" PRId64, item->value);
    }
    putchar('}');
}

void LabTrace_PrintJson(void)
{
    putchar('[');
    for (size_t index = 0; index < used; ++index) {
        if (index != 0) putchar(',');
        print_entry(&entries[index]);
    }
    putchar(']');
}
