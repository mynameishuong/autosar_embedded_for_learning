#ifndef HOST_MEM_H
#define HOST_MEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_MEM_CAPACITY 128u
#define HOST_MEM_SECTOR 64u
#define HOST_MEM_PAGE 8u
#define HOST_MEM_STEP 16u

typedef struct {
    uint8_t bytes[HOST_MEM_CAPACITY];
} HostMemImage;

typedef enum {
    HOST_MEM_IDLE,
    HOST_MEM_PENDING,
    HOST_MEM_OK,
    HOST_MEM_NOT_ERASED,
    HOST_MEM_INCONSISTENT
} HostMemResult;

typedef enum {
    HOST_MEM_READ,
    HOST_MEM_WRITE,
    HOST_MEM_ERASE,
    HOST_MEM_COMPARE,
    HOST_MEM_BLANK
} HostMemOperation;

typedef struct {
    HostMemImage *image;
    HostMemResult result;
    HostMemOperation operation;
    size_t address;
    size_t length;
    size_t done;
    uint8_t *destination;
    const uint8_t *source;
    bool eeprom;
} HostMem;

typedef struct {
    HostMem *driver;
    size_t base;
    size_t length;
} HostMemArea;

/* Format once when provisioning an image. Init binds an existing image. */
void HostMem_Format(HostMemImage *image);
void HostMem_Init(HostMem *memory, HostMemImage *image);
void HostMem_InitEeprom(HostMem *memory, HostMemImage *image);
/* true means a job was accepted. Caller buffers remain live until completion. */
bool HostMem_Read(HostMem *memory, size_t address, uint8_t *destination, size_t length);
bool HostMem_Write(HostMem *memory, size_t address, const uint8_t *source, size_t length);
bool HostMem_Erase(HostMem *memory, size_t address, size_t length);
bool HostMem_Compare(HostMem *memory, size_t address, const uint8_t *source, size_t length);
bool HostMem_BlankCheck(HostMem *memory, size_t address, size_t length);
void HostMem_MainFunction(HostMem *memory);
HostMemResult HostMem_GetJobResult(const HostMem *memory);
bool HostFlsTst_Check(const HostMem *memory, size_t address, size_t length, uint32_t expected_crc);
bool HostRamTst_Check(volatile uint8_t *scratch, size_t length);
bool HostMemArea_Init(HostMemArea *area, HostMem *driver, size_t base, size_t length);
bool HostMemArea_Read(const HostMemArea *area, size_t address, uint8_t *destination, size_t length);
bool HostMemArea_Write(const HostMemArea *area, size_t address, const uint8_t *source, size_t length);
bool HostMemArea_Erase(const HostMemArea *area, size_t address, size_t length);
bool HostMemArea_Compare(const HostMemArea *area, size_t address, const uint8_t *source, size_t length);

#endif
