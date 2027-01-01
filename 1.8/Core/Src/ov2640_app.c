#include "ov2640_app.h"
#include "ov2640_config.h"
#include "ov2640_sccb.h"
#include "ov2640_tables.h"
#include "app_data.h"
#include "camera_frame_share.h"
#include "leaf_ai_app.h"
#include "dcmi.h"
#include "usart.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"
#include "usbd_cdc.h"

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif

#define OV2640_MID                 0x7FA2U
#define OV2640_PID                 0x2642U
#define OV2640_STREAM_HEADER_SIZE  16U
#define OV2640_ID_RETRY_COUNT      8U

extern USBD_HandleTypeDef hUsbDeviceFS;

static uint8_t app_ready = 0U;
static uint8_t app_init_done = 0U;
static uint8_t disabled_notice_sent = 0U;
static uint8_t capture_stage_notice_sent = 0U;

#if (OV2640_USE_DCMI_DMA != 0U)
extern DCMI_HandleTypeDef hdcmi;

static uint8_t jpeg_buf[OV2640_JPEG_MAX_BYTES] __attribute__((section(".dcmi_dma_buffer"), aligned(32)));
static volatile uint8_t dcmi_frame_done = 0U;
static volatile uint8_t dcmi_error = 0U;
static volatile uint32_t dcmi_vsync_events = 0U;
static volatile uint32_t dcmi_line_events = 0U;
#if (OV2640_SPEED_SWEEP_TEST != 0U)
static const uint8_t speed_clk_table[] = {63U, 95U, 127U, 31U};
static const uint8_t speed_pclk_table[] = {127U, 191U, 255U, 63U};
static uint8_t speed_index = 0U;
#endif
#endif

static void cdc_send_blocking(const uint8_t *buf, uint32_t len);
static void cdc_send_text(const char *text);
static void uart1_send_bytes(const uint8_t *buf, uint16_t len);
static void uart1_send_text(const char *text);
static uint8_t cdc_is_ready(void);
static uint8_t debug_output_is_ready(void);
static void print_clock_status(void);
static void flash_blink_once(void);
static void send_leaf_ai_disease_if_present(const char *name, uint8_t confidence, uint8_t threshold, uint8_t *shown);
static uint8_t get_leaf_ai_summary_class(const LeafAI_Result *result, uint8_t *score);
static void run_leaf_ai_on_jpeg(const uint8_t *jpeg, uint32_t len, uint32_t frame_id);
static void run_leaf_ai_decode_test_on_jpeg(const uint8_t *jpeg, uint32_t len);
static void write_table(const uint8_t table[][2], uint32_t count);
static void set_output_size(uint16_t width, uint16_t height);
static void set_output_speed(uint8_t clk_div, uint8_t pclk_div);
static void apply_jpeg_quality(void);
static void apply_image_orientation(void);
static void print_orientation_reg(const char *tag);
static void send_u16_hex(uint16_t value);
static void send_u8_hex(uint8_t value);
static void send_u8_dec(uint8_t value);
static void send_u32_hex(uint32_t value);
static void send_u16_dec(uint16_t value);
static void send_u32_dec(uint32_t value);
static void send_buffer_preview(const uint8_t *buf, uint32_t len, uint32_t preview_len);
static void apply_current_output_speed(void);
static uint8_t read_id_with_retry(uint16_t *mid, uint16_t *pid);
static uint8_t camera_power_on_until_ack(void);
static uint8_t run_gpio_poll_test(void);
static uint8_t wait_for_frame_boundary(void);
static uint8_t wait_signal_level(GPIO_TypeDef *port, uint16_t pin, uint8_t high_level, uint32_t timeout_ms);
static uint8_t wait_pclk_edge(GPIO_PinState state, uint32_t timeout_ms);
static uint8_t read_parallel_byte(void);

#if (OV2640_USE_DCMI_DMA != 0U)
static uint8_t capture_jpeg(uint32_t *jpeg_offset, uint32_t *jpeg_len);
static uint8_t find_jpeg(const uint8_t *buf, uint32_t len, uint32_t *offset, uint32_t *jpeg_len);
static void send_jpeg_header(uint16_t width, uint16_t height, uint32_t payload_len, uint16_t seq);
static void invalidate_dcache_by_addr(void *addr, uint32_t len);
static void clean_invalidate_dcache_by_addr(void *addr, uint32_t len);
static void reset_dcmi_capture_state(void);
static uint8_t start_dcmi_dma_capture(uint32_t word_count);
static void stop_dcmi_dma_capture(void);
static void print_capture_status(const char *tag);
static void print_dcmi_event_counters(void);
static void probe_dcmi_sync_pins(void);
static void configure_dcmi_sync_pin_input(GPIO_TypeDef *port, uint16_t pin);
static uint32_t count_pin_edges_fast(GPIO_TypeDef *port, uint16_t pin, uint32_t samples);
static void print_ov2640_timing_regs(void);
#endif

#if (OV2640_CAPTURE_TRACE != 0U)
#define OV2640_TRACE_TEXT(text) cdc_send_text(text)
#else
#define OV2640_TRACE_TEXT(text) ((void)0)
#endif

void OV2640_App_Init(void)
{
  uint16_t mid;
  uint16_t pid;

  if (debug_output_is_ready() == 0U)
  {
    return;
  }

  app_init_done = 1U;

  cdc_send_text("ov init start\r\n");
  print_clock_status();

#if (OV2640_VERBOSE_DEBUG != 0U)
  cdc_send_text("ov step 1: cdc configured\r\n");
#endif

#if (OV2640_CDC_ONLY_TEST != 0U)
  app_ready = 0U;
  cdc_send_text("cdc only test mode\r\n");
  return;
#endif

  OV2640_SCCB_GPIO_Init();
#if (OV2640_VERBOSE_DEBUG != 0U)
  cdc_send_text("ov step 2: gpio init\r\n");
#endif
  OV2640_Reset_PowerOn();
#if (OV2640_VERBOSE_DEBUG != 0U)
  cdc_send_text("sccb self=0x");
  send_u8_hex(OV2640_SCCB_LineSelfTest());
  cdc_send_text("\r\n");
  cdc_send_text("sccb idle scl=");
  send_u8_dec(OV2640_ReadSclLevel());
  cdc_send_text(" sda=");
  send_u8_dec(OV2640_ReadSdaLevel());
  cdc_send_text(" rst=");
  send_u8_dec(OV2640_ReadResetLevel());
  cdc_send_text(" pwdn=");
  send_u8_dec(OV2640_ReadPwdnLevel());
  cdc_send_text("\r\n");
  cdc_send_text("ov step 3: reset\r\n");
  cdc_send_text("sccb after reset scl=");
  send_u8_dec(OV2640_ReadSclLevel());
  cdc_send_text(" sda=");
  send_u8_dec(OV2640_ReadSdaLevel());
  cdc_send_text(" rst=");
  send_u8_dec(OV2640_ReadResetLevel());
  cdc_send_text(" pwdn=");
  send_u8_dec(OV2640_ReadPwdnLevel());
  cdc_send_text(" ackW=");
  send_u8_dec(OV2640_ProbeWriteAck());
  cdc_send_text("\r\n");
  cdc_send_text("raw before reset mid=");
  send_u16_hex(OV2640_ReadMIDRaw());
  cdc_send_text(" pid=");
  send_u16_hex(OV2640_ReadPIDRaw());
  cdc_send_text("\r\n");
  cdc_send_text("ov step 4: soft reset\r\n");
#endif

  OV2640_SelectBank(0x01U);
  OV2640_WriteReg(0x12U, 0x80U);
  HAL_Delay(50);

#if (OV2640_VERBOSE_DEBUG != 0U)
  cdc_send_text("ov step 5: read id\r\n");
#endif
  mid = OV2640_ReadMID();
  pid = OV2640_ReadPID();

  cdc_send_text("connected\r\n");
#if (OV2640_VERBOSE_DEBUG != 0U)
  cdc_send_text("ov2640 mid=");
  send_u16_hex(mid);
  cdc_send_text(" pid=");
  send_u16_hex(pid);
  cdc_send_text("\r\n");
#endif

#if (OV2640_ID_ONLY_TEST != 0U)
  app_ready = 0U;
  cdc_send_text("ov2640 id only test mode\r\n");
  return;
#endif

  if ((mid != OV2640_MID) || (pid != OV2640_PID))
  {
    cdc_send_text("ov2640 id error mid=");
    send_u16_hex(mid);
    cdc_send_text(" pid=");
    send_u16_hex(pid);
    cdc_send_text("\r\n");
    return;
  }

  write_table(OV2640_INIT_SVGA_CFG, sizeof(OV2640_INIT_SVGA_CFG) / sizeof(OV2640_INIT_SVGA_CFG[0]));
  write_table(OV2640_SET_YUV422_CFG, sizeof(OV2640_SET_YUV422_CFG) / sizeof(OV2640_SET_YUV422_CFG[0]));
#if (OV2640_APPLY_ORIENTATION != 0U)
  apply_image_orientation();
#endif
#if (OV2640_RAW_BUS_TEST == 0U)
  write_table(OV2640_SET_JPEG_CFG, sizeof(OV2640_SET_JPEG_CFG) / sizeof(OV2640_SET_JPEG_CFG[0]));
  apply_jpeg_quality();
#endif
  set_output_size(OV2640_FRAME_WIDTH, OV2640_FRAME_HEIGHT);
  apply_current_output_speed();
#if (OV2640_USE_DCMI_DMA != 0U)
#if (OV2640_VERBOSE_DEBUG != 0U)
  print_ov2640_timing_regs();
#endif
#endif

  app_ready = 1U;
#if (OV2640_RAW_BUS_TEST != 0U)
  cdc_send_text("ov2640 raw bus ready\r\n");
#else
  cdc_send_text("ov2640 jpeg ready\r\n");
#endif
  HAL_Delay(500);
}

void OV2640_App_Run(void)
{
  static uint32_t last_tick = 0U;
  static uint32_t last_init_retry_tick = 0U;

  if ((HAL_GetTick() - last_tick) < OV2640_FRAME_INTERVAL_MS)
  {
    return;
  }
  last_tick = HAL_GetTick();

  if (app_ready == 0U)
  {
    if ((app_init_done == 0U) || ((HAL_GetTick() - last_init_retry_tick) >= 1000U))
    {
      last_init_retry_tick = HAL_GetTick();
      disabled_notice_sent = 0U;
      OV2640_App_Init();
      return;
    }

    if (disabled_notice_sent == 0U)
    {
#if (OV2640_CDC_ONLY_TEST != 0U)
      cdc_send_text("connected\r\n");
#endif
#if (OV2640_ID_ONLY_TEST != 0U)
      cdc_send_text("id test alive\r\n");
#endif
#if (OV2640_USE_DCMI_DMA == 0U)
      cdc_send_text("ov2640 waiting for CubeMX DCMI+DMA config\r\n");
#endif
      disabled_notice_sent = 1U;
    }
    return;
  }

#if (OV2640_USE_DCMI_DMA != 0U)
  {
    static uint16_t seq = 0U;
    static uint8_t discard_frames = OV2640_DISCARD_FRAMES;
    uint32_t offset;
    uint32_t len;
    uint16_t frame_seq;

    if (capture_stage_notice_sent == 0U)
    {
      cdc_send_text("capture loop start\r\n");
      capture_stage_notice_sent = 1U;
    }

#if (OV2640_GPIO_POLL_TEST != 0U)
    if (run_gpio_poll_test() == 0U)
    {
      cdc_send_text("gpio poll fail\r\n");
    }
    return;
#endif

#if (OV2640_SPEED_SWEEP_TEST != 0U)
    apply_current_output_speed();
#endif
    if (capture_jpeg(&offset, &len) != 0U)
    {
#if (OV2640_RAW_BUS_TEST != 0U)
      cdc_send_text("raw capture ok len=");
      send_u32_dec(len);
      cdc_send_text(" head=");
      send_buffer_preview(&jpeg_buf[offset], len, 16U);
      cdc_send_text("\r\n");
#else
      cdc_send_text("jpeg ok len=");
      send_u32_dec(len);
      cdc_send_text("\r\n");
      if (discard_frames != 0U)
      {
        discard_frames--;
        cdc_send_text("discard warmup frame\r\n");
        return;
      }
      flash_blink_once();
      frame_seq = seq++;
#if (LEAF_AI_DECODE_AFTER_SEND_TEST != 0U)
      run_leaf_ai_decode_test_on_jpeg(&jpeg_buf[offset], len);
#elif (LEAF_AI_ENABLE != 0U)
      run_leaf_ai_on_jpeg(&jpeg_buf[offset], len, (uint32_t)frame_seq);
#else
      (void)frame_seq;
#endif
#endif
    }
    else
    {
#if (OV2640_VERBOSE_DEBUG != 0U)
      cdc_send_text("jpeg capture fail\r\n");
      print_capture_status("fail");
#else
      cdc_send_text("capture fail\r\n");
#endif
    }
  }
#endif
}

static void cdc_send_blocking(const uint8_t *buf, uint32_t len)
{
  uint32_t start;

  if (cdc_is_ready() == 0U)
  {
    return;
  }

  while (len != 0U)
  {
    uint16_t chunk = (len > 64U) ? 64U : (uint16_t)len;

    start = HAL_GetTick();
    while (CDC_Transmit_FS((uint8_t *)buf, chunk) == USBD_BUSY)
    {
      if ((HAL_GetTick() - start) > 1000U)
      {
        return;
      }
    }

    start = HAL_GetTick();
    while (1)
    {
      USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
      if ((hcdc == NULL) || (hcdc->TxState == 0U))
      {
        break;
      }
      if ((HAL_GetTick() - start) > 1000U)
      {
        return;
      }
    }

    buf += chunk;
    len -= chunk;
  }
}

static void cdc_send_text(const char *text)
{
  uint32_t len = 0U;

  uart1_send_text(text);

#if (OV2640_CDC_CAMERA_LOG != 0U)
  while (text[len] != '\0')
  {
    ++len;
  }
  cdc_send_blocking((const uint8_t *)text, len);
#else
  (void)len;
#endif
}

static void uart1_send_text(const char *text)
{
#if (OV2640_UART1_CAMERA_LOG != 0U)
  uint16_t len = 0U;

  if ((text == NULL) || (huart1.Instance != USART1))
  {
    return;
  }

  while ((text[len] != '\0') && (len < 255U))
  {
    ++len;
  }

  if (len > 0U)
  {
    uart1_send_bytes((const uint8_t *)text, len);
  }
#else
  (void)text;
#endif
}

static void uart1_send_bytes(const uint8_t *buf, uint16_t len)
{
#if (OV2640_UART1_CAMERA_LOG != 0U)
  if ((buf == NULL) || (len == 0U) || (huart1.Instance != USART1))
  {
    return;
  }

  (void)HAL_UART_Transmit(&huart1, (uint8_t *)buf, len, 1000U);
#else
  (void)buf;
  (void)len;
#endif
}

static uint8_t cdc_is_ready(void)
{
  if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED)
  {
    return 0U;
  }

  if (hUsbDeviceFS.pClassData == NULL)
  {
    return 0U;
  }

  return 1U;
}

static uint8_t debug_output_is_ready(void)
{
#if (OV2640_UART1_CAMERA_LOG != 0U)
  if (huart1.Instance == USART1)
  {
    return 1U;
  }
#endif

  return cdc_is_ready();
}

static void print_clock_status(void)
{
  cdc_send_text("clk sys=");
  send_u32_dec(HAL_RCC_GetSysClockFreq());
  cdc_send_text(" hclk=");
  send_u32_dec(HAL_RCC_GetHCLKFreq());
  cdc_send_text(" pclk1=");
  send_u32_dec(HAL_RCC_GetPCLK1Freq());
  cdc_send_text(" pclk2=");
  send_u32_dec(HAL_RCC_GetPCLK2Freq());
  cdc_send_text(" dcmi_en=");
  send_u8_dec((__HAL_RCC_DCMI_IS_CLK_ENABLED() != 0U) ? 1U : 0U);
  cdc_send_text(" dma1_en=");
  send_u8_dec((__HAL_RCC_DMA1_IS_CLK_ENABLED() != 0U) ? 1U : 0U);
  cdc_send_text("\r\n");
}

static void flash_blink_once(void)
{
#if (OV2640_FLASH_ON_CAPTURE != 0U)
  HAL_GPIO_WritePin(OV2640_FLASH_PORT, OV2640_FLASH_PIN, GPIO_PIN_SET);
  HAL_Delay(30);
  HAL_GPIO_WritePin(OV2640_FLASH_PORT, OV2640_FLASH_PIN, GPIO_PIN_RESET);
#endif
}

static void send_leaf_ai_disease_if_present(const char *name, uint8_t confidence, uint8_t threshold, uint8_t *shown)
{
  if ((name == NULL) || (shown == NULL) || (confidence < threshold))
  {
    return;
  }

  if (*shown != 0U)
  {
    cdc_send_text(" ");
  }

  cdc_send_text(name);
  cdc_send_text("=");
  send_u32_dec((uint32_t)confidence);
  cdc_send_text("%");
  *shown = 1U;
}

static uint8_t get_leaf_ai_summary_class(const LeafAI_Result *result, uint8_t *score)
{
  uint8_t class_id = 0U;
  uint8_t best_score = 0U;

  if ((result == (const LeafAI_Result *)0) || (score == (uint8_t *)0))
  {
    return 0U;
  }

  if (result->confidences[1] >= LEAF_AI_CURL_THRESHOLD)
  {
    class_id = 1U;
    best_score = result->confidences[1];
  }
  if ((result->confidences[2] >= LEAF_AI_DOT_THRESHOLD) &&
      (result->confidences[2] > best_score))
  {
    class_id = 2U;
    best_score = result->confidences[2];
  }
  if ((result->confidences[3] >= LEAF_AI_YELLOW_THRESHOLD) &&
      (result->confidences[3] > best_score))
  {
    class_id = 3U;
    best_score = result->confidences[3];
  }

  if (best_score == 0U)
  {
    *score = result->confidences[0];
    return 0U;
  }

  *score = best_score;
  return class_id;
}

static void run_leaf_ai_on_jpeg(const uint8_t *jpeg, uint32_t len, uint32_t frame_id)
{
  LeafAI_Result result;
  LeafAI_Status status;
  uint8_t shown = 0U;
  uint8_t i;

  cdc_send_text("ai run begin\r\n");
  status = LeafAI_RunOnJpeg(jpeg, len, &result);
  g_app_runtime.ai.frame_count++;
  g_app_runtime.ai.update_tick = HAL_GetTick();
  if (status == LEAF_AI_STATUS_OK)
  {
    for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
    {
      g_app_runtime.ai.scores[i] = result.confidences[i];
    }
    g_app_runtime.ai.valid = 1U;
    g_app_runtime.ai.class_id = get_leaf_ai_summary_class(&result, &g_app_runtime.ai.score);

    cdc_send_text("ai result ");
    send_leaf_ai_disease_if_present("curl", result.confidences[1], LEAF_AI_CURL_THRESHOLD, &shown);
    send_leaf_ai_disease_if_present("dot", result.confidences[2], LEAF_AI_DOT_THRESHOLD, &shown);
    send_leaf_ai_disease_if_present("yellow", result.confidences[3], LEAF_AI_YELLOW_THRESHOLD, &shown);
    if (shown == 0U)
    {
      cdc_send_text("health");
    }
    cdc_send_text("\r\n");
  }
  else if (status == LEAF_AI_STATUS_DECODE_UNAVAILABLE)
  {
    g_app_runtime.ai.valid = 0U;
    g_app_runtime.ai.class_id = 0xFFU;
    g_app_runtime.ai.score = 0U;
    for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
    {
      g_app_runtime.ai.scores[i] = 0U;
    }
    cdc_send_text("ai decode unavailable\r\n");
  }
  else if (status == LEAF_AI_STATUS_NOT_READY)
  {
    g_app_runtime.ai.valid = 0U;
    g_app_runtime.ai.class_id = 0xFFU;
    g_app_runtime.ai.score = 0U;
    for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
    {
      g_app_runtime.ai.scores[i] = 0U;
    }
    cdc_send_text("ai network not ready\r\n");
  }
  else
  {
    g_app_runtime.ai.valid = 0U;
    g_app_runtime.ai.class_id = 0xFFU;
    g_app_runtime.ai.score = 0U;
    for (i = 0U; i < LEAF_AI_CLASS_COUNT; i++)
    {
      g_app_runtime.ai.scores[i] = 0U;
    }
    cdc_send_text("ai run failed status=");
    send_u32_dec((uint32_t)status);
    cdc_send_text("\r\n");
  }
  CameraFrameShare_Publish(jpeg,
                           len,
                           OV2640_FRAME_WIDTH,
                           OV2640_FRAME_HEIGHT,
                           frame_id,
                           g_app_runtime.ai.valid,
                           g_app_runtime.ai.class_id,
                           g_app_runtime.ai.score,
                           g_app_runtime.ai.scores,
                           LEAF_AI_CLASS_COUNT);
  cdc_send_text("ai run end\r\n");
}

static void run_leaf_ai_decode_test_on_jpeg(const uint8_t *jpeg, uint32_t len)
{
  LeafAI_Status status;
  uint16_t width = 0U;
  uint16_t height = 0U;

  cdc_send_text("ai decode begin\r\n");
  status = LeafAI_DecodeAndPreprocessTest(jpeg, len, &width, &height);
  if (status == LEAF_AI_STATUS_OK)
  {
    cdc_send_text("ai preprocess ok ");
    send_u32_dec((uint32_t)width);
    cdc_send_text("x");
    send_u32_dec((uint32_t)height);
    cdc_send_text(" -> 224x224\r\n");
  }
  else
  {
    cdc_send_text("ai preprocess fail status=");
    send_u32_dec((uint32_t)status);
    cdc_send_text("\r\n");
  }
  cdc_send_text("ai decode end\r\n");
}

static uint8_t camera_power_on_until_ack(void)
{
  for (uint8_t retry = 0U; retry < OV2640_ID_RETRY_COUNT; ++retry)
  {
    OV2640_Reset_PowerOn();
    OV2640_SCCB_GPIO_Init();
    HAL_Delay(300);

    if (OV2640_ProbeWriteAck() != 0U)
    {
#if (OV2640_VERBOSE_DEBUG != 0U)
      if (retry != 0U)
      {
        cdc_send_text("ack retry ok\r\n");
      }
#endif
      return 1U;
    }

#if (OV2640_VERBOSE_DEBUG != 0U)
    cdc_send_text("ack retry fail\r\n");
#endif
    HAL_Delay(300);
  }

  return 0U;
}

static uint8_t read_id_with_retry(uint16_t *mid, uint16_t *pid)
{
  for (uint8_t retry = 0U; retry < OV2640_ID_RETRY_COUNT; ++retry)
  {
    *mid = OV2640_ReadMID();
    *pid = OV2640_ReadPID();

    if ((*mid == OV2640_MID) && ((*pid == OV2640_PID) || (*pid == 0x2641U)))
    {
#if (OV2640_VERBOSE_DEBUG != 0U)
      if (retry != 0U)
      {
        cdc_send_text("id retry ok=");
        send_u8_dec(1U);
        cdc_send_text("\r\n");
      }
#endif
      return 1U;
    }

#if (OV2640_VERBOSE_DEBUG != 0U)
    cdc_send_text("id retry fail\r\n");
#endif

    (void)camera_power_on_until_ack();
  }

  return 0U;
}

static void write_table(const uint8_t table[][2], uint32_t count)
{
  for (uint32_t i = 0U; i < count; ++i)
  {
    OV2640_WriteReg(table[i][0], table[i][1]);
    if (i < 10U)
    {
      HAL_Delay(5);
    }
  }
}

static void set_output_size(uint16_t width, uint16_t height)
{
  uint16_t output_width = width >> 2;
  uint16_t output_height = height >> 2;

  OV2640_SelectBank(0x00U);
  OV2640_WriteReg(0xE0U, 0x04U);
  OV2640_WriteReg(0x5AU, (uint8_t)(output_width & 0xFFU));
  OV2640_WriteReg(0x5BU, (uint8_t)(output_height & 0xFFU));
  OV2640_WriteReg(0x5CU, (uint8_t)(((output_width >> 8) & 0x03U) | ((output_height >> 6) & 0x04U)));
  OV2640_WriteReg(0xE0U, 0x00U);
}

static void set_output_speed(uint8_t clk_div, uint8_t pclk_div)
{
  OV2640_SelectBank(0x00U);
  OV2640_WriteReg(0xD3U, pclk_div);
  OV2640_SelectBank(0x01U);
  OV2640_WriteReg(0x11U, clk_div);
}

static void apply_jpeg_quality(void)
{
  OV2640_SelectBank(0x00U);
  OV2640_WriteReg(0x44U, (uint8_t)OV2640_JPEG_QS);
}

static void apply_image_orientation(void)
{
  uint8_t reg04;

  OV2640_SelectBank(0x01U);
  reg04 = OV2640_ReadReg(0x04U);

#if (OV2640_ORIENTATION_DEBUG != 0U)
  print_orientation_reg("orientation before");
#endif

#if (OV2640_MIRROR_ENABLE != 0U)
  reg04 |= 0x80U;
#else
  reg04 &= (uint8_t)~0x80U;
#endif

#if (OV2640_FLIP_ENABLE != 0U)
  reg04 |= 0x40U;
#else
  reg04 &= (uint8_t)~0x40U;
#endif

  OV2640_WriteReg(0x04U, reg04);

#if (OV2640_ORIENTATION_DEBUG != 0U)
  print_orientation_reg("orientation after");
#endif
}

static void print_orientation_reg(const char *tag)
{
  OV2640_SelectBank(0x01U);
  cdc_send_text(tag);
  cdc_send_text(" reg04=0x");
  send_u8_hex(OV2640_ReadReg(0x04U));
  cdc_send_text(" mirror=");
  send_u8_dec((uint8_t)OV2640_MIRROR_ENABLE);
  cdc_send_text(" flip=");
  send_u8_dec((uint8_t)OV2640_FLIP_ENABLE);
  cdc_send_text("\r\n");
}

static void send_u16_hex(uint16_t value)
{
  char text[4];
  static const char hex[] = "0123456789ABCDEF";

  text[0] = hex[(value >> 12) & 0x0FU];
  text[1] = hex[(value >> 8) & 0x0FU];
  text[2] = hex[(value >> 4) & 0x0FU];
  text[3] = hex[value & 0x0FU];
  uart1_send_bytes((const uint8_t *)text, sizeof(text));
  cdc_send_blocking((const uint8_t *)text, sizeof(text));
}

static void send_u8_hex(uint8_t value)
{
  char text[2];
  static const char hex[] = "0123456789ABCDEF";

  text[0] = hex[(value >> 4) & 0x0FU];
  text[1] = hex[value & 0x0FU];
  uart1_send_bytes((const uint8_t *)text, sizeof(text));
  cdc_send_blocking((const uint8_t *)text, sizeof(text));
}

static void send_u8_dec(uint8_t value)
{
  char text;

  text = (value == 0U) ? '0' : '1';
  uart1_send_bytes((const uint8_t *)&text, 1U);
  cdc_send_blocking((const uint8_t *)&text, 1U);
}

static void send_u32_hex(uint32_t value)
{
  send_u16_hex((uint16_t)((value >> 16) & 0xFFFFU));
  send_u16_hex((uint16_t)(value & 0xFFFFU));
}

static void send_u16_dec(uint16_t value)
{
  send_u32_dec((uint32_t)value);
}

static void send_buffer_preview(const uint8_t *buf, uint32_t len, uint32_t preview_len)
{
  if (preview_len > len)
  {
    preview_len = len;
  }

  for (uint32_t i = 0U; i < preview_len; ++i)
  {
    if (i != 0U)
    {
      cdc_send_text(" ");
    }
    send_u8_hex(buf[i]);
  }
}

static void apply_current_output_speed(void)
{
#if (OV2640_SPEED_SWEEP_TEST != 0U)
  uint8_t clk_div = speed_clk_table[speed_index];
  uint8_t pclk_div = speed_pclk_table[speed_index];

  set_output_speed(clk_div, pclk_div);
  cdc_send_text("ov speed clk=");
  send_u8_hex(clk_div);
  cdc_send_text(" pclk=");
  send_u8_hex(pclk_div);
  cdc_send_text(" idx=");
  send_u8_hex(speed_index);
  cdc_send_text("\r\n");

  speed_index++;
  if (speed_index >= (sizeof(speed_clk_table) / sizeof(speed_clk_table[0])))
  {
    speed_index = 0U;
  }
#else
  set_output_speed(OV2640_CLK_DIV, OV2640_PCLK_DIV);
#if (OV2640_CAPTURE_TRACE != 0U)
  cdc_send_text("ov speed clk=");
  send_u8_hex(OV2640_CLK_DIV);
  cdc_send_text(" pclk=");
  send_u8_hex(OV2640_PCLK_DIV);
  cdc_send_text("\r\n");
#endif
#endif
}

static uint8_t run_gpio_poll_test(void)
{
  uint8_t lines_captured = 0U;

  apply_current_output_speed();
  cdc_send_text("gpio poll start\r\n");

  if (wait_signal_level(GPIOB, GPIO_PIN_7, 1U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    cdc_send_text("gpio wait vsync high timeout\r\n");
    return 0U;
  }

  if (wait_signal_level(GPIOB, GPIO_PIN_7, 0U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    cdc_send_text("gpio wait vsync low timeout\r\n");
    return 0U;
  }

  while (lines_captured < OV2640_GPIO_POLL_LINES)
  {
    uint8_t line_buf[OV2640_GPIO_POLL_BYTES];
    uint8_t bytes_captured = 0U;

    if (wait_signal_level(GPIOH, GPIO_PIN_8, 1U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
    {
      cdc_send_text("gpio wait href high timeout\r\n");
      return 0U;
    }

    while ((HAL_GPIO_ReadPin(GPIOH, GPIO_PIN_8) == GPIO_PIN_SET) &&
           (bytes_captured < OV2640_GPIO_POLL_BYTES))
    {
      if (wait_pclk_edge(GPIO_PIN_SET, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
      {
        cdc_send_text("gpio wait pclk high timeout\r\n");
        return 0U;
      }
      line_buf[bytes_captured++] = read_parallel_byte();
      if (wait_pclk_edge(GPIO_PIN_RESET, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
      {
        cdc_send_text("gpio wait pclk low timeout\r\n");
        return 0U;
      }
    }

    cdc_send_text("gpio line ");
    send_u8_hex(lines_captured);
    cdc_send_text(" bytes=");
    send_u8_hex(bytes_captured);
    cdc_send_text(" head=");
    send_buffer_preview(line_buf, bytes_captured, bytes_captured);
    cdc_send_text("\r\n");

    lines_captured++;

    if (wait_signal_level(GPIOH, GPIO_PIN_8, 0U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
    {
      cdc_send_text("gpio wait href low timeout\r\n");
      return 0U;
    }
  }

  cdc_send_text("gpio poll done\r\n");
  return 1U;
}

static uint8_t wait_signal_level(GPIO_TypeDef *port, uint16_t pin, uint8_t high_level, uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();

  while ((((HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET) ? 1U : 0U) != high_level))
  {
    if ((HAL_GetTick() - start) > timeout_ms)
    {
      return 0U;
    }
  }

  return 1U;
}

static uint8_t wait_pclk_edge(GPIO_PinState state, uint32_t timeout_ms)
{
  return wait_signal_level(GPIOA, GPIO_PIN_6, (state == GPIO_PIN_SET) ? 1U : 0U, timeout_ms);
}

static uint8_t wait_for_frame_boundary(void)
{
#if (OV2640_DCMI_VSYNC_HIGH != 0U)
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 0U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 1U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 0U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
#else
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 1U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 0U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
  if (wait_signal_level(GPIOB, GPIO_PIN_7, 1U, OV2640_CAPTURE_TIMEOUT_MS) == 0U)
  {
    return 0U;
  }
#endif

  return 1U;
}

static uint8_t read_parallel_byte(void)
{
  uint8_t value = 0U;

  value |= (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) == GPIO_PIN_SET) ? (1U << 0) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_7) == GPIO_PIN_SET) ? (1U << 1) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_8) == GPIO_PIN_SET) ? (1U << 2) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_9) == GPIO_PIN_SET) ? (1U << 3) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_11) == GPIO_PIN_SET) ? (1U << 4) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOD, GPIO_PIN_3) == GPIO_PIN_SET) ? (1U << 5) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_8) == GPIO_PIN_SET) ? (1U << 6) : 0U;
  value |= (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_SET) ? (1U << 7) : 0U;

  return value;
}

#if (OV2640_USE_DCMI_DMA != 0U)
static uint8_t capture_jpeg(uint32_t *jpeg_offset, uint32_t *jpeg_len)
{
  uint32_t start;
  uint32_t captured_bytes;
  uint32_t max_words = OV2640_JPEG_MAX_BYTES / sizeof(uint32_t);
  uint32_t *word_buf = (uint32_t *)jpeg_buf;

  cdc_send_text("capture start\r\n");
  reset_dcmi_capture_state();
  OV2640_TRACE_TEXT("capture reset ok\r\n");
  for (uint32_t i = 0U; i < max_words; ++i)
  {
    word_buf[i] = 0U;
  }
  OV2640_TRACE_TEXT("capture clear ok\r\n");
  dcmi_frame_done = 0U;
  dcmi_error = 0U;
  dcmi_vsync_events = 0U;
  dcmi_line_events = 0U;
  __HAL_DCMI_CLEAR_FLAG(&hdcmi, DCMI_FLAG_FRAMERI | DCMI_FLAG_OVRRI | DCMI_FLAG_ERRRI |
                                DCMI_FLAG_LINERI | DCMI_FLAG_VSYNCRI);
  OV2640_TRACE_TEXT("capture flags ok\r\n");
  if (start_dcmi_dma_capture(max_words) == 0U)
  {
    cdc_send_text("dcmi start fail\r\n");
    return 0U;
  }
  OV2640_TRACE_TEXT("capture wait frame\r\n");

  start = HAL_GetTick();
  while (dcmi_error == 0U)
  {
    if (dcmi_frame_done != 0U)
    {
      break;
    }

    if ((HAL_GetTick() - start) > OV2640_CAPTURE_TIMEOUT_MS)
    {
      cdc_send_text("dcmi timeout\r\n");
      print_dcmi_event_counters();
#if (OV2640_DCMI_SYNC_PROBE != 0U)
      print_capture_status("timeout");
#endif
      stop_dcmi_dma_capture();
#if (OV2640_DCMI_SYNC_PROBE != 0U)
      probe_dcmi_sync_pins();
#endif
      return 0U;
    }
  }

  if (dcmi_frame_done == 0U)
  {
    return 0U;
  }

  stop_dcmi_dma_capture();
  while ((max_words != 0U) && (word_buf[max_words - 1U] == 0U))
  {
    max_words--;
  }
  captured_bytes = max_words * sizeof(uint32_t);
  OV2640_TRACE_TEXT("capture stop\r\n");
#if (OV2640_CAPTURE_TRACE != 0U)
  cdc_send_text("capture bytes=");
  send_u32_dec(captured_bytes);
  cdc_send_text("\r\n");
  print_dcmi_event_counters();
#endif

  if (dcmi_error != 0U)
  {
    cdc_send_text("dcmi error\r\n");
    return 0U;
  }

  if (captured_bytes == 0U)
  {
    cdc_send_text("dcmi zero bytes\r\n");
    return 0U;
  }

  invalidate_dcache_by_addr(jpeg_buf, captured_bytes);
  OV2640_TRACE_TEXT("capture scan start\r\n");
#if (OV2640_RAW_BUS_TEST != 0U)
  *jpeg_offset = 0U;
  *jpeg_len = captured_bytes;
  cdc_send_text("raw head=");
  send_buffer_preview(jpeg_buf, captured_bytes, 16U);
  cdc_send_text("\r\n");
  return 1U;
#endif
  if (find_jpeg(jpeg_buf, captured_bytes, jpeg_offset, jpeg_len) == 0U)
  {
    cdc_send_text("dcmi no jpeg marker head=");
    for (uint8_t i = 0U; i < 8U; ++i)
    {
      cdc_send_text(" ");
      send_u8_hex(jpeg_buf[i]);
    }
    cdc_send_text("\r\n");
    return 0U;
  }

  cdc_send_text("jpeg marker found\r\n");
  return 1U;
}

static void reset_dcmi_capture_state(void)
{
  (void)HAL_DCMI_Stop(&hdcmi);
  hdcmi.ErrorCode = HAL_DCMI_ERROR_NONE;
  hdcmi.State = HAL_DCMI_STATE_READY;

  if (hdcmi.DMA_Handle != NULL)
  {
    (void)HAL_DMA_Abort(hdcmi.DMA_Handle);
    hdcmi.DMA_Handle->ErrorCode = HAL_DMA_ERROR_NONE;
    __HAL_DMA_CLEAR_FLAG(hdcmi.DMA_Handle,
                         DMA_FLAG_FEIF0_4 | DMA_FLAG_DMEIF0_4 | DMA_FLAG_TEIF0_4 |
                         DMA_FLAG_HTIF0_4 | DMA_FLAG_TCIF0_4);
  }

  DCMI->CR &= ~(DCMI_CR_CAPTURE);
  DCMI->IER = 0x0U;
  __HAL_DCMI_CLEAR_FLAG(&hdcmi, DCMI_FLAG_FRAMERI | DCMI_FLAG_OVRRI | DCMI_FLAG_ERRRI |
                                DCMI_FLAG_VSYNCRI | DCMI_FLAG_LINERI);
}

static uint8_t start_dcmi_dma_capture(uint32_t word_count)
{
  HAL_StatusTypeDef status;

  OV2640_TRACE_TEXT("dcmi start enter\r\n");
  if (hdcmi.DMA_Handle == NULL)
  {
    cdc_send_text("dcmi dma handle null\r\n");
    dcmi_error = 1U;
    return 0U;
  }

  OV2640_TRACE_TEXT("dcmi dma init enter\r\n");
  hdcmi.DMA_Handle->Init.MemInc = DMA_MINC_ENABLE;
  hdcmi.DMA_Handle->Init.MemDataAlignment = DMA_MDATAALIGN_WORD;
  hdcmi.DMA_Handle->Init.Mode = DMA_CIRCULAR;
  hdcmi.DMA_Handle->Init.Priority = DMA_PRIORITY_HIGH;
  hdcmi.DMA_Handle->Init.FIFOThreshold = DMA_FIFO_THRESHOLD_HALFFULL;
  if (HAL_DMA_Init(hdcmi.DMA_Handle) != HAL_OK)
  {
    cdc_send_text("dcmi dma init fail\r\n");
    dcmi_error = 1U;
    return 0U;
  }
  OV2640_TRACE_TEXT("dcmi dma init ok\r\n");

  OV2640_TRACE_TEXT("dcmi cache buf enter\r\n");
  clean_invalidate_dcache_by_addr(jpeg_buf, OV2640_JPEG_MAX_BYTES);
  OV2640_TRACE_TEXT("dcmi cache buf ok\r\n");
  __HAL_DCMI_ENABLE_IT(&hdcmi, DCMI_IT_FRAME | DCMI_IT_VSYNC | DCMI_IT_LINE);
#if (OV2640_CAPTURE_TRACE != 0U)
  cdc_send_text("dma state pre=");
  send_u32_dec((uint32_t)hdcmi.DMA_Handle->State);
  cdc_send_text(" err=");
  send_u32_hex(hdcmi.DMA_Handle->ErrorCode);
  cdc_send_text("\r\n");
#endif
  OV2640_TRACE_TEXT("dcmi hal start enter\r\n");
  status = HAL_DCMI_Start_DMA(&hdcmi, DCMI_MODE_SNAPSHOT, (uint32_t)jpeg_buf, word_count);
  OV2640_TRACE_TEXT("dcmi hal start ret\r\n");
  if (status != HAL_OK)
  {
    cdc_send_text("dcmi hal start fail\r\n");
    cdc_send_text("hal status=");
    send_u32_dec((uint32_t)status);
    cdc_send_text(" dcmi err=");
    send_u32_hex(hdcmi.ErrorCode);
    cdc_send_text(" dma state=");
    send_u32_dec((uint32_t)hdcmi.DMA_Handle->State);
    cdc_send_text(" dma err=");
    send_u32_hex(hdcmi.DMA_Handle->ErrorCode);
    cdc_send_text("\r\n");
    dcmi_error = 1U;
    return 0U;
  }

  return 1U;
}

static void stop_dcmi_dma_capture(void)
{
  (void)HAL_DCMI_Stop(&hdcmi);
}

static uint8_t find_jpeg(const uint8_t *buf, uint32_t len, uint32_t *offset, uint32_t *jpeg_len)
{
  uint32_t soi = len;
  uint32_t eoi = len;

  for (uint32_t i = 0U; i + 1U < len; ++i)
  {
    if ((buf[i] == 0xFFU) && (buf[i + 1U] == 0xD8U))
    {
      soi = i;
      break;
    }
  }

  if (soi == len)
  {
    return 0U;
  }

  for (uint32_t i = soi + 2U; i + 1U < len; ++i)
  {
    if ((buf[i] == 0xFFU) && (buf[i + 1U] == 0xD9U))
    {
      eoi = i + 2U;
      break;
    }
  }

  if (eoi == len)
  {
    return 0U;
  }

  *offset = soi;
  *jpeg_len = eoi - soi;
  return 1U;
}

static void send_jpeg_header(uint16_t width, uint16_t height, uint32_t payload_len, uint16_t seq)
{
  uint8_t header[OV2640_STREAM_HEADER_SIZE];

  header[0] = 'J';
  header[1] = 'P';
  header[2] = 'E';
  header[3] = 'G';
  header[4] = (uint8_t)(width & 0xFFU);
  header[5] = (uint8_t)((width >> 8) & 0xFFU);
  header[6] = (uint8_t)(height & 0xFFU);
  header[7] = (uint8_t)((height >> 8) & 0xFFU);
  header[8] = (uint8_t)(payload_len & 0xFFU);
  header[9] = (uint8_t)((payload_len >> 8) & 0xFFU);
  header[10] = (uint8_t)((payload_len >> 16) & 0xFFU);
  header[11] = (uint8_t)((payload_len >> 24) & 0xFFU);
  header[12] = (uint8_t)(seq & 0xFFU);
  header[13] = (uint8_t)((seq >> 8) & 0xFFU);
  header[14] = 0U;
  header[15] = 0U;

  cdc_send_blocking(header, sizeof(header));
}

static void invalidate_dcache_by_addr(void *addr, uint32_t len)
{
  if ((SCB->CCR & SCB_CCR_DC_Msk) == 0U)
  {
    return;
  }

  uint32_t start = (uint32_t)addr & ~31U;
  uint32_t end = ((uint32_t)addr + len + 31U) & ~31U;

  SCB_InvalidateDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
}

static void clean_invalidate_dcache_by_addr(void *addr, uint32_t len)
{
  if ((SCB->CCR & SCB_CCR_DC_Msk) == 0U)
  {
    return;
  }

  uint32_t start = (uint32_t)addr & ~31U;
  uint32_t end = ((uint32_t)addr + len + 31U) & ~31U;

  SCB_CleanInvalidateDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
}

static void print_dcmi_event_counters(void)
{
  cdc_send_text("dcmi events vs=");
  send_u32_dec(dcmi_vsync_events);
  cdc_send_text(" ln=");
  send_u32_dec(dcmi_line_events);
  cdc_send_text("\r\n");
}

static void print_capture_status(const char *tag)
{
  cdc_send_text("dcmi ");
  cdc_send_text(tag);
  cdc_send_text(" cr=0x");
  send_u32_hex(DCMI->CR);
  cdc_send_text(" sr=0x");
  send_u32_hex(DCMI->SR);
  cdc_send_text(" ris=0x");
  send_u32_hex(DCMI->RISR);
  cdc_send_text(" dma_err=0x");
  send_u32_hex(hdcmi.DMA_Handle->ErrorCode);
  cdc_send_text(" dcmi_err=0x");
  send_u32_hex(hdcmi.ErrorCode);
  cdc_send_text("\r\n");
}

static void configure_dcmi_sync_pin_input(GPIO_TypeDef *port, uint16_t pin)
{
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = pin;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(port, &gpio);
}

static void probe_dcmi_sync_pins(void)
{
  uint32_t pclk_edges = 0U;
  uint32_t vsync_edges = 0U;
  uint32_t href_edges = 0U;
  uint32_t pa4_edges = 0U;
  uint32_t ph7_edges = 0U;
  uint32_t ph9_edges = 0U;
  const uint32_t fast_samples = 500000U;

  HAL_DCMI_Stop(&hdcmi);
  HAL_Delay(2);

  configure_dcmi_sync_pin_input(GPIOA, GPIO_PIN_6);
  configure_dcmi_sync_pin_input(GPIOA, GPIO_PIN_4);
  configure_dcmi_sync_pin_input(GPIOB, GPIO_PIN_7);
  configure_dcmi_sync_pin_input(GPIOH, GPIO_PIN_7);
  configure_dcmi_sync_pin_input(GPIOH, GPIO_PIN_8);
  configure_dcmi_sync_pin_input(GPIOH, GPIO_PIN_9);

  pclk_edges = count_pin_edges_fast(GPIOA, GPIO_PIN_6, fast_samples);
  vsync_edges = count_pin_edges_fast(GPIOB, GPIO_PIN_7, fast_samples);
  href_edges = count_pin_edges_fast(GPIOH, GPIO_PIN_8, fast_samples);
  pa4_edges = count_pin_edges_fast(GPIOA, GPIO_PIN_4, fast_samples);
  ph7_edges = count_pin_edges_fast(GPIOH, GPIO_PIN_7, fast_samples);
  ph9_edges = count_pin_edges_fast(GPIOH, GPIO_PIN_9, fast_samples);

  cdc_send_text("sync probe pclk=");
  send_u32_dec(pclk_edges);
  cdc_send_text(" vsync=");
  send_u32_dec(vsync_edges);
  cdc_send_text(" href=");
  send_u32_dec(href_edges);
  cdc_send_text(" levels=");
  send_u8_dec((HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_6) == GPIO_PIN_SET) ? 1U : 0U);
  send_u8_dec((HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_SET) ? 1U : 0U);
  send_u8_dec((HAL_GPIO_ReadPin(GPIOH, GPIO_PIN_8) == GPIO_PIN_SET) ? 1U : 0U);
  cdc_send_text("\r\n");
  cdc_send_text("href candidates pa4=");
  send_u32_dec(pa4_edges);
  cdc_send_text(" ph7=");
  send_u32_dec(ph7_edges);
  cdc_send_text(" ph8=");
  send_u32_dec(href_edges);
  cdc_send_text(" ph9=");
  send_u32_dec(ph9_edges);
  cdc_send_text(" levels=");
  send_u8_dec((HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_4) == GPIO_PIN_SET) ? 1U : 0U);
  send_u8_dec((HAL_GPIO_ReadPin(GPIOH, GPIO_PIN_7) == GPIO_PIN_SET) ? 1U : 0U);
  send_u8_dec((HAL_GPIO_ReadPin(GPIOH, GPIO_PIN_8) == GPIO_PIN_SET) ? 1U : 0U);
  send_u8_dec((HAL_GPIO_ReadPin(GPIOH, GPIO_PIN_9) == GPIO_PIN_SET) ? 1U : 0U);
  cdc_send_text("\r\n");

  MX_DCMI_Init();
}

static uint32_t count_pin_edges_fast(GPIO_TypeDef *port, uint16_t pin, uint32_t samples)
{
  uint32_t edges = 0U;
  uint32_t mask = (uint32_t)pin;
  uint32_t prev = port->IDR & mask;

  for (uint32_t i = 0U; i < samples; ++i)
  {
    uint32_t now = port->IDR & mask;
    if (now != prev)
    {
      ++edges;
      prev = now;
    }
  }

  return edges;
}

static void print_ov2640_timing_regs(void)
{
  uint8_t reg12;
  uint8_t reg15;
  uint8_t reg17;
  uint8_t reg18;
  uint8_t reg19;
  uint8_t reg1a;
  uint8_t reg32;
  uint8_t reg03;
  uint8_t regda;
  uint8_t regd7;
  uint8_t rege1;

  OV2640_SelectBank(0x01U);
  reg12 = OV2640_ReadReg(0x12U);
  reg15 = OV2640_ReadReg(0x15U);
  reg17 = OV2640_ReadReg(0x17U);
  reg18 = OV2640_ReadReg(0x18U);
  reg19 = OV2640_ReadReg(0x19U);
  reg1a = OV2640_ReadReg(0x1AU);
  reg32 = OV2640_ReadReg(0x32U);
  reg03 = OV2640_ReadReg(0x03U);

  OV2640_SelectBank(0x00U);
  regda = OV2640_ReadReg(0xDAU);
  regd7 = OV2640_ReadReg(0xD7U);
  rege1 = OV2640_ReadReg(0xE1U);

  cdc_send_text("ov timing b1:12=");
  send_u8_hex(reg12);
  cdc_send_text(" 15=");
  send_u8_hex(reg15);
  cdc_send_text(" 17=");
  send_u8_hex(reg17);
  cdc_send_text(" 18=");
  send_u8_hex(reg18);
  cdc_send_text(" 19=");
  send_u8_hex(reg19);
  cdc_send_text(" 1a=");
  send_u8_hex(reg1a);
  cdc_send_text(" 32=");
  send_u8_hex(reg32);
  cdc_send_text(" 03=");
  send_u8_hex(reg03);
  cdc_send_text("\r\n");
  cdc_send_text("ov timing b0:da=");
  send_u8_hex(regda);
  cdc_send_text(" d7=");
  send_u8_hex(regd7);
  cdc_send_text(" e1=");
  send_u8_hex(rege1);
  cdc_send_text("\r\n");
}

static void send_u32_dec(uint32_t value)
{
  char text[10];
  uint8_t index = 0U;

  if (value == 0U)
  {
    uart1_send_bytes((const uint8_t *)"0", 1U);
    cdc_send_blocking((const uint8_t *)"0", 1U);
    return;
  }

  while ((value != 0U) && (index < sizeof(text)))
  {
    text[index++] = (char)('0' + (value % 10U));
    value /= 10U;
  }

  while (index != 0U)
  {
    --index;
    uart1_send_bytes((const uint8_t *)&text[index], 1U);
    cdc_send_blocking((const uint8_t *)&text[index], 1U);
  }
}

void HAL_DCMI_FrameEventCallback(DCMI_HandleTypeDef *hdcmi_arg)
{
  (void)hdcmi_arg;
  dcmi_frame_done = 1U;
  __HAL_DCMI_ENABLE_IT(&hdcmi, DCMI_IT_FRAME | DCMI_IT_VSYNC | DCMI_IT_LINE);
}

void HAL_DCMI_VsyncEventCallback(DCMI_HandleTypeDef *hdcmi_arg)
{
  (void)hdcmi_arg;
  dcmi_vsync_events++;
}

void HAL_DCMI_LineEventCallback(DCMI_HandleTypeDef *hdcmi_arg)
{
  (void)hdcmi_arg;
  dcmi_line_events++;
}

void HAL_DCMI_ErrorCallback(DCMI_HandleTypeDef *hdcmi_arg)
{
  (void)hdcmi_arg;
  dcmi_error = 1U;
}
#endif
