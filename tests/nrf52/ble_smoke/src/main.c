/* BLE smoke test for hal_ble_wrapper.h (hand-written, not vendor code).
 * The remote central drives it: connect, write, subscribe, read,
 * disconnect, reconnect, disconnect. Writes to characteristic 0 are
 * echoed as a notification on characteristic 1.
 * Same behaviour as tests/efr32/ble_smoke. Logs use Zephyr's console. */
#include <stdio.h>
#include <zephyr/kernel.h>

#include "hal_ble_wrapper.h"

static const uint8_t SERVICE[16] = {
    0x00, 0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc,
    0xfe, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd
};

#define CHAR_UUID(n) { (n), 0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, \
                       0xfe, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd }

static const hf_ble_char_t CHARS[] = {
    { CHAR_UUID(0x01), HF_BLE_PROP_READ | HF_BLE_PROP_WRITE, 20 },
    { CHAR_UUID(0x02), HF_BLE_PROP_READ | HF_BLE_PROP_NOTIFY, 20 },
};

static int s_disconnects;

static void on_connected(void) { printf("[BLE] connected\r\n"); }

static void on_disconnected(void)
{
    printf("[BLE] disconnected\r\n");
    if (++s_disconnects == 2) {
        printf("[DONE] test=%s\r\n", BUILD_TEST);
    }
}

static void on_write(size_t index, const uint8_t *data, size_t len)
{
    printf("[BLE] write index=%u len=%u data=", (unsigned)index, (unsigned)len);
    for (size_t i = 0; i < len; i++) {
        printf("%02x", data[i]);
    }
    printf("\r\n");
    printf("[BLE] notify ok=%d\r\n", (int)hf_ble_notify(1, data, len));
}

static void on_subscribe(size_t index, bool enabled)
{
    printf("[BLE] subscribe index=%u on=%d\r\n", (unsigned)index, (int)enabled);
}

static void app_init(void)
{
    printf("[BOOT] build=%s vendor=%s test=%s\r\n", BUILD_ID, BUILD_VENDOR, BUILD_TEST);
    hf_ble_set_connected_callback(on_connected);
    hf_ble_set_disconnected_callback(on_disconnected);
    hf_ble_set_write_callback(on_write);
    hf_ble_set_subscribe_callback(on_subscribe);
    printf("[APP] ble init ok=%d\r\n",
           (int)hf_ble_init(SERVICE, CHARS, 2, "hf-ble-smoke"));
}

static void app_process_action(void)
{
    static hf_ble_state_t last = HF_BLE_STATE_OFF;
    hf_ble_state_t now;

    hf_ble_poll();
    now = hf_ble_state();
    if (now != last) {
        last = now;
        printf("[BLE] state=%d\r\n", (int)now);
    }
}

int main(void)
{
    app_init();
    for (;;) {
        app_process_action();
        k_msleep(10);
    }
}
