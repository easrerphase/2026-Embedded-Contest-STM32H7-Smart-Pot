# STM32H743 + OV2640 + SDRAM + X-CUBE-AI 工程说明

本工程用于在 `STM32H743IIT6` 上完成以下链路：

```text
OV2640 输出 JPEG
  -> STM32H743 DCMI + DMA 采集
  -> 扫描 JPEG 帧头/帧尾
  -> USB CDC 输出图片到上位机
  -> STM32 硬件 JPEG 解码
  -> DMA2D 转 RGB565
  -> 预处理为 224x224x3 RGB 输入
  -> X-CUBE-AI 分类推理
  -> 串口输出识别结果
```

## 1. 当前工程特点

- `main.c` 只保留底层启动、时钟和 MPU 配置。
- 所有业务初始化和主循环统一收敛到：
  - [project_app.c](Core/Src/project_app.c)
- 摄像头、JPEG、AI、SDRAM 都拆成独立模块，降低 CubeMX 重新生成时的冲突风险。
- 当前默认工作模式由：
  - [ov2640_config.h](Core/Inc/ov2640_config.h)
  中的宏控制。

## 2. 文件夹说明

- `Core`
  说明：应用代码和 CubeMX 生成源码。
- `Drivers`
  说明：HAL、CMSIS 等底层驱动。
- `Middlewares`
  说明：USB Device、AI runtime 等中间件。
- `USB_DEVICE`
  说明：USB CDC 设备层。
- `X-CUBE-AI`
  说明：CubeAI 生成文件。
- `tools`
  说明：上位机接图脚本和辅助工具。
- `docs`
  说明：使用、设计、维护文档。
- `CubeMX_Protect`
  说明：Generate Code 前后的保护和检查工具。

## 3. 代码结构

### 3.1 CubeMX 生成层

这些文件主要由 CubeMX 维护：

- `Core/Src/main.c`
- `Core/Src/dcmi.c`
- `Core/Src/dma.c`
- `Core/Src/dma2d.c`
- `Core/Src/fmc.c`
- `Core/Src/jpeg.c`
- `Core/Src/mdma.c`
- `Core/Src/usart.c`
- `USB_DEVICE/*`
- `X-CUBE-AI/App/app_x-cube-ai.c`

### 3.2 自定义应用层

这些文件是主要业务代码，不应由 CubeMX 覆盖：

- [project_app.c](Core/Src/project_app.c)
  说明：应用层统一入口，负责测试模式选择、初始化顺序和主循环。
- [ov2640_app.c](Core/Src/ov2640_app.c)
  说明：摄像头初始化、拍照、JPEG 扫描、USB/UART 输出、AI 调用。
- [ov2640_sccb.c](Core/Src/ov2640_sccb.c)
  说明：OV2640 寄存器读写和 SCCB 时序。
- [leaf_ai_app.c](Core/Src/leaf_ai_app.c)
  说明：AI 输入输出绑定、推理调用、结果阈值判断。
- [leaf_ai_jpeg_hw.c](Core/Src/leaf_ai_jpeg_hw.c)
  说明：JPEG 硬解码和 DMA2D 颜色转换。
- [sdram_app.c](Core/Src/sdram_app.c)
  说明：SDRAM 上电初始化命令和基础测试。
- [sdram_port.c](Core/Src/sdram_port.c)
  说明：SDRAM 端口级验证和输出辅助。

## 4. 文档入口

- [文档总索引](docs/README.md)
- [工程使用说明](docs/guides/PROJECT_USAGE_GUIDE.md)
- [OV2640 移植指南](docs/guides/OV2640_PORTING_GUIDE.md)
- [OV2640 技术说明](docs/design/OV2640_CAMERA_TECHNICAL_NOTE.md)
- [植物 AI 系统设计说明](docs/design/PLANT_AI_SYSTEM_DESIGN.md)
- [CubeMX 保护指南](docs/maintenance/CUBEMX_PROTECTION_GUIDE.md)
- [CubeMX 本地保护目录说明](CubeMX_Protect/README.md)

## 5. 当前建议

- 若要继续改外设配置，优先在 CubeMX 中完成，再生成代码。
- 若要继续改业务逻辑，优先改 `project_app.c`、`ov2640_app.c`、`leaf_ai_app.c`。
- 生成代码后先执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\CubeMX_Protect\check-after-cubemx.ps1
```

再决定是否接受生成结果。
