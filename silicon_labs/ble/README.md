# EFR32 BLE adapter (`hal_port_ble.c`)

Status: manual BLE smoke run passed on BRD4186C (Simplicity SDK 2025.6.3,
Windows PC + `bleak` 1.1.1 as central). Not a `verify.sh` PASS.
Contract tests: 30/30 pass against the fake stack, run on an EFR32MG24 with
`ble_contract/on_target/run.sh` (adapter logic only, no real stack).

## Project requirements
- Define the Silicon Labs target macro and `HF_ENABLE_BLE=1`.
- Components: `bluetooth_stack`, `bluetooth_feature_dynamic_gattdb`,
  `bluetooth_feature_gatt_server`, `bluetooth_feature_legacy_advertiser`,
  `bluetooth_feature_connection_role_peripheral`, `bluetooth_feature_system`.
- Do not add `gatt_configuration`; the adapter adds the GAP service itself.
- The adapter defines `sl_bt_on_event()`; your application must not.

## Footprint
Adapter object only, `-Os`, cortex-m33, real SDK headers, GNU Arm 12.2:
text 1469, data 1, bss 273 bytes. The SDK stack is not included.

## Seen on hardware
- A shorter write to a variable-length value shortens what a central reads.
- The adapter-added GAP service reads back the device name; listed once.
- Advertising resumes after disconnect and a reconnect works.
- Write 2/8/20 bytes, notify, subscribe on/off.
- A phone detected the board and it worked (maintainer's report, no log kept).

## Not tried on hardware
Write without response, rejected writes, stack-failure paths, a full
8-characteristic table.
