#ifndef HOST_OSEK_H
#define HOST_OSEK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_OS_TASKS 5u
#define HOST_OS_ALARMS 3u
#define HOST_OS_NO_TASK UINT8_MAX

typedef enum { HOST_OS_SUSPENDED, HOST_OS_READY, HOST_OS_RUNNING, HOST_OS_WAITING } HostOsState;
typedef enum { HOST_OS_OK, HOST_OS_ID, HOST_OS_LIMIT, HOST_OS_STATE, HOST_OS_CALLEVEL } HostOsStatus;
typedef struct HostOs HostOs;
typedef void (*HostTaskEntry)(HostOs *os, void *context);

typedef struct {
    const char *name;
    uint8_t priority;
    bool extended;
    HostTaskEntry entry;
} HostTaskConfig;

typedef struct {
    HostOsState state;
    uint32_t events;
    uint32_t wait_mask;
    unsigned dispatches;
} HostTaskState;

typedef struct {
    bool armed;
    uint8_t target;
    uint32_t deadline;
    uint32_t period;
    uint32_t event_mask;
} HostAlarm;

struct HostOs {
    const HostTaskConfig *config;
    void *context;
    size_t count;
    HostTaskState tasks[HOST_OS_TASKS];
    HostAlarm alarms[HOST_OS_ALARMS];
    uint32_t now_ms;
    uint8_t running;
    uint8_t last_task;
    bool started;
};

bool HostOs_Start(HostOs *os, const HostTaskConfig *config, size_t count, uint8_t autostart, void *context);
HostOsStatus HostOs_ActivateTask(HostOs *os, uint8_t task);
HostOsStatus HostOs_SetEvent(HostOs *os, uint8_t task, uint32_t mask);
HostOsStatus HostOs_GetEvent(const HostOs *os, uint8_t task, uint32_t *mask);
HostOsStatus HostOs_WaitEvent(HostOs *os, uint32_t mask);
HostOsStatus HostOs_ClearEvent(HostOs *os, uint32_t mask);
HostOsStatus HostOs_TerminateTask(HostOs *os);
HostOsStatus HostOs_SetRelAlarm(HostOs *os, uint8_t alarm, uint8_t task,
                                uint32_t delay, uint32_t period, uint32_t event_mask);
bool HostOs_Dispatch(HostOs *os);
bool HostOs_Advance(HostOs *os, uint32_t target_ms);

#endif
