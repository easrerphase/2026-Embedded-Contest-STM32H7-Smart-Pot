#include "qspi_ai_flash.h"
#include "quadspi.h"

#define W25_CMD_WRITE_ENABLE          0x06U
#define W25_CMD_READ_STATUS_REG1      0x05U
#define W25_CMD_READ_STATUS_REG3      0x15U
#define W25_CMD_READ_JEDEC_ID         0x9FU
#define W25_CMD_ENTER_4BYTE_ADDR      0xB7U
#define W25_CMD_READ_DATA             0x03U
#define W25_CMD_FAST_READ_DATA        0x0BU
#define W25_CMD_PAGE_PROGRAM          0x02U
#define W25_CMD_SECTOR_ERASE          0x20U

#define W25_SR1_WIP                   0x01U
#define W25_SR1_WEL                   0x02U
#define W25_SR3_ADS                   0x01U

#define QSPI_AI_FLASH_TIMEOUT_MS      5000U
#define QSPI_AI_FLASH_PAGE_BYTES      256U
#define QSPI_AI_FLASH_SECTOR_BYTES    4096U
#define QSPI_AI_FLASH_VERIFY_BYTES    32U

static uint8_t qspi_ai_flash_command(uint8_t instruction,
                                     uint32_t address,
                                     uint32_t address_mode,
                                     uint32_t address_size,
                                     uint32_t data_mode,
                                     uint32_t data_len);
static uint8_t qspi_ai_flash_read_status(uint8_t instruction, uint8_t *status);
static uint8_t qspi_ai_flash_write_enable(void);
static uint8_t qspi_ai_flash_wait_ready(uint32_t timeout_ms);
static uint8_t qspi_ai_flash_enable_4byte_address(void);
static uint8_t qspi_ai_flash_enter_memory_mapped(void);
static uint8_t qspi_ai_flash_read(uint32_t address, uint8_t *buf, uint32_t len);
static uint8_t qspi_ai_flash_write_page(uint32_t address, const uint8_t *buf, uint32_t len);
static uint8_t qspi_ai_flash_erase_sector(uint32_t address);
static uint8_t qspi_ai_flash_matches(uint32_t offset, const uint8_t *data, uint32_t len);
static uint8_t qspi_ai_flash_program(uint32_t offset, const uint8_t *data, uint32_t len);

uint8_t QSPIAIFlash_InitMemoryMapped(void)
{
  uint8_t id[3] = {0U};

  if (QSPIAIFlash_ReadJedecID(id) == 0U)
  {
    return 0U;
  }

  if ((id[0] != 0xEFU) || (id[1] != 0x40U) || (id[2] < 0x19U))
  {
    return 0U;
  }

  if (qspi_ai_flash_enable_4byte_address() == 0U)
  {
    return 0U;
  }

  return qspi_ai_flash_enter_memory_mapped();
}

uint8_t QSPIAIFlash_PrepareWeightsMemoryMapped(const void *weights,
                                               uint32_t size,
                                               uint32_t offset,
                                               uint8_t auto_program)
{
  uint8_t id[3] = {0U};
  const uint8_t *weight_bytes = (const uint8_t *)weights;
  uint32_t probe_len;

  if ((weight_bytes == NULL) || (size == 0U))
  {
    return 0U;
  }

  if (QSPIAIFlash_ReadJedecID(id) == 0U)
  {
    return 0U;
  }

  if ((id[0] != 0xEFU) || (id[1] != 0x40U) || (id[2] < 0x19U))
  {
    return 0U;
  }

  if (qspi_ai_flash_enable_4byte_address() == 0U)
  {
    return 0U;
  }

  probe_len = (size < QSPI_AI_FLASH_VERIFY_BYTES) ? size : QSPI_AI_FLASH_VERIFY_BYTES;
  if (qspi_ai_flash_matches(offset, weight_bytes, probe_len) == 0U)
  {
    if (auto_program == 0U)
    {
      return 0U;
    }

    if (qspi_ai_flash_program(offset, weight_bytes, size) == 0U)
    {
      return 0U;
    }

    if (qspi_ai_flash_matches(offset, weight_bytes, probe_len) == 0U)
    {
      return 0U;
    }
  }

  return qspi_ai_flash_enter_memory_mapped();
}

uint8_t QSPIAIFlash_BeginIndirect(void)
{
  uint8_t id[3] = {0U};

  if (QSPIAIFlash_ReadJedecID(id) == 0U)
  {
    return 0U;
  }

  if ((id[0] != 0xEFU) || (id[1] != 0x40U) || (id[2] < 0x19U))
  {
    return 0U;
  }

  return qspi_ai_flash_enable_4byte_address();
}

uint8_t QSPIAIFlash_EraseRange(uint32_t offset, uint32_t size)
{
  uint32_t end = offset + size;
  uint32_t sector = offset - (offset % QSPI_AI_FLASH_SECTOR_BYTES);

  if ((size == 0U) || (end < offset))
  {
    return 0U;
  }

  while (sector < end)
  {
    if (qspi_ai_flash_erase_sector(sector) == 0U)
    {
      return 0U;
    }
    sector += QSPI_AI_FLASH_SECTOR_BYTES;
  }

  return 1U;
}

uint8_t QSPIAIFlash_Write(uint32_t offset, const uint8_t *data, uint32_t len)
{
  uint32_t pos = 0U;

  if ((data == NULL) || (len == 0U))
  {
    return 0U;
  }

  while (pos < len)
  {
    uint32_t address = offset + pos;
    uint32_t page_space = QSPI_AI_FLASH_PAGE_BYTES - (address % QSPI_AI_FLASH_PAGE_BYTES);
    uint32_t chunk = len - pos;

    if (chunk > page_space)
    {
      chunk = page_space;
    }
    if (chunk > QSPI_AI_FLASH_PAGE_BYTES)
    {
      chunk = QSPI_AI_FLASH_PAGE_BYTES;
    }

    if (qspi_ai_flash_write_page(address, &data[pos], chunk) == 0U)
    {
      return 0U;
    }

    pos += chunk;
  }

  return 1U;
}

uint8_t QSPIAIFlash_Read(uint32_t offset, uint8_t *data, uint32_t len)
{
  return qspi_ai_flash_read(offset, data, len);
}

uint8_t QSPIAIFlash_ReadJedecID(uint8_t id[3])
{
  if (id == NULL)
  {
    return 0U;
  }

  if (qspi_ai_flash_command(W25_CMD_READ_JEDEC_ID,
                            0U,
                            QSPI_ADDRESS_NONE,
                            QSPI_ADDRESS_8_BITS,
                            QSPI_DATA_1_LINE,
                            3U) == 0U)
  {
    return 0U;
  }

  return (HAL_QSPI_Receive(&hqspi, id, 1000U) == HAL_OK) ? 1U : 0U;
}

uint8_t QSPIAIFlash_ReadStatus1(uint8_t *status)
{
  return qspi_ai_flash_read_status(W25_CMD_READ_STATUS_REG1, status);
}

uint8_t QSPIAIFlash_ReadStatus3(uint8_t *status)
{
  return qspi_ai_flash_read_status(W25_CMD_READ_STATUS_REG3, status);
}

static uint8_t qspi_ai_flash_command(uint8_t instruction,
                                     uint32_t address,
                                     uint32_t address_mode,
                                     uint32_t address_size,
                                     uint32_t data_mode,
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
  cmd.DummyCycles = 0U;
  cmd.NbData = data_len;
  cmd.DdrMode = QSPI_DDR_MODE_DISABLE;
  cmd.DdrHoldHalfCycle = QSPI_DDR_HHC_ANALOG_DELAY;
  cmd.SIOOMode = QSPI_SIOO_INST_EVERY_CMD;

  return (HAL_QSPI_Command(&hqspi, &cmd, 1000U) == HAL_OK) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_read_status(uint8_t instruction, uint8_t *status)
{
  if (status == NULL)
  {
    return 0U;
  }

  if (qspi_ai_flash_command(instruction,
                            0U,
                            QSPI_ADDRESS_NONE,
                            QSPI_ADDRESS_8_BITS,
                            QSPI_DATA_1_LINE,
                            1U) == 0U)
  {
    return 0U;
  }

  return (HAL_QSPI_Receive(&hqspi, status, 1000U) == HAL_OK) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_write_enable(void)
{
  uint8_t status = 0U;

  if (qspi_ai_flash_command(W25_CMD_WRITE_ENABLE,
                            0U,
                            QSPI_ADDRESS_NONE,
                            QSPI_ADDRESS_8_BITS,
                            QSPI_DATA_NONE,
                            0U) == 0U)
  {
    return 0U;
  }

  if (QSPIAIFlash_ReadStatus1(&status) == 0U)
  {
    return 0U;
  }

  return ((status & W25_SR1_WEL) != 0U) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_wait_ready(uint32_t timeout_ms)
{
  uint32_t tickstart = HAL_GetTick();
  uint8_t status = 0U;

  do
  {
    if (QSPIAIFlash_ReadStatus1(&status) == 0U)
    {
      return 0U;
    }
    if ((status & W25_SR1_WIP) == 0U)
    {
      return 1U;
    }
  } while ((HAL_GetTick() - tickstart) < timeout_ms);

  return 0U;
}

static uint8_t qspi_ai_flash_enable_4byte_address(void)
{
  uint8_t status3 = 0U;

  if (qspi_ai_flash_write_enable() == 0U)
  {
    return 0U;
  }

  if (qspi_ai_flash_command(W25_CMD_ENTER_4BYTE_ADDR,
                            0U,
                            QSPI_ADDRESS_NONE,
                            QSPI_ADDRESS_8_BITS,
                            QSPI_DATA_NONE,
                            0U) == 0U)
  {
    return 0U;
  }

  if (qspi_ai_flash_wait_ready(QSPI_AI_FLASH_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }

  if (QSPIAIFlash_ReadStatus3(&status3) == 0U)
  {
    return 0U;
  }

  return ((status3 & W25_SR3_ADS) != 0U) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_enter_memory_mapped(void)
{
  QSPI_CommandTypeDef cmd = {0};
  QSPI_MemoryMappedTypeDef cfg = {0};

  cmd.InstructionMode = QSPI_INSTRUCTION_1_LINE;
  cmd.Instruction = W25_CMD_FAST_READ_DATA;
  cmd.AddressMode = QSPI_ADDRESS_1_LINE;
  cmd.AddressSize = QSPI_ADDRESS_32_BITS;
  cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
  cmd.DataMode = QSPI_DATA_1_LINE;
  cmd.DummyCycles = 8U;
  cmd.DdrMode = QSPI_DDR_MODE_DISABLE;
  cmd.DdrHoldHalfCycle = QSPI_DDR_HHC_ANALOG_DELAY;
  cmd.SIOOMode = QSPI_SIOO_INST_EVERY_CMD;

  cfg.TimeOutActivation = QSPI_TIMEOUT_COUNTER_DISABLE;
  cfg.TimeOutPeriod = 0U;

  return (HAL_QSPI_MemoryMapped(&hqspi, &cmd, &cfg) == HAL_OK) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_read(uint32_t address, uint8_t *buf, uint32_t len)
{
  if ((buf == NULL) || (len == 0U))
  {
    return 0U;
  }

  if (qspi_ai_flash_command(W25_CMD_READ_DATA,
                            address,
                            QSPI_ADDRESS_1_LINE,
                            QSPI_ADDRESS_32_BITS,
                            QSPI_DATA_1_LINE,
                            len) == 0U)
  {
    return 0U;
  }

  return (HAL_QSPI_Receive(&hqspi, buf, QSPI_AI_FLASH_TIMEOUT_MS) == HAL_OK) ? 1U : 0U;
}

static uint8_t qspi_ai_flash_write_page(uint32_t address, const uint8_t *buf, uint32_t len)
{
  uint32_t page_space;

  if ((buf == NULL) || (len == 0U))
  {
    return 0U;
  }

  page_space = QSPI_AI_FLASH_PAGE_BYTES - (address % QSPI_AI_FLASH_PAGE_BYTES);
  if (len > page_space)
  {
    return 0U;
  }

  if (qspi_ai_flash_write_enable() == 0U)
  {
    return 0U;
  }

  if (qspi_ai_flash_command(W25_CMD_PAGE_PROGRAM,
                            address,
                            QSPI_ADDRESS_1_LINE,
                            QSPI_ADDRESS_32_BITS,
                            QSPI_DATA_1_LINE,
                            len) == 0U)
  {
    return 0U;
  }

  if (HAL_QSPI_Transmit(&hqspi, (uint8_t *)buf, QSPI_AI_FLASH_TIMEOUT_MS) != HAL_OK)
  {
    return 0U;
  }

  return qspi_ai_flash_wait_ready(QSPI_AI_FLASH_TIMEOUT_MS);
}

static uint8_t qspi_ai_flash_erase_sector(uint32_t address)
{
  if (qspi_ai_flash_write_enable() == 0U)
  {
    return 0U;
  }

  if (qspi_ai_flash_command(W25_CMD_SECTOR_ERASE,
                            address,
                            QSPI_ADDRESS_1_LINE,
                            QSPI_ADDRESS_32_BITS,
                            QSPI_DATA_NONE,
                            0U) == 0U)
  {
    return 0U;
  }

  return qspi_ai_flash_wait_ready(QSPI_AI_FLASH_TIMEOUT_MS);
}

static uint8_t qspi_ai_flash_matches(uint32_t offset, const uint8_t *data, uint32_t len)
{
  uint8_t buf[QSPI_AI_FLASH_VERIFY_BYTES];

  if ((data == NULL) || (len == 0U) || (len > QSPI_AI_FLASH_VERIFY_BYTES))
  {
    return 0U;
  }

  if (qspi_ai_flash_read(offset, buf, len) == 0U)
  {
    return 0U;
  }

  for (uint32_t i = 0U; i < len; ++i)
  {
    if (buf[i] != data[i])
    {
      return 0U;
    }
  }

  return 1U;
}

static uint8_t qspi_ai_flash_program(uint32_t offset, const uint8_t *data, uint32_t len)
{
  uint32_t end = offset + len;
  uint32_t sector = offset - (offset % QSPI_AI_FLASH_SECTOR_BYTES);
  uint32_t pos = 0U;

  if ((data == NULL) || (len == 0U) || (end < offset))
  {
    return 0U;
  }

  while (sector < end)
  {
    if (qspi_ai_flash_erase_sector(sector) == 0U)
    {
      return 0U;
    }
    sector += QSPI_AI_FLASH_SECTOR_BYTES;
  }

  while (pos < len)
  {
    uint32_t address = offset + pos;
    uint32_t page_space = QSPI_AI_FLASH_PAGE_BYTES - (address % QSPI_AI_FLASH_PAGE_BYTES);
    uint32_t chunk = len - pos;

    if (chunk > page_space)
    {
      chunk = page_space;
    }
    if (chunk > QSPI_AI_FLASH_PAGE_BYTES)
    {
      chunk = QSPI_AI_FLASH_PAGE_BYTES;
    }

    if (qspi_ai_flash_write_page(address, &data[pos], chunk) == 0U)
    {
      return 0U;
    }

    pos += chunk;
  }

  return 1U;
}
