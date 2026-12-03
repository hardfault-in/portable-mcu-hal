#ifndef BLE_FAKE_H
#define BLE_FAKE_H

/* Hooks each vendor's fake SDK must implement so that one set of contract
 * tests (test_ble_contract.c) runs unchanged against every BLE adapter.
 * The hooks play two parts: the vendor stack and the remote central.
 *
 * Stimulus hooks may deliver at once or queue; the tests always call
 * hf_ble_poll() afterwards, so STM32WB-style adapters work too.
 * Hooks that name a characteristic take the TABLE INDEX; the fake maps it
 * to whatever handle it gave the adapter. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Reset the fake AND the adapter's static state (hf_ble_init() is
 * once-only, so adapters need a test-only reset under
 * HF_BLE_UNIT_TEST), including registered callbacks. */
void ble_fake_reset(void);

/* Let the stack finish starting (e.g. EFR32 boot event). */
void ble_fake_stack_ready(void);

bool ble_fake_is_advertising(void);

/* Central actions. */
void ble_fake_connect(void);
void ble_fake_disconnect(void);
/* Deliver a write even if it breaks the table's rules, so the adapter's
 * own filtering is exercised. */
void ble_fake_write(size_t char_index, const uint8_t *data, size_t len);
void ble_fake_subscribe(size_t char_index, bool enabled);
/* Copy what a central would read; returns the value length. */
size_t ble_fake_read(size_t char_index, uint8_t *out, size_t cap);

/* What was sent over the air. */
size_t ble_fake_notify_count(void);
/* Last notification; returns its length, 0 if there was none. */
size_t ble_fake_last_notify(size_t *char_index, uint8_t *out, size_t cap);

/* While true the stack fails to start advertising (at setup or restart). */
void ble_fake_set_advertising_failure(bool fail);

/* While true the stack refuses to queue notifications. */
void ble_fake_set_busy(bool busy);

#endif /* BLE_FAKE_H */
