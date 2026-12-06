#ifndef AUTOSAR_LAB_TRACE_H
#define AUTOSAR_LAB_TRACE_H

#ifdef AUTOSAR_LAB_TRACE
#include <stdbool.h>
#include <stdint.h>

void LabTrace_Reset(void);
void LabTrace_SetWalking(bool enabled);
void LabTrace_Record(const char *file, unsigned line, const char *function,
                     const char *operation, bool has_value, int64_t value);
void LabTrace_PrintJson(void);

/* The marker describes the next source statement. Keep operation IDs ASCII. */
#define LAB_TRACE(operation) \
    LabTrace_Record(__FILE__, __LINE__ + 1u, __func__, (operation), false, 0)
#define LAB_VALUE(operation, value) \
    LabTrace_Record(__FILE__, __LINE__ + 1u, __func__, (operation), true, (int64_t)(value))
#else
#define LAB_TRACE(operation) ((void)0)
#define LAB_VALUE(operation, value) ((void)0)
#endif

#endif
