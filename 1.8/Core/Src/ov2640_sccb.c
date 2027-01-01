#include "ov2640_sccb.h"
#include "ov2640_config.h"

#define OV2640_SCCB_ID    0x60U

static void enable_gpio_clock(GPIO_TypeDef *port)
{
  if (port == GPIOA)
  {
    __HAL_RCC_GPIOA_CLK_ENABLE();
  }
  else if (port == GPIOB)
  {
    __HAL_RCC_GPIOB_CLK_ENABLE();
  }
  else if (port == GPIOC)
  {
    __HAL_RCC_GPIOC_CLK_ENABLE();
  }
  else if (port == GPIOD)
  {
    __HAL_RCC_GPIOD_CLK_ENABLE();
  }
  else if (port == GPIOE)
  {
    __HAL_RCC_GPIOE_CLK_ENABLE();
  }
  else if (port == GPIOF)
  {
    __HAL_RCC_GPIOF_CLK_ENABLE();
  }
  else if (port == GPIOG)
  {
    __HAL_RCC_GPIOG_CLK_ENABLE();
  }
  else if (port == GPIOH)
  {
    __HAL_RCC_GPIOH_CLK_ENABLE();
  }
}

static void sccb_delay(void)
{
  for (volatile uint32_t i = 0; i < 320U; ++i)
  {
    __NOP();
  }
}

static void sccb_delay_100us(void)
{
  for (uint8_t i = 0U; i < 20U; ++i)
  {
    sccb_delay();
  }
}

static void sda_output(void)
{
  OV2640_SCCB_PORT->MODER &= ~(3UL << (3U * 2U));
  OV2640_SCCB_PORT->MODER |= (1UL << (3U * 2U));
}

static void sda_input(void)
{
  OV2640_SCCB_PORT->MODER &= ~(3UL << (3U * 2U));
}

static void sccb_start(void)
{
  sda_output();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_RESET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
}

static void sccb_stop(void)
{
  sda_output();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_RESET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  sccb_delay();
}

static uint8_t sccb_write_byte(uint8_t data)
{
  uint8_t ack;

  sda_output();
  for (uint8_t i = 0U; i < 8U; ++i)
  {
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN,
                      (data & 0x80U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
    data <<= 1;
  }

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  sda_input();
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  sccb_delay();
  ack = (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN) == GPIO_PIN_RESET) ? 1U : 0U;
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
  sda_output();

  return ack;
}

static void sccb_no_ack(void)
{
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_RESET);
  sccb_delay();
}

static uint8_t sccb_read_byte(void)
{
  uint8_t data = 0U;

  sda_input();
  for (uint8_t i = 0U; i < 8U; ++i)
  {
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
    data <<= 1;
    if (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN) == GPIO_PIN_SET)
    {
      data++;
    }
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
  }

  sda_output();

  return data;
}

void OV2640_SCCB_GPIO_Init(void)
{
  GPIO_InitTypeDef gpio = {0};

  enable_gpio_clock(OV2640_SCCB_PORT);
  enable_gpio_clock(OV2640_RESET_PORT);
  enable_gpio_clock(OV2640_FLASH_PORT);

  gpio.Pin = OV2640_SCCB_SCL_PIN | OV2640_SCCB_SDA_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(OV2640_SCCB_PORT, &gpio);

  gpio.Pin = OV2640_RESET_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(OV2640_RESET_PORT, &gpio);

#if (OV2640_USE_PWDN_PIN != 0U)
  enable_gpio_clock(OV2640_PWDN_PORT);
  gpio.Pin = OV2640_PWDN_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(OV2640_PWDN_PORT, &gpio);
#endif

  gpio.Pin = OV2640_FLASH_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(OV2640_FLASH_PORT, &gpio);

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN | OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_RESET_PORT, OV2640_RESET_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_FLASH_PORT, OV2640_FLASH_PIN, GPIO_PIN_RESET);
#if (OV2640_USE_PWDN_PIN != 0U)
  HAL_GPIO_WritePin(OV2640_PWDN_PORT, OV2640_PWDN_PIN, GPIO_PIN_RESET);
#endif
}

void OV2640_Reset_PowerOn(void)
{
  GPIO_InitTypeDef gpio = {0};

  enable_gpio_clock(OV2640_SCCB_PORT);
  enable_gpio_clock(OV2640_RESET_PORT);
  enable_gpio_clock(OV2640_FLASH_PORT);

  gpio.Pin = OV2640_SCCB_SCL_PIN | OV2640_SCCB_SDA_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(OV2640_SCCB_PORT, &gpio);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN | OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);

  gpio.Pin = OV2640_RESET_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(OV2640_RESET_PORT, &gpio);

  gpio.Pin = OV2640_FLASH_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(OV2640_FLASH_PORT, &gpio);

  HAL_GPIO_WritePin(OV2640_FLASH_PORT, OV2640_FLASH_PIN, GPIO_PIN_RESET);

#if (OV2640_USE_PWDN_PIN != 0U)
  enable_gpio_clock(OV2640_PWDN_PORT);
  gpio.Pin = OV2640_PWDN_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(OV2640_PWDN_PORT, &gpio);

  HAL_GPIO_WritePin(OV2640_PWDN_PORT, OV2640_PWDN_PIN, GPIO_PIN_RESET);
  HAL_Delay(10);
#endif

  HAL_GPIO_WritePin(OV2640_RESET_PORT, OV2640_RESET_PIN, GPIO_PIN_RESET);
  HAL_Delay(200);
  HAL_GPIO_WritePin(OV2640_RESET_PORT, OV2640_RESET_PIN, GPIO_PIN_SET);
  HAL_Delay(200);
}

void OV2640_WriteReg(uint8_t reg, uint8_t data)
{
  sccb_start();
  (void)sccb_write_byte(OV2640_SCCB_ID);
  sccb_delay_100us();
  (void)sccb_write_byte(reg);
  sccb_delay_100us();
  (void)sccb_write_byte(data);
  sccb_stop();
}

uint8_t OV2640_ReadReg(uint8_t reg)
{
  uint8_t data;

  sccb_start();
  (void)sccb_write_byte(OV2640_SCCB_ID);
  sccb_delay_100us();
  (void)sccb_write_byte(reg);
  sccb_delay_100us();
  sccb_stop();
  sccb_delay_100us();

  sccb_start();
  (void)sccb_write_byte(OV2640_SCCB_ID | 0x01U);
  sccb_delay_100us();
  data = sccb_read_byte();
  sccb_no_ack();
  sccb_stop();

  return data;
}

void OV2640_SelectBank(uint8_t bank)
{
  OV2640_WriteReg(0xFFU, bank);
}

uint16_t OV2640_ReadMID(void)
{
  OV2640_SelectBank(0x01U);
  return (uint16_t)(((uint16_t)OV2640_ReadReg(0x1CU) << 8) | OV2640_ReadReg(0x1DU));
}

uint16_t OV2640_ReadPID(void)
{
  OV2640_SelectBank(0x01U);
  return (uint16_t)(((uint16_t)OV2640_ReadReg(0x0AU) << 8) | OV2640_ReadReg(0x0BU));
}

uint16_t OV2640_ReadMIDRaw(void)
{
  return (uint16_t)(((uint16_t)OV2640_ReadReg(0x1CU) << 8) | OV2640_ReadReg(0x1DU));
}

uint16_t OV2640_ReadPIDRaw(void)
{
  return (uint16_t)(((uint16_t)OV2640_ReadReg(0x0AU) << 8) | OV2640_ReadReg(0x0BU));
}

uint8_t OV2640_SCCB_LineSelfTest(void)
{
  uint8_t result = 0U;

  sda_output();

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  sccb_delay();
  if (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN) == GPIO_PIN_SET)
  {
    result |= 0x01U;
  }
  if (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN) == GPIO_PIN_SET)
  {
    result |= 0x02U;
  }

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_RESET);
  sccb_delay();
  if (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN) == GPIO_PIN_RESET)
  {
    result |= 0x04U;
  }
  if (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN) == GPIO_PIN_RESET)
  {
    result |= 0x08U;
  }

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN, GPIO_PIN_SET);
  sccb_delay();

  return result;
}

uint8_t OV2640_ReadSclLevel(void)
{
  return (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SCL_PIN) == GPIO_PIN_SET) ? 1U : 0U;
}

uint8_t OV2640_ReadSdaLevel(void)
{
  sda_input();
  return (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, OV2640_SCCB_SDA_PIN) == GPIO_PIN_SET) ? 1U : 0U;
}

uint8_t OV2640_ReadResetLevel(void)
{
  return (HAL_GPIO_ReadPin(OV2640_RESET_PORT, OV2640_RESET_PIN) == GPIO_PIN_SET) ? 1U : 0U;
}

uint8_t OV2640_ReadPwdnLevel(void)
{
#if (OV2640_USE_PWDN_PIN != 0U)
  return (HAL_GPIO_ReadPin(OV2640_PWDN_PORT, OV2640_PWDN_PIN) == GPIO_PIN_SET) ? 1U : 0U;
#else
  return 0U;
#endif
}

uint8_t OV2640_ProbeWriteAck(void)
{
  uint8_t ack;

  sccb_start();
  ack = sccb_write_byte(OV2640_SCCB_ID);
  sccb_stop();

  return ack;
}

uint8_t OV2640_ProbeReadAck(void)
{
  uint8_t ack;

  sccb_start();
  ack = sccb_write_byte(OV2640_SCCB_ID | 0x01U);
  sccb_stop();

  return ack;
}

uint8_t OV2640_ProbeAddressAck(uint8_t addr7, uint8_t read)
{
  uint8_t ack;

  sccb_start();
  ack = sccb_write_byte((uint8_t)((addr7 << 1) | (read ? 0x01U : 0x00U)));
  sccb_stop();

  return ack;
}

uint8_t OV2640_ProbeSwappedWriteAck(void)
{
  uint8_t ack;
  uint8_t data = OV2640_SCCB_ID;
  uint16_t swapped_scl_pin = OV2640_SCCB_SDA_PIN;
  uint16_t swapped_sda_pin = OV2640_SCCB_SCL_PIN;
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = swapped_scl_pin | swapped_sda_pin;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(OV2640_SCCB_PORT, &gpio);

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_SET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin, GPIO_PIN_RESET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_RESET);

  for (uint8_t i = 0U; i < 8U; ++i)
  {
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin,
                      (data & 0x80U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_SET);
    sccb_delay();
    HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_RESET);
    data <<= 1;
  }

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin, GPIO_PIN_SET);
  gpio.Pin = swapped_sda_pin;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(OV2640_SCCB_PORT, &gpio);

  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_SET);
  sccb_delay();
  ack = (HAL_GPIO_ReadPin(OV2640_SCCB_PORT, swapped_sda_pin) == GPIO_PIN_RESET) ? 1U : 0U;
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_RESET);

  gpio.Pin = swapped_sda_pin;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(OV2640_SCCB_PORT, &gpio);

  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin, GPIO_PIN_RESET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_scl_pin, GPIO_PIN_SET);
  sccb_delay();
  HAL_GPIO_WritePin(OV2640_SCCB_PORT, swapped_sda_pin, GPIO_PIN_SET);
  sccb_delay();

  OV2640_SCCB_GPIO_Init();

  return ack;
}
