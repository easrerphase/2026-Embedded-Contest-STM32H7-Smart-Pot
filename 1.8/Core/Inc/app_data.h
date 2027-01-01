#ifndef APP_DATA_H
#define APP_DATA_H

#include <stdint.h>

#include "leaf_ai_app.h"

typedef struct
{
  uint16_t soil_raw;
  int16_t air_temp_x10;
  uint16_t air_humi_x10;
  uint16_t light_raw;
  uint32_t light_on_time_ms;
  uint8_t water_level_state;
  uint8_t valid_flags;
  uint32_t update_tick;
  uint32_t sample_count;
} SensorSnapshot_t;

typedef struct
{
  uint8_t class_id;
  uint8_t score;
  uint8_t valid;
  uint8_t reserved;
  uint8_t scores[LEAF_AI_CLASS_COUNT];
  uint32_t update_tick;
  uint32_t frame_count;
} AISnapshot_t;

typedef struct
{
  uint8_t mode_auto;
  uint8_t pump_request;
  uint8_t pump_active;
  uint8_t alarm_flags;
  uint32_t last_decision_tick;
  uint32_t last_watering_tick;
} ControlSnapshot_t;

typedef struct
{
  uint32_t packet_seq;
  uint32_t last_tx_tick;
  uint16_t last_tx_bytes;
  uint8_t tx_enabled;
  uint8_t last_tx_status;
} CommSnapshot_t;

typedef struct
{
  SensorSnapshot_t sensor;
  AISnapshot_t ai;
  ControlSnapshot_t control;
  CommSnapshot_t comm;
} AppRuntime_t;

extern AppRuntime_t g_app_runtime;

#endif /* APP_DATA_H */
