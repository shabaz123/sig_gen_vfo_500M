# Host Unit Test Runner for VFO Project (MinGW-w64 C++17)

param(
    [string]$DumpScreensDir = ""
)

$ErrorActionPreference = "Stop"

$env:Path = "C:\DEV\vhd_mounts\msys2\msys64\mingw64\bin;" + $env:Path

$outDir = "build-host-tests"
if (-not (Test-Path $outDir)) {
    New-Item -ItemType Directory -Force $outDir | Out-Null
}

$exePath = Join-Path $outDir "host_tests.exe"

Write-Host "Compiling host unit tests..."
g++.exe -static -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter `
    -Isrc -Isrc/graphics/fonts -Imockup/aa_fonts -Ireference `
    tests/host_tests.cpp `
    src/storage/nvram.cpp `
    src/model/tuning_model.cpp `
    src/model/if_profile_model.cpp `
    src/model/memory_model.cpp `
    src/model/config_engine.cpp `
    src/graphics/graphics.cpp `
    src/graphics/aa_font.cpp `
    src/ui/color_schemes.cpp `
    src/ui/ui_widgets.cpp `
    src/ui/app_controller.cpp `
    src/ui/screens/text_entry.cpp `
    src/ui/screens/vfo_mem_view.cpp `
    src/ui/screens/menu_and_splash.cpp `
    src/ui/screens/mem_edit_and_multi.cpp `
    src/ui/screens/browser_and_groups.cpp `
    src/ui/screens/if_color_config_spec.cpp `
    src/tui/tui_renderer.cpp `
    src/tui/tui_input.cpp `
    src/tui/tui_views.cpp `
    -x c `
    mockup/aa_fonts/barlow_condensed_semibold_10.c `
    mockup/aa_fonts/barlow_semicondensed_medium_15.c `
    mockup/aa_fonts/dejavu_sans_12.c `
    mockup/aa_fonts/dejavu_sans_bold_12.c `
    mockup/aa_fonts/inconsolata_70_bold_22.c `
    mockup/aa_fonts/inconsolata_bold_22.c `
    mockup/aa_fonts/smallwide_10.c `
    -o $exePath

if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if ($DumpScreensDir -ne "") {
    & $exePath --dump-screens $DumpScreensDir
} else {
    & $exePath
}
exit $LASTEXITCODE
