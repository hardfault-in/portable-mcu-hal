#!/usr/bin/env bash
# build.sh <build_id> - builds the STM32WB55 BLE smoke test (builds only;
# never run on hardware). Compiles ST's BLE_p2pServer sources in place
# from the SDK, with our adapter and app instead of ST's P2P application.
# Override CUBEWB / GCC_BIN if yours are elsewhere.
set -euo pipefail

BUILD_ID="${1:?usage: build.sh <build_id>}"
CUBEWB="${CUBEWB:-C:/ST/STM32CubeWB}"
GCC_BIN="${GCC_BIN:-C:/SiliconLabs/SimplicityStudio/v5/developer/toolchains/gnu_arm/12.2.rel1_2023.7/bin}"

HERE="$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)"
ROOT="$HERE/../../.."
OUT="$ROOT/out/stm32wb/ble_smoke"
EX="$CUBEWB/Projects/P-NUCLEO-WB55.Nucleo/Applications/BLE/BLE_p2pServer"
WPAN="$CUBEWB/Middlewares/ST/STM32_WPAN"
HAL="$CUBEWB/Drivers/STM32WBxx_HAL_Driver"
TL="$WPAN/interface/patterns/ble_thread"
rm -rf "$OUT"; mkdir -p "$OUT"

CPU=(-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)
DEFS=(-DSTM32WB55xx -DUSE_HAL_DRIVER -DUSE_STM32WBXX_NUCLEO -DDEBUG
      -DTARGET_STM32WB55 -DHF_ENABLE_BLE=1 -DBUILD_ID="\"$BUILD_ID\""
      -DBUILD_VENDOR='"stm32wb"' -DBUILD_TEST='"ble_smoke"')
INC=()
for d in "$ROOT/include" "$ROOT/stm/ble" "$HERE" "$EX/Core/Inc" "$EX/STM32_WPAN/App" \
         "$CUBEWB/Drivers/BSP/P-NUCLEO-WB55.Nucleo" \
         "$CUBEWB/Drivers/CMSIS/Device/ST/STM32WBxx/Include" "$CUBEWB/Drivers/CMSIS/Include" \
         "$HAL/Inc" "$HAL/Inc/Legacy" "$WPAN" "$WPAN/ble" "$WPAN/ble/core" \
         "$WPAN/ble/core/auto" "$WPAN/ble/core/template" "$WPAN/ble/svc/Inc" \
         "$WPAN/ble/svc/Src" "$TL" "$TL/shci" "$TL/tl" "$WPAN/utilities" \
         "$CUBEWB/Utilities/lpm/tiny_lpm" "$CUBEWB/Utilities/sequencer"; do
    INC+=("-I$d")
done

SRC=("$ROOT/stm/ble/hal_port_ble.c" "$HERE/app.c" "$HERE/app_entry.c"
     "$EX/Core/Src/"{app_debug,hw_timerserver,hw_uart,main,stm32_lpm_if,stm32wbxx_hal_msp,stm32wbxx_it,system_stm32wbxx}.c
     "$EX/STM32_WPAN/Target/hw_ipcc.c"
     "$EX/STM32CubeIDE/Application/User/Core/"{syscalls,sysmem}.c
     "$EX/STM32CubeIDE/Application/User/Startup/startup_stm32wb55rgvx.s"
     "$CUBEWB/Drivers/BSP/P-NUCLEO-WB55.Nucleo/stm32wbxx_nucleo.c"
     "$CUBEWB/Utilities/lpm/tiny_lpm/stm32_lpm.c" "$CUBEWB/Utilities/sequencer/stm32_seq.c"
     "$HAL/Src/"stm32wbxx_hal{,_cortex,_dma,_dma_ex,_exti,_flash,_flash_ex,_gpio,_hsem,_ipcc,_rng,_pwr,_pwr_ex,_rcc,_rcc_ex,_rtc,_rtc_ex,_tim,_tim_ex,_uart,_uart_ex}.c
     "$WPAN/ble/core/auto/"ble_{gap_aci,gatt_aci,hal_aci,hci_le,l2cap_aci}.c
     "$WPAN/ble/core/template/osal.c" "$WPAN/ble/svc/Src/svc_ctl.c"
     "$WPAN/utilities/"{dbg_trace,otp,stm_list,stm_queue}.c
     "$TL/tl/"{hci_tl,hci_tl_if,shci_tl,shci_tl_if,tl_mbox}.c "$TL/shci/shci.c")

OBJS=()
for src in "${SRC[@]}"; do
    obj="$OUT/$(basename "${src%.*}").o"
    warn=(-w)
    case "$src" in "$ROOT/stm/"*|"$HERE/app.c") warn=(-Wall -Wextra) ;; esac
    "$GCC_BIN/arm-none-eabi-gcc" "${CPU[@]}" "${DEFS[@]}" "${INC[@]}" "${warn[@]}" \
        -std=gnu11 -Os -g -ffunction-sections -fdata-sections -c "$src" -o "$obj"
    OBJS+=("$obj")
done

"$GCC_BIN/arm-none-eabi-gcc" "${CPU[@]}" "${OBJS[@]}" --specs=nano.specs \
    -T"$EX/STM32CubeIDE/STM32WB55RGVX_FLASH.ld" -Wl,--gc-sections \
    -Wl,-Map="$OUT/ble_smoke.map" -o "$OUT/ble_smoke.elf"
"$GCC_BIN/arm-none-eabi-objcopy" -O ihex "$OUT/ble_smoke.elf" "$OUT/ble_smoke.hex"
"$GCC_BIN/arm-none-eabi-size" "$OUT/ble_smoke.elf" "$OUT/hal_port_ble.o"
