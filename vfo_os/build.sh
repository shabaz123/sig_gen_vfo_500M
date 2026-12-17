#!/usr/bin/env bash
# Linux build script for Pi Pico / Pico W - VFO-OS

set -euo pipefail

Target="${1:-basic}"
Config="${2:-Release}"

case "$Target" in
    basic) picoBoard=pico ;;
    wlan)  picoBoard=pico_w ;;
    *) echo "Usage: $0 [basic|wlan] [Debug|Release|RelWithDebInfo]" >&2; exit 1 ;;
esac

case "$Config" in
    Debug|Release|RelWithDebInfo) ;;
    *) echo "Invalid build configuration: $Config" >&2; exit 1 ;;
esac

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

# Check the Pico SDK location.
if [[ -z "${PICO_SDK_PATH:-}" ]]; then
    echo "Error: PICO_SDK_PATH is not set." >&2
    echo 'Example: export PICO_SDK_PATH="$HOME/pico/pico-sdk"' >&2
    exit 1
fi

if [[ ! -f "$PICO_SDK_PATH/pico_sdk_init.cmake" ]]; then
    echo "Error: Invalid Pico SDK directory: $PICO_SDK_PATH" >&2
    exit 1
fi

export PICO_SDK_PATH
export CC="${CC:-gcc}"
export CXX="${CXX:-g++}"

# Check required build tools.
for tool in cmake ninja arm-none-eabi-gcc arm-none-eabi-g++ "$CC" "$CXX"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Error: Required build tool not found: $tool" >&2
        exit 1
    fi
done

buildDir="build-$picoBoard-$Config"

printf '\n========================================\n Building VFO-OS Firmware (%s)\n Target board: %s\n========================================\n\n' "$Config" "$picoBoard"
printf 'Build directory: %s\n\n' "$buildDir"

printf 'ARM Compiler:\n'
arm-none-eabi-gcc --version | sed -n '1p'

printf '\nLinux host compiler for picotool:\n'
"$CC" --version | sed -n '1p'
printf '\n'

# Optionally use an existing picotool installation.
picotool_args=()

if [[ -n "${picotool_DIR:-}" ]]; then
    if [[ ! -f "$picotool_DIR/picotoolConfig.cmake" && ! -f "$picotool_DIR/picotool-config.cmake" ]]; then
        echo "Error: No picotool CMake package found in: $picotool_DIR" >&2
        exit 1
    fi
    picotool_args+=("-Dpicotool_DIR=$picotool_DIR")
fi

cmake -S . -B "$buildDir" -G Ninja \
    "-DCMAKE_BUILD_TYPE:STRING=$Config" \
    "-DPICO_BOARD:STRING=$picoBoard" \
    "${picotool_args[@]}"

cmake --build "$buildDir"
