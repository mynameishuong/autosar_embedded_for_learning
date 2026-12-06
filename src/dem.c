#include "internal.h"

void Dem_SetInputTimeout(AutosarEcu *ecu, bool active)
{
    LAB_VALUE("dem.status", active);
    if (active && !ecu->dem.timeout_active && ecu->dem.timeout_occurrences < UINT8_MAX) {
        LAB_VALUE("dem.count", ecu->dem.timeout_occurrences + 1u);
        ++ecu->dem.timeout_occurrences;
    }
    ecu->dem.timeout_active = active;
}
