param(
  [switch]$FixMpu
)

$ErrorActionPreference = "Stop"

$protectDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectDir = Split-Path -Parent $protectDir
$baselineDir = Join-Path $protectDir "baseline"
$listPath = Join-Path $protectDir "protected-files.txt"

$errors = New-Object System.Collections.Generic.List[string]
$warnings = New-Object System.Collections.Generic.List[string]

function Read-Text($relativePath) {
  $path = Join-Path $projectDir $relativePath
  if (!(Test-Path -LiteralPath $path)) {
    $errors.Add("missing file: $relativePath")
    return ""
  }
  return Get-Content -LiteralPath $path -Raw
}

function Require-Text($relativePath, $pattern, $message) {
  $text = Read-Text $relativePath
  if ($text -notmatch $pattern) {
    $errors.Add($message)
  }
}

function Warn-Text($relativePath, $pattern, $message) {
  $text = Read-Text $relativePath
  if ($text -notmatch $pattern) {
    $warnings.Add($message)
  }
}

function Fix-MainMpuSdramRegion {
  $mainPath = Join-Path $projectDir "Core/Src/main.c"
  $main = Get-Content -LiteralPath $mainPath -Raw
  $pattern = '(?s)MPU_InitStruct\.Number\s*=\s*MPU_REGION_NUMBER5;.*?MPU_InitStruct\.BaseAddress\s*=\s*0xC0000000;.*?HAL_MPU_ConfigRegion\(&MPU_InitStruct\);'
  $replacement = @'
MPU_InitStruct.Number = MPU_REGION_NUMBER5;
  MPU_InitStruct.BaseAddress = 0xC0000000;
  MPU_InitStruct.Size = MPU_REGION_SIZE_32MB;
  /* SDRAM for AI activations and image buffers: normal, non-cacheable data memory. */
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL1;
  MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
'@

  if ($main -notmatch $pattern) {
    $errors.Add("cannot locate SDRAM MPU region in Core/Src/main.c; fix manually")
    return
  }

  $fixed = [regex]::Replace($main, $pattern, $replacement, 1)
  if ($fixed -ne $main) {
    Set-Content -LiteralPath $mainPath -Value $fixed -NoNewline
    Write-Host "fixed: Core/Src/main.c SDRAM MPU region restored"
  }
}

if ($FixMpu) {
  Fix-MainMpuSdramRegion
}

# main.c: the custom application entry must stay inside a USER CODE block.
Require-Text "Core/Src/main.c" '#include\s+"project_app\.h"' "main.c lost project_app.h include"
Require-Text "Core/Src/main.c" 'ProjectApp_Run\s*\(\s*\)\s*;' "main.c lost ProjectApp_Run() entry"
Require-Text "Core/Src/main.c" 'RCC_OscInitStruct\.HSEState\s*=\s*RCC_HSE_ON\s*;' "main.c HSE is not RCC_HSE_ON"
Require-Text "Core/Src/main.c" 'RCC_OscInitStruct\.PLL\.PLLSource\s*=\s*RCC_PLLSOURCE_HSE\s*;' "main.c PLL source is not HSE"

# SDRAM MPU: this is the most fragile CubeMX-generated area.
$mainText = Read-Text "Core/Src/main.c"
$sdramMpuOk = (
  $mainText -match 'MPU_InitStruct\.BaseAddress\s*=\s*0xC0000000\s*;' -and
  $mainText -match 'MPU_InitStruct\.Size\s*=\s*MPU_REGION_SIZE_32MB\s*;' -and
  $mainText -match 'MPU_InitStruct\.TypeExtField\s*=\s*MPU_TEX_LEVEL1\s*;' -and
  $mainText -match 'MPU_InitStruct\.DisableExec\s*=\s*MPU_INSTRUCTION_ACCESS_DISABLE\s*;' -and
  $mainText -match 'MPU_InitStruct\.IsShareable\s*=\s*MPU_ACCESS_NOT_SHAREABLE\s*;' -and
  $mainText -match 'MPU_InitStruct\.IsCacheable\s*=\s*MPU_ACCESS_NOT_CACHEABLE\s*;' -and
  $mainText -match 'MPU_InitStruct\.IsBufferable\s*=\s*MPU_ACCESS_NOT_BUFFERABLE\s*;'
)
if (!$sdramMpuOk) {
  $errors.Add("main.c SDRAM MPU region is not safe for AI/SDRAM; run this script with -FixMpu")
}

# DCMI/camera: OV2640 outputs JPEG bytes, but STM32 DCMI JPEG mode must stay disabled.
Require-Text "Core/Src/dcmi.c" 'hdcmi\.Init\.JPEGMode\s*=\s*DCMI_JPEG_DISABLE\s*;' "dcmi.c JPEGMode must be DCMI_JPEG_DISABLE"
Require-Text "Core/Src/dcmi.c" 'hdcmi\.Init\.PCKPolarity\s*=\s*DCMI_PCKPOLARITY_RISING\s*;' "dcmi.c PCLK polarity changed"
Require-Text "Core/Src/dcmi.c" 'hdcmi\.Init\.VSPolarity\s*=\s*DCMI_VSPOLARITY_LOW\s*;' "dcmi.c VSYNC polarity changed"
Require-Text "Core/Src/dcmi.c" 'hdcmi\.Init\.HSPolarity\s*=\s*DCMI_HSPOLARITY_LOW\s*;' "dcmi.c HREF polarity changed"
Require-Text "Core/Src/dcmi.c" 'hdcmi\.Init\.ExtendedDataMode\s*=\s*DCMI_EXTEND_DATA_8B\s*;' "dcmi.c data width changed"
Require-Text "Core/Src/dcmi.c" 'hdma_dcmi\.Init\.Mode\s*=\s*DMA_CIRCULAR\s*;' "dcmi.c DCMI DMA is not circular"

# Custom runtime switches.
Require-Text "Core/Inc/ov2640_config.h" '#define\s+OV2640_USE_DCMI_DMA\s+1U' "ov2640_config.h DCMI/DMA disabled"
Require-Text "Core/Inc/ov2640_config.h" '#define\s+OV2640_CAMERA_BASELINE_TEST\s+1U' "ov2640_config.h is not in camera baseline mode"
Require-Text "Core/Inc/ov2640_config.h" '#define\s+LEAF_AI_USE_CUBE_TEMPLATE\s+0U' "Cube AI template loop should stay disabled"

# X-CUBE-AI: input/output must be user managed.
Require-Text "X-CUBE-AI/App/network_1_generate_report.txt" "input\s+1/1.*user" "network_1 input is not user allocated"
Require-Text "X-CUBE-AI/App/network_1_generate_report.txt" "output\s+1/1.*user" "network_1 output is not user allocated"
Warn-Text "Debug/X-CUBE-AI/App/subdir.mk" 'network_1\.c' "Debug makefile does not mention network_1.c; clean/rebuild may be needed"
Warn-Text "Debug/X-CUBE-AI/App/subdir.mk" 'network_1_data\.c' "Debug makefile does not mention network_1_data.c; clean/rebuild may be needed"

# Linker sections used by camera, AI and SDRAM.
Require-Text "STM32H743IITX_FLASH.ld" 'SDRAM\s*\(xrw\)\s*:\s*ORIGIN\s*=\s*0xC0000000,\s*LENGTH\s*=\s*32M' "linker script lost SDRAM memory region"
Require-Text "STM32H743IITX_FLASH.ld" '\.dcmi_dma_buffer' "linker script lost .dcmi_dma_buffer"
Require-Text "STM32H743IITX_FLASH.ld" '\.ai_sdram_buffer' "linker script lost .ai_sdram_buffer"
Require-Text "STM32H743IITX_FLASH.ld" '\.RAM_SDRAM' "linker script lost .RAM_SDRAM"

# IOC clock sanity: this catches the 25 MHz HSE being changed back to 8 MHz.
Require-Text "1.ioc" 'RCC\.HSE_VALUE=25000000' "1.ioc HSE_VALUE is not 25 MHz"
Require-Text "1.ioc" 'RCC\.FMCCLockSelection=RCC_FMCCLKSOURCE_PLL2' "1.ioc FMC clock source is not PLL2"
Require-Text "1.ioc" 'DCMI\.JPEGMode=DCMI_JPEG_DISABLE' "1.ioc DCMI JPEG mode changed"

# Optional baseline diff, if a baseline folder exists.
if ((Test-Path -LiteralPath $baselineDir) -and (Test-Path -LiteralPath $listPath)) {
  $changed = @()
  $missing = @()

  Get-Content -LiteralPath $listPath | Where-Object {
    $_.Trim() -ne "" -and !$_.Trim().StartsWith("#")
  } | ForEach-Object {
    $relative = $_.Trim().Replace("/", [IO.Path]::DirectorySeparatorChar)
    $current = Join-Path $projectDir $relative
    $baseline = Join-Path $baselineDir $relative

    if (!(Test-Path -LiteralPath $current)) {
      $missing += $_.Trim()
      return
    }
    if (!(Test-Path -LiteralPath $baseline)) {
      $changed += "$($_.Trim()) (no baseline)"
      return
    }
    $currentHash = (Get-FileHash -LiteralPath $current -Algorithm SHA256).Hash
    $baselineHash = (Get-FileHash -LiteralPath $baseline -Algorithm SHA256).Hash
    if ($currentHash -ne $baselineHash) {
      $changed += $_.Trim()
    }
  }

  if ($missing.Count -gt 0) {
    $warnings.Add("baseline missing protected files: $($missing -join ', ')")
  }
  if ($changed.Count -gt 0) {
    $warnings.Add("protected files changed versus baseline: $($changed -join ', ')")
  }
}

if ($warnings.Count -gt 0) {
  Write-Host "Warnings:"
  $warnings | ForEach-Object { Write-Host "  - $_" }
}

if ($errors.Count -gt 0) {
  Write-Host "Errors:"
  $errors | ForEach-Object { Write-Host "  - $_" }
  Write-Host ""
  Write-Host "CubeMX protection check: FAILED"
  exit 1
}

Write-Host "CubeMX protection check: OK"
exit 0
