# CubeMX 生成后保护说明

这个目录用于防止 CubeMX 重新生成代码后，把摄像头、SDRAM、AI 相关的关键配置覆盖掉。

## 生成前

在 CubeMX 里确认：

- `Project Manager > Code Generator > Keep User Code` 已开启。
- 不要删除自定义文件：`project_app.c`、`ov2640_app.c`、`leaf_ai_app.c`、`sdram_app.c` 等。
- DCMI 仍按当前稳定参数配置：8bit、PCLK 上升沿、VSYNC/HREF 低有效、DCMI JPEG Mode 关闭。
- HSE 输入频率保持 `25 MHz`，不要变成 `8 MHz Bypass`。

## 生成后必须先跑检查

在工程目录 `<project-root>` 下执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\CubeMX_Protect\check-after-cubemx.ps1
```

看到下面结果才继续烧录测试：

```text
CubeMX protection check: OK
```

## 如果提示 SDRAM MPU 被覆盖

执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\CubeMX_Protect\check-after-cubemx.ps1 -FixMpu
```

然后再执行一次普通检查：

```powershell
powershell -ExecutionPolicy Bypass -File .\CubeMX_Protect\check-after-cubemx.ps1
```

## 这个脚本重点检查什么

- `main.c` 里是否还包含 `project_app.h`。
- `main.c` 里是否还在 `USER CODE BEGIN SysInit` 调用了 `ProjectApp_Run();`。
- SDRAM `0xC0000000` 的 MPU 是否仍是普通、不可缓存、不可执行的数据内存。
- DCMI 是否仍是 `DCMI_JPEG_DISABLE`、8bit、正确极性。
- X-CUBE-AI 输入输出是否仍是 `user` 分配，不是 activations。
- 链接脚本是否还保留 `.dcmi_dma_buffer`、`.ai_sdram_buffer`、`.RAM_SDRAM`。
- `1.ioc` 里 HSE 是否仍是 `25 MHz`，FMC 时钟源是否仍是 PLL2。

## 当前工程原则

- 业务入口只放在 `main.c` 的 USER CODE 区：`ProjectApp_Run();`
- 摄像头、AI、SDRAM 的实际逻辑放在自定义文件，减少 CubeMX 覆盖风险。
- 生成文件里能不手改就不手改，必须手改的地方用本脚本检查。
