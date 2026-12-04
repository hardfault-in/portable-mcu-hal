#ifndef HF_BLE_STM32WB_H
#define HF_BLE_STM32WB_H

/* STM32WB55-only hook for the BLE adapter. Not part of the portable API.
 *
 * The BLE stack runs on the second core (CPU2). Your project starts the
 * chip, the transport layer and CPU2 (as CubeMX and ST's BLE_p2pServer
 * example do), and tells the adapter once CPU2 is ready. */

#include <stdint.h>

#include "hal_ble_wrapper.h"

/* Call when SHCI reports SHCI_SUB_EVT_CODE_READY with WIRELESS_FW_RUNNING,
 * after SHCI_C2_Config(), in the place where a CubeMX project calls
 * APP_BLE_Init(). `public_address` is the 6-byte Bluetooth address,
 * least significant byte first; it is copied. Only the first call counts.
 * It may come before or after hf_ble_init(). */
void hf_ble_stm32wb_cpu2_ready(const uint8_t public_address[6]);

#endif /* HF_BLE_STM32WB_H */
