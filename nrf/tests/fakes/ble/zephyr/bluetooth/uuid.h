#ifndef FAKE_BT_UUID_H
#define FAKE_BT_UUID_H
#include <stdint.h>
enum { BT_UUID_TYPE_16 = 0, BT_UUID_TYPE_32 = 1, BT_UUID_TYPE_128 = 2 };
struct bt_uuid { uint8_t type; };
struct bt_uuid_16 { struct bt_uuid uuid; uint16_t val; };
struct bt_uuid_128 { struct bt_uuid uuid; uint8_t val[16]; };
#define BT_UUID_INIT_16(value) { { BT_UUID_TYPE_16 }, (value) }
#define BT_UUID_GATT_PRIMARY_VAL 0x2800
#define BT_UUID_GATT_CHRC_VAL    0x2803
#define BT_UUID_GATT_CCC_VAL     0x2902
#endif
