#ifndef __OV2640_CONFIG_H
#define __OV2640_CONFIG_H

/*
 * Set to 1 after CubeMX has generated DCMI + DMA.
 * Keeping it 0 lets the project build while you are still configuring CubeMX.
 */
#define OV2640_USE_DCMI_DMA          1U

/*
 * Debug switches:
 * - CDC_ONLY only checks USB CDC and does not touch OV2640.
 * - ID_ONLY initializes SCCB/reset/PWDN and reads OV2640 ID, but does not start DCMI.
 */
#define QSPI_FLASH_TEST_MODE         0U
/*
 * Temporary programmer for X-CUBE-AI separated weights bin.
 * Set to 1 only when writing yolo_data.bin to W25Q256 offset 0x00000000.
 * It receives the file from USART1 and erases/writes the QSPI AI weights area.
 */
#define QSPI_AI_UART_PROGRAM_MODE    0U
#define OV2640_CDC_ONLY_TEST         0U
#define OV2640_SDRAM_ONLY_TEST       0U
/*
 * Fast recovery mode for the last known camera path:
 * USB CDC + DCMI + DMA + CRC + FMC/SDRAM, but skip JPEG decoder/DMA2D/MDMA/AI.
 * Set CDC_ONLY to 0 and this to 1 when you want to test camera output quickly.
 */
#define OV2640_CAMERA_BASELINE_TEST  0U
#define OV2640_ID_ONLY_TEST          0U
#define OV2640_UART1_HEARTBEAT       0U
#define OV2640_UART1_CAMERA_LOG      1U
#define OV2640_CDC_CAMERA_LOG        0U
#define OV2640_CDC_HEARTBEAT         1U
#define OV2640_DCMI_SYNC_PROBE       1U
#define OV2640_VERBOSE_DEBUG         0U
#define OV2640_CAPTURE_TRACE         0U
#define OV2640_RAW_BUS_TEST          0U
#define OV2640_SPEED_SWEEP_TEST      0U
#define OV2640_GPIO_POLL_TEST        0U

/*
 * Keep AI/SDRAM startup out of the boot path while validating USB CDC.
 * Set this back to 1 after the board enumerates reliably again.
 */
#define LEAF_AI_ENABLE               1U
/*
 * Synchronous STM32-side JPEG decode + resize/pad smoke test.
 * This does not run the neural network. It only checks that the captured JPEG
 * can be decoded and converted into the 224x224 AI input tensor before the
 * next camera capture starts.
 */
#define LEAF_AI_DECODE_AFTER_SEND_TEST 0U
#define LEAF_AI_USE_SDRAM_BUFFERS    1U
/*
 * Set to 1 to let LeafAI try network weights from W25Q256 QSPI memory-mapped
 * space. The external flash must already contain the generated
 * s_network_1_weights_array_u64 bytes at QSPI_AI_FLASH_WEIGHTS_OFFSET.
 * If the header check does not match, LeafAI falls back to internal weights.
 */
#define LEAF_AI_USE_QSPI_WEIGHTS     1U
/*
 * When enabled, LeafAI writes the generated network_1 weights into QSPI flash
 * if the existing bytes at QSPI_AI_FLASH_WEIGHTS_OFFSET do not match.
 */
#define LEAF_AI_QSPI_AUTO_PROGRAM_WEIGHTS 0U
/*
 * X-CUBE-AI generates a demo init/process loop in app_x-cube-ai.c. The camera
 * pipeline uses leaf_ai_app.c instead, so keep the generated demo loop disabled
 * and let LeafAI_Init()/LeafAI_RunOnJpeg() own the network lifecycle.
 */
#define LEAF_AI_USE_CUBE_TEMPLATE    0U

#define OV2640_DCMI_PCLK_RISING      1U
#define OV2640_DCMI_VSYNC_HIGH       0U
#define OV2640_DCMI_HREF_HIGH        0U

/*
 * Image output:
 * - The camera still outputs compressed JPEG bytes.
 * - The AI pipeline should decode and resize this JPEG to a small RGB tensor.
 * - OV2640_JPEG_QS: smaller value usually means higher quality and larger files.
 */
#define OV2640_FRAME_WIDTH           224U
#define OV2640_FRAME_HEIGHT          224U
#define OV2640_JPEG_MAX_BYTES        (120U * 1024U)
#define OV2640_JPEG_QS               3U
#define OV2640_FRAME_INTERVAL_MS     2000U
#define OV2640_CAPTURE_TIMEOUT_MS    3000U
/*
 * OV2640 output speed. Keep these conservative when increasing resolution or
 * JPEG quality; too much data rate can bring back capture timeouts.
 */
#define OV2640_CLK_DIV               0U
#define OV2640_PCLK_DIV              2U
#define OV2640_GPIO_POLL_LINES       4U
#define OV2640_GPIO_POLL_BYTES       16U
#define OV2640_DMA_CHUNK_WORDS       512U
#define OV2640_MIN_FRAME_BYTES       4096U
#define OV2640_FLASH_ON_CAPTURE      0U
#define OV2640_DISCARD_FRAMES        2U
/*
 * Orientation is applied in the camera sensor, not by rotating JPEG bytes.
 */
#define OV2640_APPLY_ORIENTATION     0U
#define OV2640_MIRROR_ENABLE         0U
#define OV2640_FLIP_ENABLE           0U
#define OV2640_ORIENTATION_DEBUG     1U

/*
 * OV2640 connector mapping from the schematic:
 * D0 PC6, D1 PC7, D2 PC8, D3 PC9, D4 PC11, D5 PD3, D6 PB8, D7 PB9
 * PCLK PA6, VSYNC PB7, HREF PH8, SCL PB4, SDA PB3, RESET PA15,
 * PWDN PG10, FLASH PA8. The camera module has its own crystal, no XCLK is used.
 */
#define OV2640_SCCB_PORT             GPIOB
#define OV2640_SCCB_SCL_PIN          GPIO_PIN_4
#define OV2640_SCCB_SDA_PIN          GPIO_PIN_3

#define OV2640_RESET_PORT            GPIOA
#define OV2640_RESET_PIN             GPIO_PIN_15

/*
 * PWDN is active high on OV2640. Keep it low for normal camera operation.
 */
#define OV2640_USE_PWDN_PIN          1U
#define OV2640_PWDN_PORT             GPIOG
#define OV2640_PWDN_PIN              GPIO_PIN_10

#define OV2640_FLASH_PORT            GPIOA
#define OV2640_FLASH_PIN             GPIO_PIN_8

/*
 * The camera module has its own crystal. Do not configure PA8 as MCO/XCLK,
 * because PA8 is wired to FLASH on this board.
 */
#define OV2640_USE_EXTERNAL_XCLK     0U

#endif
