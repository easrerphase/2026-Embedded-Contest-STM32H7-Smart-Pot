# CubeMX 保护指南

本文档专门回答一个问题：

> 以后再点 `Generate Code`，哪些地方会被覆盖，怎样把损失降到最低？

## 1. 当前已经做过的保护

### 1.1 业务入口已移出 main.c

当前业务代码已经集中到：

- [project_app.c](../../Core/Src/project_app.c)

而 [main.c](../../Core/Src/main.c) 只保留：

- 时钟配置
- MPU 配置
- 一次 `ProjectApp_Run()` 调用

这意味着：

- 以后就算 `main.c` 被 CubeMX 重写
- 主要业务逻辑仍然留在独立文件中

### 1.2 摄像头、AI、SDRAM 独立成模块

这些文件都不属于 CubeMX 典型生成物：

- `ov2640_app.c`
- `ov2640_sccb.c`
- `leaf_ai_app.c`
- `leaf_ai_jpeg_hw.c`
- `sdram_app.c`
- `sdram_port.c`
- `project_app.c`

### 1.3 已保留本地保护脚本

目录：

- [CubeMX_Protect](../../CubeMX_Protect)

生成代码后执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\CubeMX_Protect\check-after-cubemx.ps1
```

## 2. 当前最容易被 CubeMX 覆盖的文件

### 2.1 高风险

- `Core/Src/main.c`
- `Core/Src/fmc.c`
- `Core/Src/dcmi.c`
- `Core/Src/dma.c`
- `Core/Src/dma2d.c`
- `Core/Src/jpeg.c`
- `Core/Src/mdma.c`
- `Core/Src/usart.c`
- `Core/Src/stm32h7xx_it.c`
- `Core/Src/stm32h7xx_hal_msp.c`
- `USB_DEVICE/*`
- `X-CUBE-AI/App/app_x-cube-ai.c`
- `STM32H743IITX_FLASH.ld`

### 2.2 中风险

- `Core/Inc/stm32h7xx_hal_conf.h`
- `.cproject`
- `.mxproject`
- `.project`

### 2.3 低风险

以下自定义文件通常不会被 CubeMX 直接改写，但工程重建时可能被编译配置遗漏：

- `Core/Src/project_app.c`
- `Core/Src/ov2640_app.c`
- `Core/Src/leaf_ai_app.c`
- `Core/Src/leaf_ai_jpeg_hw.c`
- `Core/Src/sdram_app.c`
- `Core/Src/sdram_port.c`

## 3. 每次 Generate Code 前怎么做

### 3.1 先确认修改目标

如果你改的是：

- 引脚
- 外设开关
- 时钟树
- DMA
- USB CDC
- X-CUBE-AI 配置

优先在 `1.ioc` 里改，不要先手改生成文件。

### 3.2 先看当前工作区是否干净

至少确认：

- 本次业务改动已经明确
- 不要在“半调试半试错”的状态下直接生成

### 3.3 备份

当前 `.ioc` 已打开以下保护更稳：

- `KeepUserCode=true`
- `BackupPrevious=true`
- `DeletePrevious=false`

但这不等于一定安全。

## 4. Generate Code 后必须检查什么

### 4.1 main.c

重点检查：

1. `USER CODE BEGIN Includes` 中是否仍包含：
   - `project_app.h`
2. `USER CODE BEGIN SysInit` 中是否仍调用：
   - `ProjectApp_Run();`
3. `MPU_Config()` 中 SDRAM 区域属性是否还正确

### 4.2 fmc.c

重点检查：

- SDRAM 参数是否被改回不合适的默认值
- GPIO 是否仍完整
- FMC 时钟源是否符合当前工程要求

### 4.3 dcmi.c

重点检查：

- `JPEGMode` 是否仍为 `DCMI_JPEG_DISABLE`
- 极性是否与摄像头当前稳定配置一致
- GPIO Pull 是否还在

### 4.4 usart.c / USB_DEVICE

重点检查：

- USART1 是否还正常初始化
- USB CDC 是否仍能枚举

### 4.5 app_x-cube-ai.c

重点检查：

- 不要让 Cube 模板循环抢走控制权
- 当前工程依赖：
  - `LEAF_AI_USE_CUBE_TEMPLATE = 0`

### 4.6 链接脚本

重点检查这些段是否还在：

- `.dcmi_dma_buffer`
- `.ai_internal_d1_buffer`
- `.ai_internal_d2_buffer`
- `.ai_sdram_buffer`
- `.RAM_SDRAM`

## 5. 当前仍然不能完全自动保护的点

### 5.1 MPU_Config

这是当前剩余的一个典型敏感点。

原因：

- `MPU_Config()` 本身位于 `main.c`
- CubeMX 可能重写函数体
- 但 SDRAM 的内存类型配置又非常关键

因此每次生成后必须人工复查：

- SDRAM 区域地址是否仍为 `0xC0000000`
- 属性是否仍是正常数据内存

### 5.2 时钟树

尤其注意：

- `HSE_VALUE`
- `HSEState`
- `PLLSource`
- HSE 是否被错误改成 `8MHz bypass`

这个问题不属于 AI 单独问题，而是会影响整个系统时钟。

## 6. 推荐的长期维护规则

### 6.1 生成文件只做两类修改

1. 能放进 `USER CODE` 的，只放进 `USER CODE`
2. 实在不能放的，必须在文档中单独列出复查点

### 6.2 业务逻辑只放在自定义模块

建议继续把后续功能都放进以下模块，不要再塞回生成文件：

- `project_app.c`
- `ov2640_app.c`
- `leaf_ai_app.c`
- `sdram_app.c`

### 6.3 每次生成后都跑保护脚本

这是最低成本的自检动作。

## 7. 推荐工作流

以后建议按这个顺序做：

1. 改 `.ioc`
2. `Generate Code`
3. 运行 `CubeMX_Protect\check-after-cubemx.ps1`
4. 复查高风险文件
5. 再编译、烧录、验证

不要反过来先生成、再盲目接受所有变化。
