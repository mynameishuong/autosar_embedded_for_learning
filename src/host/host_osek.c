#include "host_osek.h"
#include "lab_trace.h"

static bool task_exists(const HostOs *os, uint8_t task)
{
    return os->started && task < os->count;
}

bool HostOs_Start(HostOs *os, const HostTaskConfig *config, size_t count, uint8_t autostart, void *context)
{
    LAB_VALUE("os.start", autostart);
    if (config == NULL || count > HOST_OS_TASKS || autostart >= count) {
        return false;
    }
    for (size_t index = 0; index < count; ++index) {
        if (config[index].entry == NULL) {
            return false;
        }
    }
    *os = (HostOs){.config = config, .context = context, .count = count,
                  .running = HOST_OS_NO_TASK, .last_task = HOST_OS_NO_TASK, .started = true};
    return HostOs_ActivateTask(os, autostart) == HOST_OS_OK && HostOs_Dispatch(os);
}

HostOsStatus HostOs_ActivateTask(HostOs *os, uint8_t task)
{
    LAB_VALUE("os.activate", task);
    if (!task_exists(os, task)) return HOST_OS_ID;
    HostTaskState *entry = &os->tasks[task];
    if (entry->state != HOST_OS_SUSPENDED) return HOST_OS_LIMIT;
    entry->events = 0;
    entry->wait_mask = 0;
    entry->state = HOST_OS_READY;
    return HOST_OS_OK;
}

HostOsStatus HostOs_SetEvent(HostOs *os, uint8_t task, uint32_t mask)
{
    LAB_VALUE("os.set_event", mask);
    if (!task_exists(os, task)) return HOST_OS_ID;
    HostTaskState *entry = &os->tasks[task];
    if (!os->config[task].extended || entry->state == HOST_OS_SUSPENDED || mask == 0) {
        return HOST_OS_STATE;
    }
    entry->events |= mask;
    if (entry->state == HOST_OS_WAITING && (entry->events & entry->wait_mask)) {
        LAB_VALUE("os.wake", task);
        entry->state = HOST_OS_READY;
    }
    return HOST_OS_OK;
}

HostOsStatus HostOs_WaitEvent(HostOs *os, uint32_t mask)
{
    if (!task_exists(os, os->running) || !os->config[os->running].extended || mask == 0) {
        return HOST_OS_CALLEVEL;
    }
    HostTaskState *entry = &os->tasks[os->running];
    LAB_VALUE("os.wait", mask);
    if (!(entry->events & mask)) {
        entry->wait_mask = mask;
        entry->state = HOST_OS_WAITING;
    }
    return HOST_OS_OK;
}

HostOsStatus HostOs_GetEvent(const HostOs *os, uint8_t task, uint32_t *mask)
{
    if (!task_exists(os, task)) return HOST_OS_ID;
    if (mask == NULL || !os->config[task].extended || os->tasks[task].state == HOST_OS_SUSPENDED) {
        return HOST_OS_STATE;
    }
    LAB_VALUE("os.get_event", task);
    *mask = os->tasks[task].events;
    return HOST_OS_OK;
}

HostOsStatus HostOs_ClearEvent(HostOs *os, uint32_t mask)
{
    if (!task_exists(os, os->running) || !os->config[os->running].extended) {
        return HOST_OS_CALLEVEL;
    }
    LAB_VALUE("os.clear", mask);
    os->tasks[os->running].events &= ~mask;
    return HOST_OS_OK;
}

HostOsStatus HostOs_TerminateTask(HostOs *os)
{
    if (!task_exists(os, os->running)) return HOST_OS_CALLEVEL;
    LAB_VALUE("os.terminate", os->running);
    os->tasks[os->running].state = HOST_OS_SUSPENDED;
    return HOST_OS_OK;
}

HostOsStatus HostOs_SetRelAlarm(HostOs *os, uint8_t alarm, uint8_t task,
                                uint32_t delay, uint32_t period, uint32_t event_mask)
{
    if (!task_exists(os, task) || alarm >= HOST_OS_ALARMS) return HOST_OS_ID;
    if (os->alarms[alarm].armed || delay == 0 || delay > UINT32_MAX - os->now_ms ||
        (event_mask != 0 && !os->config[task].extended)) {
        return HOST_OS_STATE;
    }
    LAB_VALUE("os.alarm_set", delay);
    os->alarms[alarm] = (HostAlarm){true, task, os->now_ms + delay, period, event_mask};
    return HOST_OS_OK;
}

static uint8_t highest_ready(const HostOs *os)
{
    uint8_t selected = HOST_OS_NO_TASK;
    for (uint8_t task = 0; task < os->count; ++task) {
        if (os->tasks[task].state == HOST_OS_READY &&
            (selected == HOST_OS_NO_TASK || os->config[task].priority > os->config[selected].priority)) {
            selected = task;
        }
    }
    return selected;
}

bool HostOs_Dispatch(HostOs *os)
{
    if (!os->started || os->running != HOST_OS_NO_TASK) return false;
    uint8_t task;
    while ((task = highest_ready(os)) != HOST_OS_NO_TASK) {
        os->running = task;
        os->last_task = task;
        os->tasks[task].state = HOST_OS_RUNNING;
        ++os->tasks[task].dispatches;
        LAB_VALUE("os.run", task);
        os->config[task].entry(os, os->context);
        os->running = HOST_OS_NO_TASK;
        if (os->tasks[task].state == HOST_OS_RUNNING) return false;
    }
    return true;
}

bool HostOs_Advance(HostOs *os, uint32_t target_ms)
{
    if (!os->started || target_ms < os->now_ms || target_ms - os->now_ms > 10000u) return false;
    while (os->now_ms < target_ms) {
        ++os->now_ms;
        for (uint8_t index = 0; index < HOST_OS_ALARMS; ++index) {
            HostAlarm *alarm = &os->alarms[index];
            if (!alarm->armed || alarm->deadline != os->now_ms) continue;
            LAB_VALUE("os.alarm_fire", index);
            if (alarm->period != 0 && alarm->period <= UINT32_MAX - alarm->deadline) {
                alarm->deadline += alarm->period;
            } else {
                alarm->armed = false;
            }
            const HostOsStatus status = alarm->event_mask
                ? HostOs_SetEvent(os, alarm->target, alarm->event_mask)
                : HostOs_ActivateTask(os, alarm->target);
            if (status != HOST_OS_OK) return false;
        }
        if (!HostOs_Dispatch(os)) return false;
    }
    return true;
}
