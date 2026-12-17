# MS Windows PowerShell Build Script for Pi Pico / Pico W - VFO-OS

param(
    [ValidateSet("basic", "wlan")]
    [string]$Target = "basic",

    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

$msysGcc = "C:/DEV/vhd_mounts/msys2/msys64/mingw64/bin/gcc.exe"
$msysGxx = "C:/DEV/vhd_mounts/msys2/msys64/mingw64/bin/g++.exe"
if (Test-Path $msysGcc) {
    $env:CC  = $msysGcc
    $env:CXX = $msysGxx
}

if (-not $env:PICO_SDK_PATH) {
    $env:PICO_SDK_PATH = "C:\DEV\projects\pico\pico-sdk"
}

$env:Path =
    "C:\DEV\vhd_mounts\msys2\msys64\mingw64\bin;" +
    "C:\DEV\arm_gnu_toolchains\15.2.rel1\bin;" +
    "C:\DEV\tools\bin;" +
    "C:\DEV\tools\cmake\bin;" +
    $env:Path

switch ($Target) {
    "wlan"  { $picoBoard = "pico_w" }
    "basic" { $picoBoard = "pico" }
}

$buildDir = "build-$picoBoard-$Config"

Write-Host ""
Write-Host "========================================"
Write-Host " Building VFO-OS Firmware ($Config)"
Write-Host " Target board: $picoBoard"
Write-Host "========================================"
Write-Host ""

Write-Host "ARM Compiler:"
arm-none-eabi-gcc --version | Select-Object -First 1

if ($env:CC -and (Test-Path $env:CC)) {
    Write-Host "WIN Compiler for picotool:"
    & $env:CC --version | Select-Object -First 1
} else {
    Write-Host "Using pre-built picotool from C:\DEV\tools\picotool\picotool"
}

Write-Host ""

cmake `
    -S . `
    -B $buildDir `
    -G Ninja `
    "-DCMAKE_BUILD_TYPE:STRING=$Config" `
    "-DPICO_BOARD:STRING=$picoBoard" `
    "-Dpicotool_DIR=C:\DEV\tools\picotool\picotool"

cmake --build $buildDir
