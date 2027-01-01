# CubeMX 当前配置表

基于当前工程实际文件整理：

- [1.ioc](../1.ioc)
- [main.c](../Core/Src/main.c)
- [fmc.c](../Core/Src/fmc.c)
- [dcmi.c](../Core/Src/dcmi.c)
- [jpeg.c](../Core/Src/jpeg.c)
- [usart.c](../Core/Src/usart.c)
- [sdram_port.c](../Core/Src/sdram_port.c)
- [sdram_app.c](../Core/Src/sdram_app.c)
- [network_generate_report.txt](../X-CUBE-AI/App/network_generate_report.txt)
- [STM32H743IITX_FLASH.ld](../STM32H743IITX_FLASH.ld)

整理时间：2026-07-08

## 1. 工程现状总览

| 项目 | 当前状态 | 备注 |
|---|---|---|
| 主工程 | `<project-root>` | 当前最新 `.ioc` 在这个目录 |
| 摄像头链路 | 已启用 `DCMI + DMA1 + JPEG + DMA2D + MDMA` | 适合当前 `OV2640 -> JPEG -> 硬件解码 -> AI` 流程 |
| SDRAM | 已启用 `FMC SDRAM Bank1` | 当前代码和链接脚本都已经接入 |
| USB 虚拟串口 | 已启用 `USB_DEVICE CDC FS` | 可用于日志和图片传输 |
| 调试串口 | 已启用 `USART1` 和 `USART2` | 当前代码主要用 `USART1` |
| X-CUBE-AI | 已启用 | 当前挂的是 `TFLite` 分类模型，不是 YOLO |
| QUADSPI/W25Q256 | **当前 .ioc 里未启用** | 现在不能把 AI 权重直接放到外部 QSPI 地址空间 |

## 2. 时钟与系统配置

| 模块 | 当前配置 | 来源 | 结论 |
|---|---|---|---|
| HSE | `25 MHz External Oscillator` | `.ioc` `RCC.HSE_VALUE=25000000` | 正确，和你之前反复确认的一致 |
| SYSCLK | `480 MHz` | `.ioc` `RCC.SYSCLKFreq_VALUE=480000000` | 当前工程是 480MHz 主频 |
| HCLK | `240 MHz` | `.ioc` `RCC.HCLKFreq_Value=240000000` | AHB 分频后 240MHz |
| APB1/APB2/APB3/APB4 | `120 MHz` | `.ioc` | 外设总线统一 120MHz |
| PLL1 | `M=5 N=192 P=2 Q=20 R=2` | `main.c` / `.ioc` | 用于系统主时钟 |
| PLL2/FMC | `M=2 N=32 P/Q/R=2`，FMC 时钟 `200 MHz` | `.ioc` / [fmc.c](../Core/Src/fmc.c) | 这部分已经按外部 SDRAM 需要配置 |
| USB 时钟 | `HSI48 = 48 MHz` | `.ioc` | 适合 USB CDC |
| CKPER | `HSI = 64 MHz` | `main.c` `PeriphCommonClock_Config()` | 当前只显式配置了 `CKPER` |
| I-Cache / D-Cache | `Enabled` | `.ioc` / `main.c` | 已开启 |

## 3. MPU 与内存区配置

| 区域 | 地址 | 大小 | 当前属性 | 备注 |
|---|---|---|---|---|
| DTCM | `0x20000000` | `128KB` | 可缓存、可缓冲 | 默认内部高速 RAM |
| AXI SRAM | `0x24000000` | `512KB` | 可缓存、共享 | 当前主数据区 |
| SRAM D2 | `0x30000000` | `512KB` | 可缓存、可缓冲 | 当前 AI 输出常放这里 |
| SRAM D3 | `0x38000000` | `64KB` | 可缓存、可缓冲 | 小容量 |
| 外设/外部区 | `0x60000000` | `256MB` | 不缓存、不缓冲 | 外部总线窗口 |
| SDRAM | `0xC0000000` | `32MB` | **不可执行、不可缓存、不可缓冲** | 当前专门给 AI/图像缓冲准备 |
| 外部 Flash 窗口 | `0x80000000` | `256MB` | 已建 MPU 区，但**当前未接实际 QSPI 配置** | 只是 MPU 区，不代表 QUADSPI 已能用 |

补充：

- [main.c](../Core/Src/main.c) 已把 `Region5` 配成 `0xC0000000 / 32MB / non-cacheable / non-executable`。
- [STM32H743IITX_FLASH.ld](../STM32H743IITX_FLASH.ld) 已经有：
  - `SDRAM (xrw) : ORIGIN = 0xC0000000, LENGTH = 32M`
  - `.dcmi_dma_buffer`
  - `.ai_sdram_buffer`
  - `.RAM_SDRAM`

这说明当前工程已经不是“只在 CubeMX 里点了 SDRAM”，而是**链接脚本也已经接上了**。

## 4. FMC / SDRAM 当前配置

### 4.1 CubeMX 生成层

| 项目 | 当前配置 | 来源 |
|---|---|---|
| Bank | `FMC_SDRAM_BANK1` | `.ioc` / `fmc.c` |
| Column bits | `9` | `.ioc` / `fmc.c` |
| Row bits | `13` | `.ioc` / `fmc.c` |
| Data width | `16-bit` | `fmc.c` |
| Internal banks | `4` | `fmc.c` |
| CAS latency | `3` | `.ioc` / `fmc.c` |
| SDCLK | `FMC_SDRAM_CLOCK_PERIOD_2` | `.ioc` / `fmc.c` |
| Read burst | `Enable` | `.ioc` / `fmc.c` |
| Read pipe delay | `1` | `.ioc` / `fmc.c` |
| LoadToActiveDelay | `2` | `.ioc` / `fmc.c` |
| ExitSelfRefreshDelay | `8` | `.ioc` / `fmc.c` |
| SelfRefreshTime | `6` | `.ioc` / `fmc.c` |
| RowCycleDelay | `6` | `.ioc` / `fmc.c` |
| RPDelay | `2` | `.ioc` / `fmc.c` |
| RCDDelay | `2` | `.ioc` / `fmc.c` |
| WriteRecoveryTime | `4` | `.ioc` / `fmc.c` |
| FMC 时钟源 | `PLL2 @ 200MHz` | `.ioc` / `fmc.c` |

### 4.2 当前代码补充层

| 项目 | 当前配置 | 来源 | 说明 |
|---|---|---|---|
| 上电初始化命令序列 | 已补 | [sdram_port.c](../Core/Src/sdram_port.c) | 在 `MX_FMC_Init()` 的 USER CODE 中调用 |
| 刷新计数 | `761` | `sdram_port.c` / `sdram_app.h` | 和正点原子例程一致 |
| SDRAM 段属性 | `.RAM_SDRAM` | [sdram_port.h](../Core/Inc/sdram_port.h) | 用户变量可直接放 SDRAM |
| 基础测试 | 已有 | `sdram_port.c` / `project_app.c` | 方便快速验链路 |

### 4.3 当前需要注意的冲突

| 项目 | 当前状态 | 风险 |
|---|---|---|
| `fmc.c` 初始化后又调用 `SDRAM_Port_InitSequence()` | CAS=3 | 正常 |
| `sdram_app.c` 里 `SDRAM_App_InitSafe()` 仍然会再发一遍初始化序列 | **CAS=2** | **和 `fmc.c` 当前 CAS=3 不一致** |

结论：

- **当前 CubeMX 层是 CAS3**
- **当前 `sdram_port.c` 也是 CAS3**
- **只有 `sdram_app.c` 还保留 CAS2**

后面如果继续用 `SDRAM_App_InitSafe()`，建议把它统一到 CAS3，不要两套口径并存。

## 5. DCMI / 摄像头当前配置

| 项目 | 当前配置 | 来源 | 结论 |
|---|---|---|---|
| 同步模式 | `Hardware` | `dcmi.c` | 正常 |
| 数据位宽 | `8-bit` | `dcmi.c` | 对应 OV2640 D0~D7 |
| PCLK 极性 | `Rising` | `.ioc` / `dcmi.c` | 当前稳定配置 |
| VSYNC 极性 | `Low` | `.ioc` / `dcmi.c` | 当前稳定配置 |
| HSYNC 极性 | `Low` | `.ioc` / `dcmi.c` | 当前稳定配置 |
| CaptureRate | `All frame` | `dcmi.c` | 正常 |
| DCMI JPEGMode | `Disable` | `.ioc` / `dcmi.c` | 当前是“采传感器输出流，再自己识别 JPEG 头尾”这条路线 |
| DMA | `DMA1_Stream0` | `.ioc` / `dcmi.c` | 已接好 |
| DMA 方向 | `Periph -> Memory` | `.ioc` / `dcmi.c` | 正常 |
| DMA 数据对齐 | `Word/Word` | `.ioc` / `dcmi.c` | 当前和你的抓图代码匹配 |
| DMA 模式 | `Circular` | `.ioc` / `dcmi.c` | 当前摄像头持续采集所需 |
| DMA FIFO | `Enable, HalfFull` | `.ioc` / `dcmi.c` | 正常 |

### DCMI 当前引脚

| 信号 | 引脚 |
|---|---|
| PIXCLK | `PA6` |
| HSYNC | `PH8` |
| VSYNC | `PB7` |
| D0 | `PC6` |
| D1 | `PC7` |
| D2 | `PC8` |
| D3 | `PC9` |
| D4 | `PC11` |
| D5 | `PD3` |
| D6 | `PB8` |
| D7 | `PB9` |

## 6. JPEG / DMA2D / MDMA 当前配置

| 模块 | 当前配置 | 来源 | 结论 |
|---|---|---|---|
| JPEG 外设 | 已启用 | `.ioc` / `jpeg.c` | 可用 |
| JPEG RGB 格式 | `RGB565` | `.ioc` | 适合当前 LCD / AI 预处理链路 |
| MDMA In FIFO | `MDMA_Channel0` | `.ioc` / `jpeg.c` | 已接入 |
| MDMA Out FIFO | `MDMA_Channel1` | `.ioc` / `jpeg.c` | 已接入 |
| DMA2D 模式 | `M2M_PFC` | `.ioc` | 已用于 YCbCr -> RGB565 |
| DMA2D 前景输入 | `YCBCR` | `.ioc` | 和 JPEG 硬解输出匹配 |
| DMA2D 输出 | `RGB565` | `.ioc` | 当前代码路径匹配 |
| Chroma subsampling | `4:2:2` | `.ioc` | 当前工程按这个处理 |

## 7. 串口与 USB 当前配置

| 模块 | 当前配置 | 来源 | 结论 |
|---|---|---|---|
| USART1 | `PA9/PA10, 115200, 8N1` | `.ioc` / `usart.c` | 当前主调试串口 |
| USART2 | `PA2/PA3, 115200, 8N1` | `.ioc` / `usart.c` | 备用串口 |
| USB_DEVICE | `CDC FS` | `.ioc` | 已启用虚拟串口 |
| USB 引脚 | `PA11/PA12` | `.ioc` | 正常 |

## 8. X-CUBE-AI 当前配置

### 8.1 当前挂载的模型

| 项目 | 当前配置 | 来源 |
|---|---|---|
| 模型文件 | `<local-workspace>\tensor_leaf_ai\runs\leaf_classifier_trial_224_6class_v2\leaf_classifier_int8.tflite` | `.ioc` / AI report |
| 模型类型 | `TFLITE` | `.ioc` / AI report |
| 输入 | `(1,224,224,3)` `ai_u8` | AI report |
| 输出 | `(1,6)` `ai_u8` | AI report |
| 权重 | `98,328 B` | AI report |
| 激活 | `832,784 B` | AI report |
| MACC | `241,517,212` | AI report |
| `copyWeightToRam` | `false` | `.ioc` |

### 8.2 当前 AI 结论

| 项目 | 当前状态 | 说明 |
|---|---|---|
| 当前 AI 不是 YOLO | 是 | 现在工程里挂的是 6 分类 TFLite |
| 激活是否需要外部内存 | 需要 | 832KB 已经比较大，当前工程确实在往 SDRAM 放 |
| 权重是否需要外部 Flash | 当前这个模型不强制需要 | 权重只有约 98KB |
| Memory Map 里是否已登记 SDRAM/QSPI 给 CubeAI GUI 使用 | **没有** | `.ioc` 的 `MEMORYMAP` 只有内部 RAM/FLASH |

## 9. 当前未启用但后续可能要加的配置

### 9.1 QUADSPI

| 项目 | 当前状态 | 说明 |
|---|---|---|
| QUADSPI 外设 | **未启用** | 当前 `.ioc` 的 `Mcu.IPNb=18` 里没有 QUADSPI |
| W25Q256 驱动 | 当前工程未由 CubeMX 配出 | 你板子硬件上有，但工程里还没接入 |
| 外部权重直读 | 目前不具备 | 没有 memory-mapped QSPI，就不能把 AI 权重直接放到外部 Flash 地址空间 |

### 9.2 如果后面要上更大的 YOLO / 外部权重

建议补的配置项：

| 模块 | 建议 |
|---|---|
| QUADSPI | 在 CubeMX 里正式启用 |
| 外部 Flash 地址窗口 | 明确成 `0x90000000` 一类的 memory-mapped 区 |
| MEMORYMAP | 把 `SDRAM` 和 `QSPI` 都登记进去 |
| MPU | 给 QSPI 区单独加只读、可缓存、不可执行的 region |
| 链接脚本 | 增加权重段，例如 `.ai_ext_flash` |
| CubeAI | 再看 GUI 是否能直接选外部区，否则手工放段 |

## 10. 最后给你的直接结论

### 10.1 现在已经配好的

- `HSE 25MHz`
- `480MHz 主频`
- `FMC + SDRAM`
- `SDRAM 链接段`
- `SDRAM MPU`
- `DCMI + DMA`
- `JPEG + MDMA`
- `DMA2D`
- `USB CDC`
- `USART1/USART2`
- `X-CUBE-AI`

### 10.2 现在最需要注意的

- 当前工程 **不是 YOLO 工程**，而是 **224x224 的 TFLite 分类工程**
- 当前工程 **还没有 QUADSPI**
- 当前工程 **FMC/SDRAM 是 CAS3**
- 当前工程 **`sdram_app.c` 里还有一套 CAS2 初始化逻辑，后面最好统一**

### 10.3 如果你接下来继续沿当前工程走

当前最稳的路线是：

1. 保持 `OV2640 -> JPEG -> 硬解 -> 224x224 -> TFLite 分类`
2. SDRAM 继续只放：
   - 图像大缓冲
   - AI activations
   - 用户自定义 SDRAM 变量
3. 不要把“当前已配好的 SDRAM”误认为“已经配好了外部 AI 权重存储”
4. 如果后面真的要上大模型，再单独加 `QUADSPI + MEMORYMAP + 外部权重段`
