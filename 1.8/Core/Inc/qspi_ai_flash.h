#ifndef __QSPI_AI_FLASH_H__
#define __QSPI_AI_FLASH_H__

#include "main.h"

#define QSPI_AI_FLASH_BASE_ADDR       0x90000000UL
#define QSPI_AI_FLASH_WEIGHTS_OFFSET  0x00000000UL

uint8_t QSPIAIFlash_InitMemoryMapped(void);
uint8_t QSPIAIFlash_PrepareWeightsMemoryMapped(const void *weights,
                                               uint32_t size,
                                               uint32_t offset,
                                               uint8_t auto_program);
uint8_t QSPIAIFlash_BeginIndirect(void);
uint8_t QSPIAIFlash_EraseRange(uint32_t offset, uint32_t size);
uint8_t QSPIAIFlash_Write(uint32_t offset, const uint8_t *data, uint32_t len);
uint8_t QSPIAIFlash_Read(uint32_t offset, uint8_t *data, uint32_t len);
uint8_t QSPIAIFlash_ReadJedecID(uint8_t id[3]);
uint8_t QSPIAIFlash_ReadStatus1(uint8_t *status);
uint8_t QSPIAIFlash_ReadStatus3(uint8_t *status);

#endif /* __QSPI_AI_FLASH_H__ */
