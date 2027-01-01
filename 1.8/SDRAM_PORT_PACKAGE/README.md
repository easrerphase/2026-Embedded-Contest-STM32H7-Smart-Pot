# W9825G6KH-6 SDRAM Port Package

Target verified on STM32H743IITx + W9825G6KH-6.

Expected UART result:

```text
SDRAM Capacity:32768KB
SDRAM_Buf1 = 1
&SDRAM_Buf1 = 0xc0000000
SDRAM_Buf2 = 2
&SDRAM_Buf2 = 0xc0000004
SDRAM_Buf3 = 3
&SDRAM_Buf3 = 0xc0000008
SDRAM_Buf4 = 4
&SDRAM_Buf4 = 0xc000000c
*(0xC0000000) = 1
*(0xC0000004) = 2
*(0xC0000008) = 3
*(0xC000000c) = 4
```

## Files to copy

Copy these files into the target project:

```text
SDRAM_PORT_PACKAGE/Core/Inc/sdram_port.h  ->  Core/Inc/sdram_port.h
SDRAM_PORT_PACKAGE/Core/Src/sdram_port.c  ->  Core/Src/sdram_port.c
```

Then apply:

```text
linker_sdram_fragment.ld
cubemx_user_code_snippets.c
```

After CubeMX regeneration, run this optional read-only check:

```powershell
powershell -ExecutionPolicy Bypass -File .\SDRAM_PORT_PACKAGE\check_sdram_port.ps1 -ProjectDir <target-project-dir>
```

## CubeMX must match

Use the verified `.ioc` configuration from `PRJTEST.ioc` or `valid SDRAM.ioc`.

Critical FMC pins:

```text
PC0   = FMC_SDNWE
PC2_C = FMC_SDNE0
PC3_C = FMC_SDCKE0
PG8   = FMC_SDCLK
PF11  = FMC_SDNRAS
PG15  = FMC_SDNCAS
PE0   = FMC_NBL0
PE1   = FMC_NBL1
```

Critical SDRAM settings:

```text
FMC clock source = D1HCLK
HCLK3/FMC        = 200MHz
SDClockPeriod    = 2
SDCLK            = 100MHz
RefreshCount     = 761

Bank             = FMC_SDRAM_BANK1
Base             = 0xC0000000
Column bits      = 9
Row bits         = 13
Data width       = 16
Internal banks   = 4
CAS              = 3
ReadBurst        = Disable
ReadPipeDelay    = 1

LoadToActive     = 2
ExitSelfRefresh  = 8
SelfRefreshTime  = 6
RowCycleDelay    = 6
WriteRecovery    = 4
RPDelay          = 2
RCDDelay         = 2
```

## CubeMX overwrite safety

CubeMX should not overwrite manually added `sdram_port.c` and `sdram_port.h`.

CubeMX can overwrite or change:

```text
main.c
stm32h7xx_hal_msp.c
*.ld linker scripts
*.ioc
```

Keep all edits in USER CODE blocks where possible. Linker scripts are not protected, so re-check `.RAM_SDRAM` after regeneration.

## Main usage

1. Add `#include "sdram_port.h"` in `main.c USER CODE BEGIN Includes`.
2. Add `SDRAM_SECTION uint32_t SDRAM_Buf1..4;` in `USER CODE BEGIN 0`.
3. Add `SDRAM_Port_InitSequence(&hsdram1);` in `MX_FMC_Init USER CODE BEGIN FMC_Init 2`.
4. Add `SDRAM_Port_PrintBasicTest(...)` in `main USER CODE BEGIN 2` after `MX_FMC_Init()`.
5. Add `.RAM_SDRAM` to both linker scripts.

## Important

If the result falls back to 16KB or data aliases like `0x12345678 -> 0x12341234`, the FMC command pins are wrong or PC2_C/PC3_C analog switches are not closed.
