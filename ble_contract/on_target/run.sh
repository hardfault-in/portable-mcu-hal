#!/usr/bin/env bash
# run.sh <build_id> - runs the BLE contract tests, each vendor adapter
# against its FAKE stack, on an EFR32MG24 board over J-Link. This tests
# adapter logic only: no radio and no real vendor stack is involved.
# It overwrites whatever firmware is on the board.
set -euo pipefail

BUILD_ID="${1:?usage: run.sh <build_id>}"
SDK="${SDK:-$HOME/SimplicityStudio/SDKs/simplicity_sdk_2}"
RTT_DIR="$SDK/util/third_party/openthread/third_party/jlink/SEGGER_RTT_V640/RTT"
GCC_BIN="${GCC_BIN:-/c/SiliconLabs/SimplicityStudio/v5/developer/toolchains/gnu_arm/12.2.rel1_2023.7/bin}"
COMMANDER="${COMMANDER:-/c/SiliconLabs/SimplicityStudio/v5/developer/adapter_packs/commander/commander.exe}"
RTT_LOGGER="${RTT_LOGGER:-/c/Program Files/SEGGER/JLink_V968/JLinkRTTLogger.exe}"

cd "$(dirname "$0")/../.."
OUT=out/contract
rm -rf "$OUT"; mkdir -p "$OUT"
status=0

for suite in silabs nrf stm32wb; do
    case "$suite" in
        silabs)  extra=(-DTARGET_SILABS_SLGPIO -Isilicon_labs/tests/fakes/silabs_bt
                        silicon_labs/tests/fakes/silabs_bt/fake_silabs_bt.c
                        silicon_labs/ble/hal_port_ble.c) ;;
        nrf)     extra=(-DTARGET_NRF52 -Inrf/tests/fakes/ble
                        nrf/tests/fakes/ble/fake_nrf_ble.c nrf/ble/hal_port_ble.c) ;;
        stm32wb) extra=(-DTARGET_STM32WB55 -Istm/tests/fakes/ble -Istm/ble
                        stm/tests/fakes/ble/fake_stm32wb_ble.c stm/ble/hal_port_ble.c) ;;
    esac
    "$GCC_BIN/arm-none-eabi-gcc" -mcpu=cortex-m33 -mthumb -mfloat-abi=soft -std=gnu11 -Og -g \
        -DHF_ENABLE_BLE=1 -DHF_BLE_UNIT_TEST -DSUITE="\"$suite\"" -DBUILD_ID="\"$BUILD_ID\"" \
        -Iinclude -Iunity -Ible_contract -I"$RTT_DIR" \
        ble_contract/test_ble_contract.c unity/unity.c ble_contract/on_target/runner.c \
        "$RTT_DIR/SEGGER_RTT.c" "${extra[@]}" \
        -nostartfiles --specs=nano.specs --specs=nosys.specs \
        -Tble_contract/on_target/efr32mg24.ld -o "$OUT/$suite.elf" \
        2> "$OUT/$suite.build.txt" || { cat "$OUT/$suite.build.txt"; exit 1; }
    "$GCC_BIN/arm-none-eabi-objcopy" -O ihex "$OUT/$suite.elf" "$OUT/$suite.hex"
    "$COMMANDER" flash "$OUT/$suite.hex" --device EFR32MG24B210F1536IM48 > "$OUT/$suite.flash.txt"

    log="$OUT/$suite.log"
    "$RTT_LOGGER" -Device EFR32MG24BxxxF1536 -If SWD -Speed 4000 -RTTChannel 0 "$log" \
        > /dev/null 2>&1 < <(sleep 12) &
    pid=$!
    for _ in $(seq 20); do
        sleep 0.5
        grep -q "=== END" "$log" 2>/dev/null && break
    done
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true

    cat "$log" 2>/dev/null || true
    grep -q "build=$BUILD_ID" "$log" 2>/dev/null \
        && grep -q "=== RESULT suite=$suite failures=0" "$log" || status=1
done
exit $status
