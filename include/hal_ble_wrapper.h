#ifndef MCU_HAL_BLE_WRAPPER_H
#define MCU_HAL_BLE_WRAPPER_H

/* BLE layer of mcu-hal — API frozen at Stage 1. Changes need the
 * maintainer's explicit go-ahead. No adapter exists yet.
 *
 * Separate from hal_wrapper.h so non-BLE projects are unaffected;
 * include this header to use BLE. It pulls in hal_wrapper.h for the
 * target-macro check and hal_wrapper_config.h. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "hal_wrapper.h"

#if HF_ENABLE_BLE && defined(TARGET_TI_MSPM0)
#error "BLE is not supported on TI MSPM0 in v1 (its BLE stack needs an RTOS)."
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Peripheral role, ONE connection, one primary service.              */
/* Not in v1: central/scan, pairing/bonding, multiple connections.    */
/* One radio per chip, so there is no instance or handle type.        */
/* Characteristics are addressed by INDEX into the table passed to    */
/* hf_ble_init(), never by a vendor attribute handle.                 */
/* No dynamic allocation in this API or its adapters.                 */
/*                                                                    */
/* RTOS: the API requires none. The nRF52 adapter targets nRF Connect */
/* SDK, whose BLE stack requires the Zephyr kernel.                   */
/* ------------------------------------------------------------------ */

#define HF_BLE_MAX_CHARS          8u   /* characteristics in the table */
#define HF_BLE_MAX_VALUE_LEN      20u  /* bytes; default ATT MTU 23 - 3 */
#define HF_BLE_MAX_NAME_LEN       29u  /* bytes, excluding the NUL */

#define HF_BLE_PROP_READ          0x01u
#define HF_BLE_PROP_WRITE         0x02u  /* write with response */
#define HF_BLE_PROP_WRITE_NO_RSP  0x04u
#define HF_BLE_PROP_NOTIFY        0x08u

typedef struct {
    uint8_t uuid[16];    /* 128-bit UUID, little-endian (wire order) */
    uint8_t properties;  /* non-zero bitmask of HF_BLE_PROP_* only */
    uint8_t max_len;     /* 1..HF_BLE_MAX_VALUE_LEN */
} hf_ble_char_t;

typedef enum {
    HF_BLE_STATE_OFF = 0,     /* no hf_ble_init() has been accepted */
    HF_BLE_STATE_STARTING,    /* accepted, not yet advertising */
    HF_BLE_STATE_ADVERTISING,
    HF_BLE_STATE_CONNECTED,
    HF_BLE_STATE_FAILED       /* setup or advertising failed; stays until reset */
} hf_ble_state_t;

/* Callbacks never run in an interrupt handler. Where they run:
 *   - EFR32: the main loop, inside sl_bt_step -> sl_bt_on_event.
 *   - nRF52: a Zephyr thread, so guard data shared with your own threads
 *     (to be confirmed when that adapter is written).
 *   - STM32WB55: only from inside hf_ble_poll().
 * They must not block for long. They may call hf_ble_char_set(),
 * hf_ble_notify(), hf_ble_connected() and hf_ble_state(), but not
 * hf_ble_init().
 * `data` is valid ONLY until the callback returns; copy it if needed. */
typedef void (*hf_ble_connected_cb_t)(void);
typedef void (*hf_ble_disconnected_cb_t)(void);
typedef void (*hf_ble_write_cb_t)(size_t char_index, const uint8_t *data, size_t len);
typedef void (*hf_ble_subscribe_cb_t)(size_t char_index, bool enabled);

/* Define a table with one primary service (`service_uuid`, little-endian)
 * and advertise as `device_name`. Call once; a successful call cannot be
 * undone. `service_uuid` and `device_name` are copied; `chars` is NOT and
 * must stay valid for the life of the program.
 *
 * Returns false, with nothing started, if: a pointer is NULL; char_count is
 * 0 or > HF_BLE_MAX_CHARS; any entry has properties == 0, unknown property
 * bits, or max_len outside 1..HF_BLE_MAX_VALUE_LEN; device_name is empty or
 * longer than HF_BLE_MAX_NAME_LEN; already initialised; or the stack
 * rejects the setup synchronously. A rejected call may be retried.
 *
 * true means "accepted", not "already advertising": some stacks (EFR32)
 * build the table and start advertising only after they finish booting. A
 * failure at that later point shows as HF_BLE_STATE_FAILED.
 *
 * Advertising restarts automatically after a disconnect. */
bool hf_ble_init(const uint8_t service_uuid[16], const hf_ble_char_t *chars,
                 size_t char_count, const char *device_name);

/* Register one callback of each kind; registering again replaces it, NULL
 * clears it. Always returns true. Register before hf_ble_init() so that no
 * event is missed. */
bool hf_ble_set_connected_callback(hf_ble_connected_cb_t cb);
bool hf_ble_set_disconnected_callback(hf_ble_disconnected_cb_t cb);

/* Fires when the central writes 1..max_len bytes to a characteristic with
 * WRITE or WRITE_NO_RSP. Other writes are not delivered. A write does not
 * by itself define the value read back; use hf_ble_char_set() for that. */
bool hf_ble_set_write_callback(hf_ble_write_cb_t cb);

/* Fires when the central enables or disables notifications on a NOTIFY
 * characteristic. A disconnect clears all subscriptions WITHOUT firing
 * this callback. */
bool hf_ble_set_subscribe_callback(hf_ble_subscribe_cb_t cb);

/* Drive the stack where the vendor needs the application to; call it from
 * the main loop on every target for portability.
 *   STM32WB55: runs the stack sequencer; callbacks fire from here.
 *   EFR32, nRF52: empty (the stack is driven elsewhere).
 * Safe before init and with nothing pending. */
void hf_ble_poll(void);

/* True while a central is connected. False before init. */
bool hf_ble_connected(void);

/* Where the BLE layer is now. Never blocks; safe at any time. FAILED also
 * covers advertising failing to restart after a disconnect.
 *
 * Inside the disconnected callback the state is never CONNECTED, but what
 * it is depends on the vendor: ADVERTISING if advertising has already
 * restarted (EFR32, STM32WB55), STARTING if the restart is still pending
 * (nRF52), or FAILED. Do not rely on a particular one there. */
hf_ble_state_t hf_ble_state(void);

/* Set the value a central reads from characteristic `char_index` (empty
 * until first set; kept across disconnects). Works whether or not
 * connected. The value is copied.
 * Returns false, changing nothing, if: not initialised; bad index; the
 * characteristic lacks READ; data is NULL; len is 0 or > max_len. */
bool hf_ble_char_set(size_t char_index, const uint8_t *data, size_t len);

/* Notify the subscribed central; also updates the readable value if the
 * characteristic has READ. The value is copied.
 * Returns false, sending nothing and changing nothing, if: not initialised;
 * bad index; lacks NOTIFY; data is NULL; len is 0 or > max_len; not
 * connected; the central has not subscribed; or the stack cannot accept it
 * right now (retry later). true means queued, not received. */
bool hf_ble_notify(size_t char_index, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* MCU_HAL_BLE_WRAPPER_H */
