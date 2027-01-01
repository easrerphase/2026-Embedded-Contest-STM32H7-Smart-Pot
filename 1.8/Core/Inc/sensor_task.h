#ifndef SENSOR_TASK_H
#define SENSOR_TASK_H

#include <stdint.h>

void Sensor_Task_Init(void);
void Sensor_Task_Poll(void);

uint16_t Sensor_Task_GetLightRaw(void);
uint16_t Sensor_Task_GetSoilRaw(void);
int16_t Sensor_Task_GetAirTempX10(void);
uint16_t Sensor_Task_GetAirHumiX10(void);
uint32_t Sensor_Task_GetLightOnTimeMs(void);
uint8_t Sensor_Task_LightReady(void);
uint8_t Sensor_Task_AdcReady(void);
uint8_t Sensor_Task_Sht30Ready(void);

#endif /* SENSOR_TASK_H */
