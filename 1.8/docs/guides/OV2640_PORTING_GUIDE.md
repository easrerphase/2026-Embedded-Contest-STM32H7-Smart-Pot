# OV2640 移植指南

本文档用于把当前工程中的摄像头链路移植到别的 STM32H7 工程时快速落地。

## 1. 最小移植目标

先只追求完成以下链路：

```text
OV2640 初始化
  -> DCMI + DMA 采集 JPEG
  -> 找到 JPEG 帧头和帧尾
  -> 串口或 USB 输出图片
```

不要一开始就同时移植：

- SDRAM
- JPEG 硬解码
- DMA2D
- X-CUBE-AI

建议先把摄像头基础链路跑通，再逐步叠加。

## 2. 需要优先复制的文件

### 2.1 必需复制

- `Core/Inc/ov2640_config.h`
- `Core/Inc/ov2640_app.h`
- `Core/Inc/ov2640_sccb.h`
- `Core/Inc/ov2640_tables.h`
- `Core/Src/ov2640_app.c`
- `Core/Src/ov2640_sccb.c`

### 2.2 若要保留 AI

- `Core/Inc/leaf_ai_app.h`
- `Core/Src/leaf_ai_app.c`
- `Core/Src/leaf_ai_jpeg_hw.c`

### 2.3 若要保留 SDRAM

- `Core/Inc/sdram_app.h`
- `Core/Inc/sdram_port.h`
- `Core/Src/sdram_app.c`
- `Core/Src/sdram_port.c`
- 链接脚本里的 `.ai_sdram_buffer` 和 `.RAM_SDRAM` 段

## 3. 目标工程在 CubeMX 里要准备什么

### 3.1 必需外设

- GPIO
- DCMI
- DMA
- USART1 或其他调试串口

### 3.2 如果要发 JPEG 到 PC

- USB_DEVICE
- CDC Class

### 3.3 如果要做本地 AI

- FMC + SDRAM
- JPEG
- DMA2D
- MDMA
- X-CUBE-AI

## 4. 目标工程里必须同步的配置

### 4.1 DCMI

建议同步为：

```text
Synchronization        Hardware synchronization
Extended Data Mode     8 bits
JPEG Mode              Disabled
```

### 4.2 DMA

建议同步为：

```text
Peripheral to Memory
Memory Increment       Enabled
Data Width             Word
Mode                   Circular
Priority               High
FIFO                   Enabled
FIFO Threshold         Half Full
```

### 4.3 GPIO

DCMI 数据和同步引脚建议全部配为：

- 复用功能
- 上拉
- Very High Speed

## 5. 链接脚本要加什么

如果保留当前内存布局，目标链接脚本里至少要有：

```ld
.dcmi_dma_buffer (NOLOAD)
.ai_internal_d1_buffer (NOLOAD)
.ai_internal_d2_buffer (NOLOAD)
.ai_sdram_buffer (NOLOAD)
.RAM_SDRAM (NOLOAD)
```

并映射到：

- `RAM_D1`
- `RAM_D2`
- `SDRAM`

## 6. main.c 最少只需要保留什么

当前工程已经把业务逻辑集中到了：

- [project_app.c](../../Core/Src/project_app.c)

因此移植时推荐做法是：

1. 在新工程中完成底层外设生成
2. 复制 `project_app.c/.h`
3. 在新工程 `main.c` 的 `USER CODE BEGIN SysInit` 中只保留一行：

```c
ProjectApp_Run();
```

这样后续业务逻辑就不再散落在 `main.c` 里。

## 7. 最容易漏掉的点

### 7.1 `ov2640_config.h`

这是整个工程最重要的开关头文件。

至少要确认：

- 图像尺寸
- JPEG 质量
- 测试模式
- AI 开关
- 日志输出方式

### 7.2 `DCMI_JPEG_DISABLE`

不要误开 DCMI 的 JPEG 模式。

当前工程是：

- 摄像头自己输出 JPEG
- STM32 收字节流

### 7.3 `PA8`

当前板上 `PA8` 接补光灯，不是 XCLK。

不要在目标工程里误配成 MCO。

### 7.4 USB CDC 日志污染 JPEG

如果图片流异常，先确认：

```c
#define OV2640_CDC_CAMERA_LOG 0U
```

否则文本日志可能混进 JPEG 数据流。

### 7.5 SDRAM 的 MPU 属性

如果引入 AI 并把 activations 放在 SDRAM，必须确认：

- SDRAM 区域被配置为正常内存
- 不是外设类型内存

否则 `ai_network_run()` 可能直接 HardFault。

## 8. 推荐移植顺序

1. 先移植 `ov2640_sccb.c`
2. 再移植 `ov2640_app.c`
3. 只保留串口日志，确认能读 ID
4. 开 DCMI + DMA，确认能抓到 JPEG
5. 开 USB CDC，确认能把图发到 PC
6. 再引入 SDRAM
7. 再引入 JPEG 硬解码 + DMA2D
8. 最后引入 X-CUBE-AI

## 9. 成功标准

移植完成后，至少要看到以下日志：

```text
connected
ov2640 jpeg ready
capture loop start
capture start
jpeg marker found
jpeg ok len=...
```

如果还带 AI，再继续看到：

```text
ai run begin
leaf ai network ok
ai result class=...
```
