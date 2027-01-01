#include "qspi_flash_test.h"

#include "quadspi.h"
#include "usart.h"

#include <stddef.h>

#define QSPI_FLASH_TEST_ADDR              (0x01FFF000UL)
#define QSPI_FLASH_TEST_BYTES             8U
#define QSPI_FLASH_PAGE_BYTES             256U
#define QSPI_FLASH_READY_TIMEOUT_MS       1000U

#define W25_CMD_WRITE_ENABLE              0x06U
#define W25_CMD_READ_STATUS_REG1          0x05U
#define W25_CMD_READ_MFG_DEVICE_ID        0x90U
#define W25_CMD_READ_JEDEC_ID             0x9FU
#define W25_CMD_ENTER_4BYTE_ADDR          0xB7U
#define W25_CMD_READ_DATA                 0x03U
#define W25_CMD_PAGE_PROGRAM              0x02U
#define W25_CMD_SECTOR_ERASE              0x20U

static void qspi_test_send_text(const char *text);
static void qspi_test_send_hex8(uint8_t value);
static void qspi_test_send_hex16(uint16_t value);
static void qspi_test_send_hex24(uint32_t value);
static void qspi_test_send_hex32(uint32_t value);
static void qspi_test_send_buffer(const uint8_t *buf, uint32_t len);

static HAL_StatusTypeDef qspi_test_command(uint8_t instruction,
                                           uint32_t address,
                                           uint32_t address_mode,
                                           uint32_t address_size,
                                           uint32_t data_mode,
                                           uint32_t dummy_cycles,
                                           uint32_t data_len);
static HAL_StatusTypeDef qspi_test_read_status1(uint8_t *value);
static HAL_StatusTypeDef qspi_test_wait_ready(uint32_t timeout_ms);
static HAL_StatusTypeDef qspi_test_write_enable(void);
static HAL_StatusTypeDef qspi_test_enter_4byte_address_mode(void);
static HAL_StatusTypeDef qspi_test_read_id90(uint16_t *flash_id);
static HAL_StatusTypeDef qspi_test_read_jedec_id(uint32_t *jedec_id);
static HAL_StatusTypeDef qspi_test_read(uint32_t address, uint8_t *buf, uint32_t len);
static HAL_StatusTypeDef qspi_test_write_page(uint32_t address, const uint8_t *buf, uint32_t len);
static HAL_StatusTypeDef qspi_test_erase_sector(uint32_t address);
static uint8_t qspi_test_buffer_all(const uint8_t *buf, uint32_t len, uint8_t value);
static uint8_t qspi_test_buffer_equal(const uint8_t *lhs, const uint8_t *rhs, uint32_t len);

uint8_t QSPIFlash_TestRun(void)
{
  uint16_t flash_id90 = 0U;
  uint32_t jedec_id = 0U;
  uint8_t write_buf[QSPI_FLASH_TEST_BYTES] = {0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U};
  uint8_t read_buf[QSPI_FLASH_TEST_BYTES] = {0U};

  qspi_test_send_text("qspi flash test begin\r\n");
  qspi_test_send_text("qspi cfg prescaler=");
  qspi_test_send_hex32(hqspi.Init.ClockPrescaler);
  qspi_test_send_text(" flash_size=");
  qspi_test_send_hex32(hqspi.Init.FlashSize);
  qspi_test_send_text(" clk_mode=");
  qspi_test_send_hex32(hqspi.Init.ClockMode);
  qspi_test_send_text("\r\n");

  if (qspi_test_read_id90(&flash_id90) != HAL_OK)
  {
    qspi_test_send_text("qspi read id90 fail\r\n");
    return 0U;
  }

  if (qspi_test_read_jedec_id(&jedec_id) != HAL_OK)
  {
    qspi_test_send_text("qspi read jedec fail\r\n");
    return 0U;
  }

  qspi_test_send_text("qspi flash id90=0x");
  qspi_test_send_hex16(flash_id90);
  qspi_test_send_text(" jedec=0x");
  qspi_test_send_hex24(jedec_id);
  qspi_test_send_text("\r\n");

  if (qspi_test_enter_4byte_address_mode() != HAL_OK)
  {
    qspi_test_send_text("qspi enter 4byte fail\r\n");
    return 0U;
  }

  qspi_test_send_text("qspi erase addr=0x");
  qspi_test_send_hex32(QSPI_FLASH_TEST_ADDR);
  qspi_test_send_text("\r\n");
  if (qspi_test_erase_sector(QSPI_FLASH_TEST_ADDR) != HAL_OK)
  {
    qspi_test_send_text("qspi erase fail\r\n");
    return 0U;
  }

  if (qspi_test_read(QSPI_FLASH_TEST_ADDR, read_buf, QSPI_FLASH_TEST_BYTES) != HAL_OK)
  {
    qspi_test_send_text("qspi read after erase fail\r\n");
    return 0U;
  }

  qspi_test_send_text("qspi read after erase=");
  qspi_test_send_buffer(read_buf, QSPI_FLASH_TEST_BYTES);
  qspi_test_send_text("\r\n");
  if (qspi_test_buffer_all(read_buf, QSPI_FLASH_TEST_BYTES, 0xFFU) == 0U)
  {
    qspi_test_send_text("qspi erase verify fail\r\n");
    return 0U;
  }

  if (qspi_test_write_page(QSPI_FLASH_TEST_ADDR, write_buf, QSPI_FLASH_TEST_BYTES) != HAL_OK)
  {
    qspi_test_send_text("qspi write fail\r\n");
    return 0U;
  }

  if (qspi_test_read(QSPI_FLASH_TEST_ADDR, read_buf, QSPI_FLASH_TEST_BYTES) != HAL_OK)
  {
    qspi_test_send_text("qspi read after write fail\r\n");
    return 0U;
  }

  qspi_test_send_text("qspi read after write=");
  qspi_test_send_buffer(read_buf, QSPI_FLASH_TEST_BYTES);
  qspi_test_send_text("\r\n");
  if (qspi_test_buffer_equal(read_buf, write_buf, QSPI_FLASH_TEST_BYTES) == 0U)
  {
    qspi_test_send_text("qspi write verify fail\r\n");
    return 0U;
  }

  qspi_test_send_text("qspi flash test pass\r\n");
  return 1U;
}

static void qspi_test_send_text(const char *text)
{
  uint16_t len = 0U;

  if ((text == NULL) || (huart1.Instance != USART1))
  {
    return;
  }

  while ((text[len] != '\0') && (len < 255U))
  {
    ++len;
  }

  if (len != 0U)
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)text, len, 1000U);
  }
}

static void qspi_test_send_hex8(uint8_t value)
{
  static const char hex[] = "0123456789ABCDEF";
  char text[2];

  text[0] = hex[(value >> 4) & 0x0FU];
  text[1] = hex[value & 0x0FU];
  (void)HAL_UART_Transmit(&huart1, (uint8_t *)text, 2U, 1000U);
}

static void qspi_test_send_hex16(uint16_t value)
{
  qspi_test_send_hex8((uint8_t)((value >> 8) & 0xFFU));
  qspi_test_send_hex8((uint8_t)(value & 0xFFU));
}

static void qspi_test_send_hex24(uint32_t value)
{
  qspi_test_send_hex8((uint8_t)((value >> 16) & 0xFFU));
  qspi_test_send_hex8((uint8_t)((value >> 8) & 0xFFU));
  qspi_test_send_hex8((uint8_t)(value & 0xFFU));
}

static void qspi_test_send_hex32(uint32_t value)
{
  qspi_test_send_hex8((uint8_t)((value >> 24) & 0xFFU));
  qspi_test_send_hex8((uint8_t)((value >> 16) & 0xFFU));
  qspi_test_send_hex8((uint8_t)((value >> 8) & 0xFFU));
  qspi_test_send_hex8((uint8_t)(value & 0xFFU));
}

static void qspi_test_send_buffer(const uint8_t *buf, uint32_t len)
{
  uint32_t i;

  if (buf == NULL)
  {
    return;
  }

  for (i = 0U; i < len; ++i)
  {
    if (i != 0U)
    {
      qspi_test_send_text(" ");
    }
    qspi_test_send_hex8(buf[i]);
  }
}

static HAL_StatusTypeDef qspi_test_command(uint8_t instruction,
                                           uint32_t address,
                                           uint32_t address_mode,
                                           uint32_t address_size,
                                           uint32_t data_mode,
                                           uint32_t dummy_cycles,
                                           uint32_t data_len)
{
  QSPI_CommandTypeDef cmd = {0};

  cmd.InstructionMode = QSPI_INSTRUCTION_1_LINE;
  cmd.Instruction = instruction;
  cmd.AddressMode = address_mode;
  cmd.AddressSize = address_size;
  cmd.Address = address;
  cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
  cmd.DataMode = data_mode;
  cmd.DummyCycles = dummy_cycles;
  cmd.NbData = data_len;
  cmd.DdrMode = QSPI_DDR_MODE_DISABLE;
  cmd.DdrHoldHalfCycle = QSPI_DDR_HHC_ANALOG_DELAY;
  cmd.SIOOMode = QSPI_SIOO_INST_EVERY_CMD;

  return HAL_QSPI_Command(&hqspi, &cmd, 1000U);
}

static HAL_StatusTypeDef qspi_test_read_status1(uint8_t *value)
{
  HAL_StatusTypeDef status;

  if (value == NULL)
  {
    return HAL_ERROR;
  }

  status = qspi_test_command(W25_CMD_READ_STATUS_REG1,
                             0U,
                             QSPI_ADDRESS_NONE,
                             QSPI_ADDRESS_8_BITS,
                             QSPI_DATA_1_LINE,
                             0U,
                             1U);
  if (status != HAL_OK)
  {
    return status;
  }

  return HAL_QSPI_Receive(&hqspi, value, 1000U);
}

static HAL_StatusTypeDef qspi_test_wait_ready(uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();
  uint8_t status = 0U;

  do
  {
    if (qspi_test_read_status1(&status) != HAL_OK)
    {
      return HAL_ERROR;
    }

    if ((status & 0x01U) == 0U)
    {
      return HAL_OK;
    }
  } while ((HAL_GetTick() - start) < timeout_ms);

  return HAL_TIMEOUT;
}

static HAL_StatusTypeDef qspi_test_write_enable(void)
{
  return qspi_test_command(W25_CMD_WRITE_ENABLE,
                           0U,
                           QSPI_ADDRESS_NONE,
                           QSPI_ADDRESS_8_BITS,
                           QSPI_DATA_NONE,
                           0U,
                           0U);
}

static HAL_StatusTypeDef qspi_test_enter_4byte_address_mode(void)
{
  HAL_StatusTypeDef status = qspi_test_write_enable();

  if (status != HAL_OK)
  {
    return status;
  }

  status = qspi_test_command(W25_CMD_ENTER_4BYTE_ADDR,
                             0U,
                             QSPI_ADDRESS_NONE,
                             QSPI_ADDRESS_8_BITS,
                             QSPI_DATA_NONE,
                             0U,
                             0U);
  if (status != HAL_OK)
  {
    return status;
  }

  return qspi_test_wait_ready(QSPI_FLASH_READY_TIMEOUT_MS);
}

static HAL_StatusTypeDef qspi_test_read_id90(uint16_t *flash_id)
{
  HAL_StatusTypeDef status;
  uint8_t buf[2] = {0U, 0U};

  if (flash_id == NULL)
  {
    return HAL_ERROR;
  }

  status = qspi_test_command(W25_CMD_READ_MFG_DEVICE_ID,
                             0U,
                             QSPI_ADDRESS_1_LINE,
                             QSPI_ADDRESS_24_BITS,
                             QSPI_DATA_1_LINE,
                             0U,
                             2U);
  if (status != HAL_OK)
  {
    return status;
  }

  status = HAL_QSPI_Receive(&hqspi, buf, 1000U);
  if (status != HAL_OK)
  {
    return status;
  }

  *flash_id = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
  return HAL_OK;
}

static HAL_StatusTypeDef qspi_test_read_jedec_id(uint32_t *jedec_id)
{
  HAL_StatusTypeDef status;
  uint8_t buf[3] = {0U, 0U, 0U};

  if (jedec_id == NULL)
  {
    return HAL_ERROR;
  }

  status = qspi_test_command(W25_CMD_READ_JEDEC_ID,
                             0U,
                             QSPI_ADDRESS_NONE,
                             QSPI_ADDRESS_8_BITS,
                             QSPI_DATA_1_LINE,
                             0U,
                             3U);
  if (status != HAL_OK)
  {
    return status;
  }

  status = HAL_QSPI_Receive(&hqspi, buf, 1000U);
  if (status != HAL_OK)
  {
    return status;
  }

  *jedec_id = ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | buf[2];
  return HAL_OK;
}

static HAL_StatusTypeDef qspi_test_read(uint32_t address, uint8_t *buf, uint32_t len)
{
  HAL_StatusTypeDef status;

  if ((buf == NULL) || (len == 0U))
  {
    return HAL_ERROR;
  }

  status = qspi_test_command(W25_CMD_READ_DATA,
                             address,
                             QSPI_ADDRESS_1_LINE,
                             QSPI_ADDRESS_32_BITS,
                             QSPI_DATA_1_LINE,
                             0U,
                             len);
  if (status != HAL_OK)
  {
    return status;
  }

  return HAL_QSPI_Receive(&hqspi, buf, 1000U);
}

static HAL_StatusTypeDef qspi_test_write_page(uint32_t address, const uint8_t *buf, uint32_t len)
{
  HAL_StatusTypeDef status;
  uint32_t page_space;

  if ((buf == NULL) || (len == 0U))
  {
    return HAL_ERROR;
  }

  page_space = QSPI_FLASH_PAGE_BYTES - (address % QSPI_FLASH_PAGE_BYTES);
  if (len > page_space)
  {
    return HAL_ERROR;
  }

  status = qspi_test_write_enable();
  if (status != HAL_OK)
  {
    return status;
  }

  status = qspi_test_command(W25_CMD_PAGE_PROGRAM,
                             address,
                             QSPI_ADDRESS_1_LINE,
                             QSPI_ADDRESS_32_BITS,
                             QSPI_DATA_1_LINE,
                             0U,
                             len);
  if (status != HAL_OK)
  {
    return status;
  }

  status = HAL_QSPI_Transmit(&hqspi, (uint8_t *)buf, 1000U);
  if (status != HAL_OK)
  {
    return status;
  }

  return qspi_test_wait_ready(QSPI_FLASH_READY_TIMEOUT_MS);
}

static HAL_StatusTypeDef qspi_test_erase_sector(uint32_t address)
{
  HAL_StatusTypeDef status = qspi_test_write_enable();

  if (status != HAL_OK)
  {
    return status;
  }

  status = qspi_test_command(W25_CMD_SECTOR_ERASE,
                             address,
                             QSPI_ADDRESS_1_LINE,
                             QSPI_ADDRESS_32_BITS,
                             QSPI_DATA_NONE,
                             0U,
                             0U);
  if (status != HAL_OK)
  {
    return status;
  }

  return qspi_test_wait_ready(QSPI_FLASH_READY_TIMEOUT_MS);
}

static uint8_t qspi_test_buffer_all(const uint8_t *buf, uint32_t len, uint8_t value)
{
  uint32_t i;

  if (buf == NULL)
  {
    return 0U;
  }

  for (i = 0U; i < len; ++i)
  {
    if (buf[i] != value)
    {
      return 0U;
    }
  }

  return 1U;
}

static uint8_t qspi_test_buffer_equal(const uint8_t *lhs, const uint8_t *rhs, uint32_t len)
{
  uint32_t i;

  if ((lhs == NULL) || (rhs == NULL))
  {
    return 0U;
  }

  for (i = 0U; i < len; ++i)
  {
    if (lhs[i] != rhs[i])
    {
      return 0U;
    }
  }

  return 1U;
}
