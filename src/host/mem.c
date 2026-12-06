#include "host_mem.h"
#include "lab_trace.h"

#include <string.h>

void HostMem_Format(HostMemImage *image)
{
    LAB_VALUE("mem.format", sizeof(image->bytes));
    memset(image->bytes, 0xff, sizeof(image->bytes));
}

void HostMem_Init(HostMem *memory, HostMemImage *image)
{
    LAB_TRACE("mem.rebind");
    *memory = (HostMem){.image = image};
}

void HostMem_InitEeprom(HostMem *memory, HostMemImage *image)
{
    HostMem_Init(memory, image);
    memory->eeprom = true;
}

static bool submit(HostMem *memory, HostMemOperation operation, size_t address, size_t length)
{
    if (memory->image == NULL || memory->result == HOST_MEM_PENDING ||
        address >= HOST_MEM_CAPACITY || length == 0 || length > HOST_MEM_CAPACITY - address) {
        return false;
    }
    LAB_VALUE("mem.submit", address);
    memory->operation = operation;
    memory->result = HOST_MEM_PENDING;
    memory->address = address;
    memory->length = length;
    memory->done = 0;
    return true;
}

bool HostMem_Read(HostMem *memory, size_t address, uint8_t *destination, size_t length)
{
    if (destination == NULL || !submit(memory, HOST_MEM_READ, address, length)) {
        return false;
    }
    memory->destination = destination;
    return true;
}

bool HostMem_Write(HostMem *memory, size_t address, const uint8_t *source, size_t length)
{
    if (source == NULL || (!memory->eeprom && (address % HOST_MEM_PAGE != 0 || length % HOST_MEM_PAGE != 0)) ||
        !submit(memory, HOST_MEM_WRITE, address, length)) {
        return false;
    }
    memory->source = source;
    return true;
}

bool HostMem_Erase(HostMem *memory, size_t address, size_t length)
{
    return !memory->eeprom && address % HOST_MEM_SECTOR == 0 && length % HOST_MEM_SECTOR == 0 &&
           submit(memory, HOST_MEM_ERASE, address, length);
}

bool HostMem_Compare(HostMem *memory, size_t address, const uint8_t *source, size_t length)
{
    if (source == NULL || !submit(memory, HOST_MEM_COMPARE, address, length)) {
        return false;
    }
    memory->source = source;
    return true;
}

bool HostMem_BlankCheck(HostMem *memory, size_t address, size_t length)
{
    return submit(memory, HOST_MEM_BLANK, address, length);
}

static bool can_program(const uint8_t *cells, const uint8_t *source, size_t length)
{
    for (size_t index = 0; index < length; ++index) {
        if ((cells[index] & source[index]) != source[index]) {
            return false;
        }
    }
    return true;
}

void HostMem_MainFunction(HostMem *memory)
{
    if (memory->result != HOST_MEM_PENDING) {
        return;
    }
    uint8_t *cells = &memory->image->bytes[memory->address];
    size_t offset = memory->done;
    size_t remaining = memory->length - offset;
    size_t count = remaining < HOST_MEM_STEP ? remaining : HOST_MEM_STEP;
    switch (memory->operation) {
    case HOST_MEM_READ:
        LAB_VALUE("mem.read", count);
        memcpy(&memory->destination[offset], &cells[offset], count);
        break;
    case HOST_MEM_WRITE:
        if (!memory->eeprom && offset == 0 && !can_program(cells, memory->source, memory->length)) {
            memory->result = HOST_MEM_NOT_ERASED;
            return;
        }
        LAB_VALUE("mem.write", count);
        memcpy(&cells[offset], &memory->source[offset], count);
        break;
    case HOST_MEM_ERASE:
        LAB_VALUE("mem.erase", count);
        memset(&cells[offset], 0xff, count);
        break;
    case HOST_MEM_COMPARE:
        LAB_VALUE("mem.compare", count);
        if (memcmp(&cells[offset], &memory->source[offset], count) != 0) {
            memory->result = HOST_MEM_INCONSISTENT;
            return;
        }
        break;
    case HOST_MEM_BLANK:
        for (size_t index = offset; index < offset + count; ++index) {
            if (cells[index] != 0xffu) {
                memory->result = HOST_MEM_INCONSISTENT;
                return;
            }
        }
        break;
    }
    memory->done += count;
    if (memory->done == memory->length) {
        memory->result = HOST_MEM_OK;
    }
}

HostMemResult HostMem_GetJobResult(const HostMem *memory)
{
    return memory->result;
}

bool HostFlsTst_Check(const HostMem *memory, size_t address, size_t length, uint32_t expected_crc)
{
    if (memory->image == NULL || memory->eeprom || memory->result == HOST_MEM_PENDING ||
        address >= HOST_MEM_CAPACITY || length == 0 || length > HOST_MEM_CAPACITY - address) {
        return false;
    }
    uint32_t crc = UINT32_MAX;
    for (size_t index = address; index < address + length; ++index) {
        crc ^= memory->image->bytes[index];
        for (unsigned bit = 0; bit < 8u; ++bit) {
            uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1u) ^ (0xedb88320u & mask);
        }
    }
    return ~crc == expected_crc;
}

bool HostRamTst_Check(volatile uint8_t *scratch, size_t length)
{
    if (scratch == NULL || length == 0) {
        return false;
    }
    for (size_t index = 0; index < length; ++index) {
        uint8_t saved = scratch[index];
        scratch[index] = 0x55;
        bool passed_first = scratch[index] == 0x55;
        scratch[index] = 0xaa;
        bool passed_second = scratch[index] == 0xaa;
        scratch[index] = saved;
        if (!passed_first || !passed_second || scratch[index] != saved) {
            return false;
        }
    }
    return true;
}

bool HostMemArea_Init(HostMemArea *area, HostMem *driver, size_t base, size_t length)
{
    if (driver == NULL || base >= HOST_MEM_CAPACITY || length == 0 || length > HOST_MEM_CAPACITY - base) {
        return false;
    }
    *area = (HostMemArea){.driver = driver, .base = base, .length = length};
    return true;
}

static bool area_contains(const HostMemArea *area, size_t address, size_t length)
{
    return address < area->length && length != 0 && length <= area->length - address;
}

bool HostMemArea_Read(const HostMemArea *area, size_t address, uint8_t *destination, size_t length)
{
    return area_contains(area, address, length) &&
           HostMem_Read(area->driver, area->base + address, destination, length);
}

bool HostMemArea_Write(const HostMemArea *area, size_t address, const uint8_t *source, size_t length)
{
    return area_contains(area, address, length) &&
           HostMem_Write(area->driver, area->base + address, source, length);
}

bool HostMemArea_Erase(const HostMemArea *area, size_t address, size_t length)
{
    return area_contains(area, address, length) &&
           HostMem_Erase(area->driver, area->base + address, length);
}

bool HostMemArea_Compare(const HostMemArea *area, size_t address, const uint8_t *source, size_t length)
{
    return area_contains(area, address, length) &&
           HostMem_Compare(area->driver, area->base + address, source, length);
}
