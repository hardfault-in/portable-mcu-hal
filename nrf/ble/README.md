# nRF52 BLE adapter (`hal_port_ble.c`)

Status: builds with nRF Connect SDK 3.4.3 for `nrf52840dk/nrf52840`.
**Never run on nRF52 hardware.**
Contract tests: 30/30 pass against the fake stack, run on an EFR32MG24 with
`ble_contract/on_target/run.sh` (adapter logic only, no real stack).

Unlike the rest of this library, BLE on nRF52 needs the Zephyr kernel
(nRF Connect SDK). The legacy nRF5 SDK is not supported.

## Project requirements
- Define `TARGET_NRF52` and `HF_ENABLE_BLE=1`.
- `prj.conf`: `CONFIG_BT=y`, `CONFIG_BT_PERIPHERAL=y`,
  `CONFIG_BT_GATT_DYNAMIC_DB=y`, `CONFIG_BT_DEVICE_NAME_DYNAMIC=y`,
  `CONFIG_BT_DEVICE_NAME_MAX=29`, `CONFIG_BT_MAX_CONN=1`.
- Callbacks run in Zephyr Bluetooth threads: protect data you share with them.

## Build the smoke app
```
nrfutil sdk-manager toolchain launch --ncs-version v3.4.3 --chdir C:/ncs/v3.4.3 -- ^
  west build -p always -b nrf52840dk/nrf52840 <repo>/tests/nrf52/ble_smoke -d <repo>/out/nrf52/ble_smoke
```
`scripts/build.sh` handles EFR32 only.

## Differences from the EFR32 adapter
- `hf_ble_init()` brings the stack up before returning.
- After a disconnect the state is briefly `STARTING`, including inside the
  disconnect callback, until the stack frees the connection.

## To confirm on hardware
Everything, in particular: the run-time GATT table, subscribe on/off,
advertising restart, and notify called from the write callback.
