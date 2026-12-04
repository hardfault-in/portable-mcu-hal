# STM32WB55 BLE adapter

Implements `include/hal_ble_wrapper.h` on STM32CubeWB v1.25.0.

**Status: builds only. Never run on STM32WB55 hardware.**
Contract tests: 30/30 pass against the fake stack, run on an EFR32MG24 with
`ble_contract/on_target/run.sh` (adapter logic only, no real stack).

## What your project provides

Chip start-up, the transport layer and CPU2 start-up, as CubeMX generates
them or as in `Applications/BLE/BLE_p2pServer`. Then:

1. Define `TARGET_STM32WB55` and `HF_ENABLE_BLE=1`.
2. Remove `app_ble.c` and the P2P application. This adapter defines
   `SVCCTL_App_Notification`, `SVCCTL_ResumeUserEventFlow` and the
   `hci_*` wait hooks.
3. Where `APPE_SysEvtReadyProcessing` calls `APP_BLE_Init()`, call
   `hf_ble_stm32wb_cpu2_ready(address)` (`hf_ble_stm32wb.h`). You supply
   the 6-byte public address.
4. In the main loop call `hf_ble_poll()` instead of `MX_APPE_Process()`.
   It runs the sequencer. Callbacks run only from inside it; if you also
   run the sequencer yourself, they can run from there.
5. `app_conf.h` must have privacy disabled and a public address (checked
   at compile time).

`tests/stm32wb/ble_smoke/app_entry.c` shows steps 2-4.

## CPU2 wireless firmware

CPU2 needs ST's BLE stack binary flashed with STM32CubeProgrammer, from the
same CubeWB release (`Projects/STM32WB_Copro_Wireless_Binaries/STM32WB5x`,
normally `stm32wb5x_BLE_Stack_full_fw.bin`). Read the release notes there
for the install address and FUS version. Not done or checked here.

## Things to know

- `app_conf.h` limits apply: `CFG_BLE_NUM_GATT_ATTRIBUTES` and
  `CFG_BLE_ATT_VALUE_ARRAY_SIZE` must fit your table, or the state becomes
  `HF_BLE_STATE_FAILED`.
- Security settings (IO capability, bonding, MITM) come from your
  `app_conf.h`. The characteristics require no security. ST's example
  config enables bonding; set `CFG_BONDING_MODE` to 0 if you want none.
- The service UUID is advertised; the name is in the scan response.
- Standby mode is disabled, as in ST's example.
- Not copied from ST's example: low-power advertising after a timeout,
  PHY preference, GAP appearance.

## Assumptions to check on hardware

- A characteristic reads back empty until first written or set.
- Notifications and "set without notify" behave as the
  `aci_gatt_update_char_value_ext` header documents.
- `hf_ble_init()` and `hf_ble_notify()` work when called from the main
  loop, outside a sequencer task.
- The scan response survives an advertising restart.

## Size

`hal_port_ble.o` at `-Os`: text 1830, data 267, bss 275 bytes. Data
includes the HCI command buffer in shared RAM. CubeWB code is not counted.

## Build the smoke test

    bash tests/stm32wb/ble_smoke/build.sh <build_id>
