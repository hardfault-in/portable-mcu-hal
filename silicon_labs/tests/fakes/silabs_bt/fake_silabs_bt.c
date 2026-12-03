/* Fake Silicon Labs Bluetooth stack + remote central, implementing
 * ble_contract/ble_fake.h for silicon_labs/ble/hal_port_ble.c. */
#include <string.h>

#include "sl_bt_api.h"
#include "ble_fake.h"

#define FAKE_ATTRS 16u
#define FAKE_VALUE 32u
#define FAKE_CONN  1u
#define FAKE_ERROR 1u

void hf_ble_test_reset(void);

typedef struct {
    uint16_t handle;
    uint8_t value[FAKE_VALUE];
    size_t len;
} attr_t;

static attr_t s_attrs[FAKE_ATTRS];
static size_t s_attr_count;
/* Application characteristics (128-bit UUID) in table order. */
static size_t s_app[FAKE_ATTRS];
static size_t s_app_count;
static uint16_t s_next_handle;
static bool s_advertising, s_adv_fail, s_busy;
static size_t s_notify_count, s_notify_len;
static uint16_t s_notify_handle;
static uint8_t s_notify_data[FAKE_VALUE];

static attr_t *by_handle(uint16_t handle)
{
    for (size_t i = 0; i < s_attr_count; i++) {
        if (s_attrs[i].handle == handle) {
            return &s_attrs[i];
        }
    }
    return NULL;
}

static uint16_t handle_of(size_t index)
{
    return index < s_app_count ? s_attrs[s_app[index]].handle : 0xffff;
}

/* ---- stack API ---------------------------------------------------- */
sl_status_t sl_bt_gattdb_new_session(uint16_t *session)
{
    *session = 1;
    return SL_STATUS_OK;
}

sl_status_t sl_bt_gattdb_add_service(uint16_t session, uint8_t type, uint8_t property,
                                     size_t uuid_len, const uint8_t *uuid, uint16_t *service)
{
    (void)session; (void)type; (void)property; (void)uuid_len; (void)uuid;
    *service = s_next_handle++;
    return SL_STATUS_OK;
}

static sl_status_t add_attr(size_t value_len, const uint8_t *value, uint16_t *characteristic)
{
    attr_t *a;
    if (s_attr_count == FAKE_ATTRS || value_len > FAKE_VALUE) {
        return FAKE_ERROR;
    }
    a = &s_attrs[s_attr_count++];
    a->handle = s_next_handle++;
    a->len = value_len;
    memcpy(a->value, value, value_len);
    *characteristic = a->handle;
    return SL_STATUS_OK;
}

sl_status_t sl_bt_gattdb_add_uuid16_characteristic(uint16_t session, uint16_t service,
    uint16_t property, uint16_t security, uint8_t flag, sl_bt_uuid_16_t uuid,
    uint8_t value_type, uint16_t maxlen, size_t value_len, const uint8_t *value,
    uint16_t *characteristic)
{
    (void)session; (void)service; (void)property; (void)security; (void)flag;
    (void)uuid; (void)value_type; (void)maxlen;
    return add_attr(value_len, value, characteristic);
}

sl_status_t sl_bt_gattdb_add_uuid128_characteristic(uint16_t session, uint16_t service,
    uint16_t property, uint16_t security, uint8_t flag, uuid_128 uuid,
    uint8_t value_type, uint16_t maxlen, size_t value_len, const uint8_t *value,
    uint16_t *characteristic)
{
    sl_status_t sc;
    (void)session; (void)service; (void)property; (void)security; (void)flag;
    (void)uuid; (void)value_type; (void)maxlen;
    sc = add_attr(value_len, value, characteristic);
    if (sc == SL_STATUS_OK) {
        s_app[s_app_count++] = s_attr_count - 1u;
    }
    return sc;
}

sl_status_t sl_bt_gattdb_start_service(uint16_t session, uint16_t service)
{
    (void)session; (void)service;
    return SL_STATUS_OK;
}

sl_status_t sl_bt_gattdb_commit(uint16_t session) { (void)session; return SL_STATUS_OK; }
sl_status_t sl_bt_gattdb_abort(uint16_t session) { (void)session; return SL_STATUS_OK; }

sl_status_t sl_bt_gatt_server_write_attribute_value(uint16_t attribute, uint16_t offset,
    size_t value_len, const uint8_t *value)
{
    attr_t *a = by_handle(attribute);
    if (a == NULL || offset + value_len > FAKE_VALUE) {
        return FAKE_ERROR;
    }
    /* ASSUMPTION to confirm on hardware: a shorter write shrinks a
     * variable-length value. */
    memcpy(a->value + offset, value, value_len);
    a->len = offset + value_len;
    return SL_STATUS_OK;
}

sl_status_t sl_bt_gatt_server_send_notification(uint8_t connection, uint16_t characteristic,
    size_t value_len, const uint8_t *value)
{
    (void)connection;
    if (s_busy || value_len > FAKE_VALUE) {
        return FAKE_ERROR;
    }
    s_notify_count++;
    s_notify_handle = characteristic;
    s_notify_len = value_len;
    memcpy(s_notify_data, value, value_len);
    return SL_STATUS_OK;
}

sl_status_t sl_bt_advertiser_create_set(uint8_t *handle) { *handle = 0; return SL_STATUS_OK; }

sl_status_t sl_bt_advertiser_set_timing(uint8_t advertising_set, uint32_t interval_min,
    uint32_t interval_max, uint16_t duration, uint8_t maxevents)
{
    (void)advertising_set; (void)interval_min; (void)interval_max;
    (void)duration; (void)maxevents;
    return SL_STATUS_OK;
}

sl_status_t sl_bt_legacy_advertiser_set_data(uint8_t advertising_set, uint8_t type,
    size_t data_len, const uint8_t *data)
{
    (void)advertising_set; (void)type; (void)data;
    return data_len <= 31u ? SL_STATUS_OK : FAKE_ERROR;
}

sl_status_t sl_bt_legacy_advertiser_start(uint8_t advertising_set, uint8_t connect)
{
    (void)advertising_set; (void)connect;
    if (s_adv_fail) {
        return FAKE_ERROR;
    }
    s_advertising = true;
    return SL_STATUS_OK;
}

/* ---- contract hooks ----------------------------------------------- */
static void send(uint32_t id, sl_bt_msg_t *evt)
{
    evt->header = id;
    sl_bt_on_event(evt);
}

void ble_fake_reset(void)
{
    hf_ble_test_reset();
    s_attr_count = s_app_count = 0;
    s_next_handle = 1;
    s_advertising = s_adv_fail = s_busy = false;
    s_notify_count = s_notify_len = 0;
}

void ble_fake_stack_ready(void)
{
    sl_bt_msg_t evt = { 0 };
    send(sl_bt_evt_system_boot_id, &evt);
}

bool ble_fake_is_advertising(void) { return s_advertising; }

void ble_fake_connect(void)
{
    sl_bt_msg_t evt = { 0 };
    s_advertising = false;
    evt.data.evt_connection_opened.connection = FAKE_CONN;
    send(sl_bt_evt_connection_opened_id, &evt);
}

void ble_fake_disconnect(void)
{
    sl_bt_msg_t evt = { 0 };
    evt.data.evt_connection_closed.connection = FAKE_CONN;
    send(sl_bt_evt_connection_closed_id, &evt);
}

void ble_fake_write(size_t char_index, const uint8_t *data, size_t len)
{
    static union {
        sl_bt_msg_t msg;
        uint8_t raw[sizeof(sl_bt_msg_t) + FAKE_VALUE];
    } buf;
    sl_bt_evt_gatt_server_attribute_value_t *w = &buf.msg.data.evt_gatt_server_attribute_value;

    if (len > FAKE_VALUE) {
        return;
    }
    memset(&buf, 0, sizeof buf);
    w->connection = FAKE_CONN;
    w->attribute = handle_of(char_index);
    w->value.len = (uint8_t)len;
    memcpy(w->value.data, data, len);
    send(sl_bt_evt_gatt_server_attribute_value_id, &buf.msg);
}

void ble_fake_subscribe(size_t char_index, bool enabled)
{
    sl_bt_msg_t evt = { 0 };
    sl_bt_evt_gatt_server_characteristic_status_t *c =
        &evt.data.evt_gatt_server_characteristic_status;
    c->connection = FAKE_CONN;
    c->characteristic = handle_of(char_index);
    c->status_flags = sl_bt_gatt_server_client_config;
    c->client_config_flags = enabled ? sl_bt_gatt_notification : sl_bt_gatt_disable;
    send(sl_bt_evt_gatt_server_characteristic_status_id, &evt);
}

size_t ble_fake_read(size_t char_index, uint8_t *out, size_t cap)
{
    attr_t *a = by_handle(handle_of(char_index));
    if (a == NULL || a->len > cap) {
        return 0;
    }
    memcpy(out, a->value, a->len);
    return a->len;
}

size_t ble_fake_notify_count(void) { return s_notify_count; }

size_t ble_fake_last_notify(size_t *char_index, uint8_t *out, size_t cap)
{
    if (s_notify_count == 0 || s_notify_len > cap) {
        return 0;
    }
    for (size_t i = 0; i < s_app_count; i++) {
        if (handle_of(i) == s_notify_handle) {
            *char_index = i;
        }
    }
    memcpy(out, s_notify_data, s_notify_len);
    return s_notify_len;
}

void ble_fake_set_advertising_failure(bool fail) { s_adv_fail = fail; }
void ble_fake_set_busy(bool busy) { s_busy = busy; }
