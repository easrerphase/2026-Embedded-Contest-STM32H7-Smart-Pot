#include "sdram_port.h"
#include <stdio.h>

#define SDRAM_REFRESH_COUNT                     761U
#define SDRAM_STABILIZE_DELAY_MS                100U
#define FMC_COMMAND_TARGET_BANK                 FMC_SDRAM_CMD_TARGET_BANK1

#define SDRAM_MODEREG_BURST_LENGTH_1            ((uint16_t)0x0000U)
#define SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL     ((uint16_t)0x0000U)
#define SDRAM_MODEREG_CAS_LATENCY_3             ((uint16_t)0x0030U)
#define SDRAM_MODEREG_OPERATING_MODE_STANDARD   ((uint16_t)0x0000U)
#define SDRAM_MODEREG_WRITEBURST_MODE_SINGLE    ((uint16_t)0x0200U)
#define SDRAM_MODE_REGISTER_VALUE               ((uint32_t)(SDRAM_MODEREG_BURST_LENGTH_1 | \
                                                            SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL | \
                                                            SDRAM_MODEREG_CAS_LATENCY_3 | \
                                                            SDRAM_MODEREG_OPERATING_MODE_STANDARD | \
                                                            SDRAM_MODEREG_WRITEBURST_MODE_SINGLE))

static void SDRAM_Port_SendCommandChecked(SDRAM_HandleTypeDef *hsdram,
                                          FMC_SDRAM_CommandTypeDef *command)
{
  if (HAL_SDRAM_SendCommand(hsdram, command, SDRAM_TIMEOUT) != HAL_OK)
  {
    Error_Handler();
  }
}

void SDRAM_Port_InitSequence(SDRAM_HandleTypeDef *hsdram)
{
  FMC_SDRAM_CommandTypeDef command = {0};

  command.CommandMode = FMC_SDRAM_CMD_CLK_ENABLE;
  command.CommandTarget = FMC_COMMAND_TARGET_BANK;
  command.AutoRefreshNumber = 1U;
  command.ModeRegisterDefinition = 0U;
  SDRAM_Port_SendCommandChecked(hsdram, &command);
  HAL_Delay(1U);

  command.CommandMode = FMC_SDRAM_CMD_PALL;
  command.CommandTarget = FMC_COMMAND_TARGET_BANK;
  command.AutoRefreshNumber = 1U;
  command.ModeRegisterDefinition = 0U;
  SDRAM_Port_SendCommandChecked(hsdram, &command);

  command.CommandMode = FMC_SDRAM_CMD_AUTOREFRESH_MODE;
  command.CommandTarget = FMC_COMMAND_TARGET_BANK;
  command.AutoRefreshNumber = 8U;
  command.ModeRegisterDefinition = 0U;
  SDRAM_Port_SendCommandChecked(hsdram, &command);

  command.CommandMode = FMC_SDRAM_CMD_LOAD_MODE;
  command.CommandTarget = FMC_COMMAND_TARGET_BANK;
  command.AutoRefreshNumber = 1U;
  command.ModeRegisterDefinition = SDRAM_MODE_REGISTER_VALUE;
  SDRAM_Port_SendCommandChecked(hsdram, &command);

  if (HAL_SDRAM_ProgramRefreshRate(hsdram, SDRAM_REFRESH_COUNT) != HAL_OK)
  {
    Error_Handler();
  }

  __DSB();
  HAL_Delay(SDRAM_STABILIZE_DELAY_MS);
}

void SDRAM_Port_Clear(void)
{
  uint32_t i;

  for (i = 0U; i < SDRAM_SIZE_BYTES; i += 4U)
  {
    *(__IO uint32_t *)(SDRAM_BANK_ADDR + i) = 0U;
  }
  __DSB();
}

uint32_t SDRAM_Port_CapacityTestKB(void)
{
  __IO uint32_t i;
  __IO uint32_t temp = 0U;
  __IO uint32_t first = 0U;
  uint32_t capacity_kb = 0U;

  for (i = 0U; i < SDRAM_SIZE_BYTES; i += (16U * 1024U))
  {
    *(__IO uint32_t *)(SDRAM_BANK_ADDR + i) = temp;
    temp++;
  }
  __DSB();

  for (i = 0U; i < SDRAM_SIZE_BYTES; i += (16U * 1024U))
  {
    temp = *(__IO uint32_t *)(SDRAM_BANK_ADDR + i);
    if (i == 0U)
    {
      first = temp;
    }
    else if (temp <= first)
    {
      break;
    }
    capacity_kb = (uint32_t)((uint16_t)(temp - first + 1U) * 16U);
  }

  return capacity_kb;
}

void SDRAM_Port_PrintBasicTest(uint32_t *buf1, uint32_t *buf2, uint32_t *buf3, uint32_t *buf4)
{
  SDRAM_Port_Clear();
  printf("SDRAM Capacity:%luKB\r\n", (unsigned long)SDRAM_Port_CapacityTestKB());

  *buf1 = 1U;
  *buf2 = 2U;
  *buf3 = 3U;
  *buf4 = 4U;

  printf("\r\n");
  printf("SDRAM_Buf1 = %lu\r\n", (unsigned long)*buf1);
  printf("&SDRAM_Buf1 = %p\r\n", (void *)buf1);
  printf("\r\n");
  printf("SDRAM_Buf2 = %lu\r\n", (unsigned long)*buf2);
  printf("&SDRAM_Buf2 = %p\r\n", (void *)buf2);
  printf("\r\n");
  printf("SDRAM_Buf3 = %lu\r\n", (unsigned long)*buf3);
  printf("&SDRAM_Buf3 = %p\r\n", (void *)buf3);
  printf("\r\n");
  printf("SDRAM_Buf4 = %lu\r\n", (unsigned long)*buf4);
  printf("&SDRAM_Buf4 = %p\r\n", (void *)buf4);
  printf("\r\n");
  printf("*(0xC0000000) = %lu\r\n", (unsigned long)*(volatile uint32_t *)0xC0000000U);
  printf("*(0xC0000004) = %lu\r\n", (unsigned long)*(volatile uint32_t *)0xC0000004U);
  printf("*(0xC0000008) = %lu\r\n", (unsigned long)*(volatile uint32_t *)0xC0000008U);
  printf("*(0xC000000c) = %lu\r\n", (unsigned long)*(volatile uint32_t *)0xC000000CU);
  printf("\r\n");
}
