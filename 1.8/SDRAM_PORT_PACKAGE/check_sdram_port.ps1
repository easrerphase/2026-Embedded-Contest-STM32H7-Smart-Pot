param(
  [Parameter(Mandatory=$true)]
  [string]$ProjectDir
)

$ErrorActionPreference = "Stop"

function Test-Text {
  param(
    [string]$Path,
    [string]$Pattern,
    [string]$Name
  )

  if (-not (Test-Path -LiteralPath $Path)) {
    Write-Output "MISS file: $Path"
    return
  }

  $hit = Select-String -LiteralPath $Path -Pattern $Pattern -SimpleMatch -Quiet
  if ($hit) {
    Write-Output "OK   $Name"
  } else {
    Write-Output "MISS $Name"
  }
}

function Test-AnyText {
  param(
    [string[]]$Paths,
    [string]$Pattern,
    [string]$Name
  )

  foreach ($Path in $Paths) {
    if ((Test-Path -LiteralPath $Path) -and
        (Select-String -LiteralPath $Path -Pattern $Pattern -SimpleMatch -Quiet)) {
      Write-Output "OK   $Name"
      return
    }
  }

  Write-Output "MISS $Name"
}

function Test-AnyPattern {
  param(
    [string]$Path,
    [string[]]$Patterns,
    [string]$Name
  )

  foreach ($Pattern in $Patterns) {
    if ((Test-Path -LiteralPath $Path) -and
        (Select-String -LiteralPath $Path -Pattern $Pattern -SimpleMatch -Quiet)) {
      Write-Output "OK   $Name"
      return
    }
  }

  Write-Output "MISS $Name"
}

function Test-Regex {
  param(
    [string]$Path,
    [string]$Pattern,
    [string]$Name
  )

  if (-not (Test-Path -LiteralPath $Path)) {
    Write-Output "MISS file: $Path"
    return
  }

  $hit = Select-String -LiteralPath $Path -Pattern $Pattern -Quiet
  if ($hit) {
    Write-Output "OK   $Name"
  } else {
    Write-Output "MISS $Name"
  }
}

$ioc = Get-ChildItem -LiteralPath $ProjectDir -Filter *.ioc | Select-Object -First 1
if ($null -eq $ioc) {
  Write-Output "MISS .ioc file"
} else {
  Write-Output "IOC  $($ioc.FullName)"
  Test-Text $ioc.FullName "PC0.Signal=FMC_SDNWE" "PC0 FMC_SDNWE"
  Test-Text $ioc.FullName "PC2_C.Signal=FMC_SDNE0" "PC2_C FMC_SDNE0"
  Test-Text $ioc.FullName "PC3_C.Signal=FMC_SDCKE0" "PC3_C FMC_SDCKE0"
  Test-Text $ioc.FullName "FMC.CASLatency1=FMC_SDRAM_CAS_LATENCY_3" "CAS latency 3"
  Test-Text $ioc.FullName "FMC.ReadPipeDelay1=FMC_SDRAM_RPIPE_DELAY_1" "Read pipe delay 1"
  Test-Text $ioc.FullName "FMC.WriteRecoveryTime1=4" "Write recovery 4"
  Test-AnyPattern $ioc.FullName @(
    "CORTEX_M7.BaseAddress_S-Cortex_Memory_Protection_Unit_Region5_Settings_S=0xC0000000",
    "CORTEX_M7.BaseAddress-Cortex_Memory_Protection_Unit_Region5_Settings=0xC0000000"
  ) "MPU SDRAM base"
  Test-AnyPattern $ioc.FullName @(
    "CORTEX_M7.Size_S-Cortex_Memory_Protection_Unit_Region5_Settings_S=MPU_REGION_SIZE_32MB",
    "CORTEX_M7.Size-Cortex_Memory_Protection_Unit_Region5_Settings=MPU_REGION_SIZE_32MB"
  ) "MPU SDRAM size"
}

Test-Text (Join-Path $ProjectDir "Core\Inc\sdram_port.h") "SDRAM_Port_InitSequence" "sdram_port.h"
Test-Text (Join-Path $ProjectDir "Core\Src\sdram_port.c") "SDRAM_Port_InitSequence" "sdram_port.c"
Test-Text (Join-Path $ProjectDir "Core\Src\main.c") '#include "sdram_port.h"' "main include"
Test-Text (Join-Path $ProjectDir "Core\Src\main.c") "SDRAM_SECTION uint32_t SDRAM_Buf1" "main SDRAM section variables"
Test-Text (Join-Path $ProjectDir "Core\Src\main.c") "SDRAM_Port_PrintBasicTest" "main basic test call"
Test-AnyText @((Join-Path $ProjectDir "Core\Src\main.c"), (Join-Path $ProjectDir "Core\Src\fmc.c")) "SDRAM_Port_InitSequence(&hsdram1)" "MX_FMC init sequence call"
Test-AnyText @((Join-Path $ProjectDir "Core\Src\stm32h7xx_hal_msp.c"), (Join-Path $ProjectDir "Core\Src\fmc.c")) "HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC2" "PC2 analog switch close"
Test-AnyText @((Join-Path $ProjectDir "Core\Src\stm32h7xx_hal_msp.c"), (Join-Path $ProjectDir "Core\Src\fmc.c")) "HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC3" "PC3 analog switch close"

$ldFiles = Get-ChildItem -LiteralPath $ProjectDir -Filter *.ld
foreach ($ld in $ldFiles) {
  Test-Regex $ld.FullName "SDRAM\s+\(xrw\)\s*:\s*ORIGIN\s*=\s*0xC0000000,\s*LENGTH\s*=\s*32M" "$($ld.Name) SDRAM memory"
  Test-Text $ld.FullName ".RAM_SDRAM (NOLOAD)" "$($ld.Name) SDRAM section"
}
