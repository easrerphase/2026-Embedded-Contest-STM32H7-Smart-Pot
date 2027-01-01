#ifndef __OV2640_SCCB_H
#define __OV2640_SCCB_H

#include "stm32h7xx_hal.h"

void OV2640_SCCB_GPIO_Init(void);
void OV2640_Reset_PowerOn(void);
void OV2640_WriteReg(uint8_t reg, uint8_t data);
uint8_t OV2640_ReadReg(uint8_t reg);
void OV2640_SelectBank(uint8_t bank);
uint16_t OV2640_ReadMID(void);
uint16_t OV2640_ReadPID(void);
uint8_t OV2640_ReadSclLevel(void);
uint8_t OV2640_ReadSdaLevel(void);
uint8_t OV2640_ReadResetLevel(void);
uint8_t OV2640_ReadPwdnLevel(void);
uint8_t OV2640_ProbeWriteAck(void);
uint8_t OV2640_ProbeReadAck(void);
uint8_t OV2640_ProbeAddressAck(uint8_t addr7, uint8_t read);
uint8_t OV2640_ProbeSwappedWriteAck(void);
uint16_t OV2640_ReadMIDRaw(void);
uint16_t OV2640_ReadPIDRaw(void);
uint8_t OV2640_SCCB_LineSelfTest(void);

#endif
