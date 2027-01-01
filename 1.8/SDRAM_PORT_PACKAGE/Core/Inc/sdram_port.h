#ifndef SDRAM_PORT_H
#define SDRAM_PORT_H

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SDRAM_SIZE_BYTES        0x02000000UL
#define SDRAM_SIZE_KBYTES       (SDRAM_SIZE_BYTES / 1024UL)
#define SDRAM_BANK_ADDR         ((uint32_t)0xC0000000U)
#define SDRAM_TIMEOUT           ((uint32_t)0x1000U)
#define SDRAM_SECTION           __attribute__((section(".RAM_SDRAM")))

void SDRAM_Port_InitSequence(SDRAM_HandleTypeDef *hsdram);
void SDRAM_Port_Clear(void);
uint32_t SDRAM_Port_CapacityTestKB(void);
void SDRAM_Port_PrintBasicTest(uint32_t *buf1, uint32_t *buf2, uint32_t *buf3, uint32_t *buf4);

#ifdef __cplusplus
}
#endif

#endif
