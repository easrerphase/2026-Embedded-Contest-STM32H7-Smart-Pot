#include "sensor_task.h"

#include "adc.h"
#include "app_data.h"
#include "main.h"

#define SENSOR_TASK_FAST_INTERVAL_MS    500U
#define SENSOR_TASK_SLOW_INTERVAL_MS    1000U
#define SENSOR_TASK_ADC_TIMEOUT_MS      5U
#define SENSOR_TASK_ADC_AVG_COUNT       4U
#define SENSOR_TASK_LIGHT_ADC_CHANNEL   ADC_CHANNEL_19
#define SENSOR_TASK_SOIL_ADC_CHANNEL    ADC_CHANNEL_11
#define SENSOR_TASK_LIGHT_ON_THRESHOLD  35000U
#define SENSOR_TASK_LIGHT_ON_STEP_MS    SENSOR_TASK_FAST_INTERVAL_MS
#define SENSOR_TASK_SOFT_I2C_DELAY      120U
#define SENSOR_TASK_SCL_PIN             GPIO_PIN_13
#define SENSOR_TASK_SCL_PORT            GPIOB
#define SENSOR_TASK_SDA_PIN             GPIO_PIN_14
#define SENSOR_TASK_SDA_PORT            GPIOB
#define SENSOR_TASK_SHT30_ADDR_A        0x44U
#define SENSOR_TASK_SHT30_ADDR_B        0x45U
#define SENSOR_TASK_SHT30_CMD_MSB       0x2CU
#define SENSOR_TASK_SHT30_CMD_LSB       0x06U
#define SENSOR_TASK_SHT30_DELAY_MS      50U
#define SENSOR_TASK_WATER_LEVEL_PORT    GPIOG
#define SENSOR_TASK_WATER_LEVEL_PIN     GPIO_PIN_3

static uint8_t s_adc_ready = 0U;
static uint8_t s_sht30_addr = 0U;
static uint8_t s_sht30_measure_pending = 0U;
static uint32_t s_sht30_measure_tick = 0U;

static void Sensor_Task_AccumulateLightOnTime(uint16_t light_raw)
{
  if (light_raw >= SENSOR_TASK_LIGHT_ON_THRESHOLD)
  {
    return;
  }

  if (g_app_runtime.sensor.light_on_time_ms <= (UINT32_MAX - SENSOR_TASK_LIGHT_ON_STEP_MS))
  {
    g_app_runtime.sensor.light_on_time_ms += SENSOR_TASK_LIGHT_ON_STEP_MS;
  }
  else
  {
    g_app_runtime.sensor.light_on_time_ms = UINT32_MAX;
  }
}

static void Sensor_Task_SoftI2C_Delay(void)
{
  volatile uint32_t delay_count;

  for (delay_count = 0U; delay_count < SENSOR_TASK_SOFT_I2C_DELAY; delay_count++)
  {
    __NOP();
  }
}

static void Sensor_Task_SCL_AsOutput(void)
{
  GPIO_InitTypeDef gpio_init = {0};

  gpio_init.Pin = SENSOR_TASK_SCL_PIN;
  gpio_init.Mode = GPIO_MODE_OUTPUT_PP;
  gpio_init.Pull = GPIO_PULLUP;
  gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SENSOR_TASK_SCL_PORT, &gpio_init);
}

static void Sensor_Task_SDA_AsOutput(void)
{
  GPIO_InitTypeDef gpio_init = {0};

  gpio_init.Pin = SENSOR_TASK_SDA_PIN;
  gpio_init.Mode = GPIO_MODE_OUTPUT_PP;
  gpio_init.Pull = GPIO_PULLUP;
  gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SENSOR_TASK_SDA_PORT, &gpio_init);
}

static void Sensor_Task_SDA_AsInput(void)
{
  GPIO_InitTypeDef gpio_init = {0};

  gpio_init.Pin = SENSOR_TASK_SDA_PIN;
  gpio_init.Mode = GPIO_MODE_INPUT;
  gpio_init.Pull = GPIO_PULLUP;
  gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SENSOR_TASK_SDA_PORT, &gpio_init);
}

static void Sensor_Task_SCL_High(void)
{
  HAL_GPIO_WritePin(SENSOR_TASK_SCL_PORT, SENSOR_TASK_SCL_PIN, GPIO_PIN_SET);
}

static void Sensor_Task_SCL_Low(void)
{
  HAL_GPIO_WritePin(SENSOR_TASK_SCL_PORT, SENSOR_TASK_SCL_PIN, GPIO_PIN_RESET);
}

static void Sensor_Task_SDA_High(void)
{
  HAL_GPIO_WritePin(SENSOR_TASK_SDA_PORT, SENSOR_TASK_SDA_PIN, GPIO_PIN_SET);
}

static void Sensor_Task_SDA_Low(void)
{
  HAL_GPIO_WritePin(SENSOR_TASK_SDA_PORT, SENSOR_TASK_SDA_PIN, GPIO_PIN_RESET);
}

static GPIO_PinState Sensor_Task_ReadSDA(void)
{
  return HAL_GPIO_ReadPin(SENSOR_TASK_SDA_PORT, SENSOR_TASK_SDA_PIN);
}

static void Sensor_Task_SoftI2C_Init(void)
{
  Sensor_Task_SCL_AsOutput();
  Sensor_Task_SDA_AsOutput();
  Sensor_Task_SDA_High();
  Sensor_Task_SCL_High();
  Sensor_Task_SoftI2C_Delay();
}

static uint8_t Sensor_Task_SoftI2C_Start(void)
{
  Sensor_Task_SDA_AsOutput();
  Sensor_Task_SDA_High();
  Sensor_Task_SCL_High();
  Sensor_Task_SoftI2C_Delay();

  Sensor_Task_SDA_Low();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_Low();
  Sensor_Task_SoftI2C_Delay();

  return 1U;
}

static void Sensor_Task_SoftI2C_Stop(void)
{
  Sensor_Task_SDA_AsOutput();
  Sensor_Task_SDA_Low();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_High();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SDA_High();
  Sensor_Task_SoftI2C_Delay();
}

static uint8_t Sensor_Task_SoftI2C_WriteByte(uint8_t data)
{
  uint8_t bit_index;
  uint8_t ack_ok;

  Sensor_Task_SDA_AsOutput();

  for (bit_index = 0U; bit_index < 8U; bit_index++)
  {
    if ((data & 0x80U) != 0U)
    {
      Sensor_Task_SDA_High();
    }
    else
    {
      Sensor_Task_SDA_Low();
    }

    data <<= 1U;
    Sensor_Task_SoftI2C_Delay();
    Sensor_Task_SCL_High();
    Sensor_Task_SoftI2C_Delay();
    Sensor_Task_SCL_Low();
    Sensor_Task_SoftI2C_Delay();
  }

  Sensor_Task_SDA_AsInput();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_Low();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_High();
  Sensor_Task_SoftI2C_Delay();

  ack_ok = (Sensor_Task_ReadSDA() == GPIO_PIN_RESET) ? 1U : 0U;

  Sensor_Task_SCL_Low();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SDA_AsOutput();

  return ack_ok;
}

static uint8_t Sensor_Task_SoftI2C_ReadByte(uint8_t ack)
{
  uint8_t bit_index;
  uint8_t data = 0U;

  Sensor_Task_SDA_AsInput();

  for (bit_index = 0U; bit_index < 8U; bit_index++)
  {
    data <<= 1U;
    Sensor_Task_SCL_High();
    Sensor_Task_SoftI2C_Delay();

    if (Sensor_Task_ReadSDA() == GPIO_PIN_SET)
    {
      data |= 0x01U;
    }

    Sensor_Task_SCL_Low();
    Sensor_Task_SoftI2C_Delay();
  }

  Sensor_Task_SDA_AsOutput();

  if (ack != 0U)
  {
    Sensor_Task_SDA_Low();
  }
  else
  {
    Sensor_Task_SDA_High();
  }

  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_High();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SCL_Low();
  Sensor_Task_SoftI2C_Delay();
  Sensor_Task_SDA_High();

  return data;
}

static uint8_t Sensor_Task_Sht30_Crc8(const uint8_t *data, uint8_t length)
{
  uint8_t byte_index;
  uint8_t bit_index;
  uint8_t crc = 0xFFU;

  for (byte_index = 0U; byte_index < length; byte_index++)
  {
    crc ^= data[byte_index];

    for (bit_index = 0U; bit_index < 8U; bit_index++)
    {
      if ((crc & 0x80U) != 0U)
      {
        crc = (uint8_t)((crc << 1U) ^ 0x31U);
      }
      else
      {
        crc <<= 1U;
      }
    }
  }

  return crc;
}

static uint8_t Sensor_Task_Sht30_CheckAddress(uint8_t device_addr)
{
  uint8_t ack_ok;

  if (Sensor_Task_SoftI2C_Start() == 0U)
  {
    return 0U;
  }

  ack_ok = Sensor_Task_SoftI2C_WriteByte((uint8_t)(device_addr << 1U));
  Sensor_Task_SoftI2C_Stop();

  return ack_ok;
}

static uint8_t Sensor_Task_Sht30_DetectAddress(void)
{
  if (Sensor_Task_Sht30_CheckAddress(SENSOR_TASK_SHT30_ADDR_A) != 0U)
  {
    return SENSOR_TASK_SHT30_ADDR_A;
  }

  if (Sensor_Task_Sht30_CheckAddress(SENSOR_TASK_SHT30_ADDR_B) != 0U)
  {
    return SENSOR_TASK_SHT30_ADDR_B;
  }

  return 0U;
}

static uint8_t Sensor_Task_Sht30_WriteCommand(uint8_t cmd_msb, uint8_t cmd_lsb)
{
  if (s_sht30_addr == 0U)
  {
    return 0U;
  }

  if (Sensor_Task_SoftI2C_Start() == 0U)
  {
    return 0U;
  }

  if (Sensor_Task_SoftI2C_WriteByte((uint8_t)(s_sht30_addr << 1U)) == 0U)
  {
    Sensor_Task_SoftI2C_Stop();
    return 0U;
  }

  if (Sensor_Task_SoftI2C_WriteByte(cmd_msb) == 0U)
  {
    Sensor_Task_SoftI2C_Stop();
    return 0U;
  }

  if (Sensor_Task_SoftI2C_WriteByte(cmd_lsb) == 0U)
  {
    Sensor_Task_SoftI2C_Stop();
    return 0U;
  }

  Sensor_Task_SoftI2C_Stop();
  return 1U;
}

static uint8_t Sensor_Task_Sht30_ReadBytes(uint8_t *buffer, uint8_t length)
{
  uint8_t index;

  if ((buffer == NULL) || (s_sht30_addr == 0U))
  {
    return 0U;
  }

  if (Sensor_Task_SoftI2C_Start() == 0U)
  {
    return 0U;
  }

  if (Sensor_Task_SoftI2C_WriteByte((uint8_t)((s_sht30_addr << 1U) | 0x01U)) == 0U)
  {
    Sensor_Task_SoftI2C_Stop();
    return 0U;
  }

  for (index = 0U; index < length; index++)
  {
    buffer[index] = Sensor_Task_SoftI2C_ReadByte((index < (length - 1U)) ? 1U : 0U);
  }

  Sensor_Task_SoftI2C_Stop();
  return 1U;
}

static uint8_t Sensor_Task_Sht30_BeginMeasurement(uint32_t now)
{
  if (s_sht30_measure_pending != 0U)
  {
    return 0U;
  }

  if (s_sht30_addr == 0U)
  {
    s_sht30_addr = Sensor_Task_Sht30_DetectAddress();
    if (s_sht30_addr == 0U)
    {
      return 0U;
    }
  }

  if (Sensor_Task_Sht30_WriteCommand(SENSOR_TASK_SHT30_CMD_MSB, SENSOR_TASK_SHT30_CMD_LSB) == 0U)
  {
    s_sht30_addr = 0U;
    return 0U;
  }

  s_sht30_measure_pending = 1U;
  s_sht30_measure_tick = now;
  return 1U;
}

static uint8_t Sensor_Task_Sht30_ReadMeasurement(int16_t *temperature_x10, uint16_t *humidity_x10)
{
  uint8_t rx_buffer[6];
  uint16_t raw_temperature;
  uint16_t raw_humidity;
  int32_t temperature_value;
  uint32_t humidity_value;

  if ((temperature_x10 == NULL) || (humidity_x10 == NULL))
  {
    return 0U;
  }

  if (Sensor_Task_Sht30_ReadBytes(rx_buffer, 6U) == 0U)
  {
    return 0U;
  }

  if (Sensor_Task_Sht30_Crc8(&rx_buffer[0], 2U) != rx_buffer[2])
  {
    return 0U;
  }

  if (Sensor_Task_Sht30_Crc8(&rx_buffer[3], 2U) != rx_buffer[5])
  {
    return 0U;
  }

  raw_temperature = (uint16_t)(((uint16_t)rx_buffer[0] << 8U) | rx_buffer[1]);
  raw_humidity = (uint16_t)(((uint16_t)rx_buffer[3] << 8U) | rx_buffer[4]);

  temperature_value = -450 + ((1750 * (int32_t)raw_temperature) / 65535);
  humidity_value = (1000U * (uint32_t)raw_humidity) / 65535U;

  *temperature_x10 = (int16_t)temperature_value;
  *humidity_x10 = (uint16_t)humidity_value;

  return 1U;
}

static uint8_t Sensor_Task_Sht30_Process(uint32_t now)
{
  int16_t temperature_x10;
  uint16_t humidity_x10;

  if (s_sht30_measure_pending == 0U)
  {
    return 0U;
  }

  if ((now - s_sht30_measure_tick) < SENSOR_TASK_SHT30_DELAY_MS)
  {
    return 0U;
  }

  s_sht30_measure_pending = 0U;

  if (Sensor_Task_Sht30_ReadMeasurement(&temperature_x10, &humidity_x10) == 0U)
  {
    s_sht30_addr = 0U;
    return 0U;
  }

  g_app_runtime.sensor.air_temp_x10 = temperature_x10;
  g_app_runtime.sensor.air_humi_x10 = humidity_x10;
  g_app_runtime.sensor.valid_flags |= 0x02U;
  return 1U;
}

static uint8_t Sensor_Task_ReadAdcChannel(uint32_t channel, uint16_t *raw)
{
  ADC_ChannelConfTypeDef s_config = {0};

  if (raw == NULL)
  {
    return 0U;
  }

  (void)HAL_ADC_Stop(&hadc1);

  s_config.Channel = channel;
  s_config.Rank = ADC_REGULAR_RANK_1;
  s_config.SamplingTime = ADC_SAMPLETIME_64CYCLES_5;
  s_config.SingleDiff = ADC_SINGLE_ENDED;
  s_config.OffsetNumber = ADC_OFFSET_NONE;
  s_config.Offset = 0;
  s_config.OffsetSignedSaturation = DISABLE;
  if (HAL_ADC_ConfigChannel(&hadc1, &s_config) != HAL_OK)
  {
    return 0U;
  }

  if (HAL_ADC_Start(&hadc1) != HAL_OK)
  {
    return 0U;
  }

  if (HAL_ADC_PollForConversion(&hadc1, SENSOR_TASK_ADC_TIMEOUT_MS) != HAL_OK)
  {
    (void)HAL_ADC_Stop(&hadc1);
    return 0U;
  }

  *raw = (uint16_t)HAL_ADC_GetValue(&hadc1);
  (void)HAL_ADC_Stop(&hadc1);
  return 1U;
}

static uint8_t Sensor_Task_ReadAdcPairOnce(uint16_t *light_raw, uint16_t *soil_raw)
{
  uint16_t light_value = g_app_runtime.sensor.light_raw;
  uint16_t soil_value = g_app_runtime.sensor.soil_raw;
  uint8_t light_ok;
  uint8_t soil_ok;

  light_ok = Sensor_Task_ReadAdcChannel(SENSOR_TASK_LIGHT_ADC_CHANNEL, &light_value);
  soil_ok = Sensor_Task_ReadAdcChannel(SENSOR_TASK_SOIL_ADC_CHANNEL, &soil_value);

  if (light_raw != NULL)
  {
    *light_raw = light_value;
  }

  if (soil_raw != NULL)
  {
    *soil_raw = soil_value;
  }

  return ((light_ok != 0U) && (soil_ok != 0U)) ? 1U : 0U;
}

static uint8_t Sensor_Task_ReadFastAdcAverage(uint16_t *light_raw, uint16_t *soil_raw)
{
  uint32_t light_sum = 0U;
  uint32_t soil_sum = 0U;
  uint32_t sample_count = 0U;
  uint32_t i;
  uint16_t light_value = g_app_runtime.sensor.light_raw;
  uint16_t soil_value = g_app_runtime.sensor.soil_raw;

  if (s_adc_ready == 0U)
  {
    if (light_raw != NULL)
    {
      *light_raw = light_value;
    }

    if (soil_raw != NULL)
    {
      *soil_raw = soil_value;
    }

    return 0U;
  }

  for (i = 0U; i < SENSOR_TASK_ADC_AVG_COUNT; i++)
  {
    if (Sensor_Task_ReadAdcPairOnce(&light_value, &soil_value) != 0U)
    {
      light_sum += light_value;
      soil_sum += soil_value;
      sample_count++;
    }
  }

  if (sample_count != 0U)
  {
    light_value = (uint16_t)(light_sum / sample_count);
    soil_value = (uint16_t)(soil_sum / sample_count);
  }

  if (light_raw != NULL)
  {
    *light_raw = light_value;
  }

  if (soil_raw != NULL)
  {
    *soil_raw = soil_value;
  }

  return (sample_count != 0U) ? 1U : 0U;
}

uint8_t Sensor_Task_ReadWaterLevelState(void)
{
  return (HAL_GPIO_ReadPin(SENSOR_TASK_WATER_LEVEL_PORT, SENSOR_TASK_WATER_LEVEL_PIN) == GPIO_PIN_SET) ? 1U : 0U;
}

void Sensor_Task_Init(void)
{
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.NbrOfConversion = 1;
  if ((HAL_ADC_Init(&hadc1) == HAL_OK) &&
      (HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) == HAL_OK))
  {
    s_adc_ready = 1U;
  }

  Sensor_Task_SoftI2C_Init();
  s_sht30_addr = Sensor_Task_Sht30_DetectAddress();
  s_sht30_measure_pending = 0U;
  s_sht30_measure_tick = 0U;

  g_app_runtime.sensor.soil_raw = 0U;
  g_app_runtime.sensor.air_temp_x10 = 0;
  g_app_runtime.sensor.air_humi_x10 = 0U;
  g_app_runtime.sensor.light_raw = 0U;
  g_app_runtime.sensor.light_on_time_ms = 0U;
  g_app_runtime.sensor.water_level_state = 0U;
  g_app_runtime.sensor.valid_flags = 0U;
  g_app_runtime.sensor.update_tick = 0U;
  g_app_runtime.sensor.sample_count = 0U;
}

void Sensor_Task_Poll(void)
{
  static uint32_t last_fast_tick = 0U;
  static uint32_t last_slow_tick = 0U;
  uint32_t now = HAL_GetTick();
  uint8_t updated = 0U;
  uint16_t light_raw = g_app_runtime.sensor.light_raw;
  uint16_t soil_raw = g_app_runtime.sensor.soil_raw;

  if ((now - last_fast_tick) >= SENSOR_TASK_FAST_INTERVAL_MS)
  {
    last_fast_tick = now;
    if (Sensor_Task_ReadFastAdcAverage(&light_raw, &soil_raw) != 0U)
    {
      g_app_runtime.sensor.light_raw = light_raw;
      g_app_runtime.sensor.soil_raw = soil_raw;
      Sensor_Task_AccumulateLightOnTime(g_app_runtime.sensor.light_raw);
      g_app_runtime.sensor.valid_flags |= 0x01U;
      updated = 1U;
    }
    g_app_runtime.sensor.water_level_state = Sensor_Task_ReadWaterLevelState();
  }

  if ((now - last_slow_tick) >= SENSOR_TASK_SLOW_INTERVAL_MS)
  {
    last_slow_tick = now;
    (void)Sensor_Task_Sht30_BeginMeasurement(now);
  }

  if (Sensor_Task_Sht30_Process(now) != 0U)
  {
    updated = 1U;
  }

  if (updated != 0U)
  {
    g_app_runtime.sensor.update_tick = now;
    g_app_runtime.sensor.sample_count++;
  }
}

uint16_t Sensor_Task_GetLightRaw(void)
{
  return g_app_runtime.sensor.light_raw;
}

uint16_t Sensor_Task_GetSoilRaw(void)
{
  return g_app_runtime.sensor.soil_raw;
}

int16_t Sensor_Task_GetAirTempX10(void)
{
  return g_app_runtime.sensor.air_temp_x10;
}

uint16_t Sensor_Task_GetAirHumiX10(void)
{
  return g_app_runtime.sensor.air_humi_x10;
}

uint32_t Sensor_Task_GetLightOnTimeMs(void)
{
  return g_app_runtime.sensor.light_on_time_ms;
}

uint8_t Sensor_Task_LightReady(void)
{
  return s_adc_ready;
}

uint8_t Sensor_Task_AdcReady(void)
{
  return s_adc_ready;
}

uint8_t Sensor_Task_Sht30Ready(void)
{
  return (s_sht30_addr != 0U) ? 1U : 0U;
}
