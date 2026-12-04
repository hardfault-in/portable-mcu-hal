#ifndef FAKE_BT_BLUETOOTH_H
#define FAKE_BT_BLUETOOTH_H
#include <stddef.h>
#include <stdint.h>
typedef void (*bt_ready_cb_t)(int err);
struct bt_data { uint8_t type; uint8_t data_len; const uint8_t *data; };
#define BT_DATA(t, d, l) { .type = (t), .data_len = (l), .data = (const uint8_t *)(d) }
#define BT_DATA_BYTES(t, ...) BT_DATA(t, ((uint8_t[]){ __VA_ARGS__ }), sizeof((uint8_t[]){ __VA_ARGS__ }))
#define BT_DATA_FLAGS         0x01
#define BT_DATA_UUID128_ALL   0x07
#define BT_DATA_NAME_COMPLETE 0x09
#define BT_LE_AD_GENERAL      0x02
#define BT_LE_AD_NO_BREDR     0x04
struct bt_le_adv_param { int unused; };
#define BT_LE_ADV_CONN_FAST_2 NULL
int bt_enable(bt_ready_cb_t cb);
int bt_set_name(const char *name);
int bt_le_adv_start(const struct bt_le_adv_param *param, const struct bt_data *ad,
    size_t ad_len, const struct bt_data *sd, size_t sd_len);
#endif
