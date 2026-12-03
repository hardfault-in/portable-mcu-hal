/* Silicon Labs EFR32 BLE adapter for include/hal_ble_wrapper.h.
 * Written against Simplicity SDK 2025.6.3 (sl_bt_api.h). Advertising flow
 * follows app/bluetooth/example/bt_soc_empty/app.c.
 *
 * STATUS: manual smoke run passed on BRD4186C; no verify.sh PASS yet.
 *
 * Project requirements:
 *   - Components: bluetooth_stack, bluetooth_feature_dynamic_gattdb,
 *     bluetooth_feature_gatt_server, bluetooth_feature_legacy_advertiser,
 *     bluetooth_feature_connection_role_peripheral,
 *     bluetooth_feature_system.
 *   - Do NOT add gatt_configuration (static database): this adapter adds
 *     the GAP service and device name itself.
 *   - This file defines sl_bt_on_event(), overriding the SDK's weak one.
 *     Remove any other definition from your application.
 *
 * Events arrive from sl_bt_step() in the main loop, so callbacks run there
 * and hf_ble_poll() has nothing to do. */
#include "hal_ble_wrapper.h"

#if HF_ENABLE_BLE && (defined(TARGET_SILABS_SLGPIO) || defined(TARGET_SILABS))

#include <string.h>

#include "sl_bt_api.h"

/* 100 ms in units of 0.625 ms, as in bt_soc_empty. */
#define ADV_INTERVAL   160u
#define ADV_PACKET_MAX 31u

static const hf_ble_char_t *s_chars;
static size_t s_count;
static uint8_t s_service_uuid[16];
static char s_name[HF_BLE_MAX_NAME_LEN + 1u];

static uint16_t s_handles[HF_BLE_MAX_CHARS];
static bool s_subscribed[HF_BLE_MAX_CHARS];
/* Values set before the database exists; used as initial values. */
static uint8_t s_values[HF_BLE_MAX_CHARS][HF_BLE_MAX_VALUE_LEN];
static uint8_t s_value_len[HF_BLE_MAX_CHARS];

static hf_ble_state_t s_state;
static bool s_booted;
static bool s_db_ready;
static uint8_t s_adv_set = 0xff;
static uint8_t s_connection;

static hf_ble_connected_cb_t s_on_connected;
static hf_ble_disconnected_cb_t s_on_disconnected;
static hf_ble_write_cb_t s_on_write;
static hf_ble_subscribe_cb_t s_on_subscribe;

static uint16_t gatt_properties(uint8_t props)
{
    uint16_t out = 0;
    if (props & HF_BLE_PROP_READ) {
        out |= SL_BT_GATTDB_CHARACTERISTIC_READ;
    }
    if (props & HF_BLE_PROP_WRITE) {
        out |= SL_BT_GATTDB_CHARACTERISTIC_WRITE;
    }
    if (props & HF_BLE_PROP_WRITE_NO_RSP) {
        out |= SL_BT_GATTDB_CHARACTERISTIC_WRITE_NO_RESPONSE;
    }
    if (props & HF_BLE_PROP_NOTIFY) {
        out |= SL_BT_GATTDB_CHARACTERISTIC_NOTIFY;
    }
    return out;
}

static bool add_gap_service(uint16_t session)
{
    static const uint8_t gap_uuid[2] = { 0x00, 0x18 };          /* 0x1800 */
    static const sl_bt_uuid_16_t name_uuid = { { 0x00, 0x2a } }; /* 0x2A00 */
    uint16_t service;
    uint16_t characteristic;
    uint16_t len = (uint16_t)strlen(s_name);

    if (sl_bt_gattdb_add_service(session, sl_bt_gattdb_primary_service, 0,
                                 sizeof gap_uuid, gap_uuid, &service)
        != SL_STATUS_OK) {
        return false;
    }
    if (sl_bt_gattdb_add_uuid16_characteristic(
            session, service, SL_BT_GATTDB_CHARACTERISTIC_READ, 0, 0,
            name_uuid, sl_bt_gattdb_fixed_length_value, len, len,
            (const uint8_t *)s_name, &characteristic) != SL_STATUS_OK) {
        return false;
    }
    return sl_bt_gattdb_start_service(session, service) == SL_STATUS_OK;
}

/* Attributes are created in database order, so the handles returned inside
 * the session stay valid after commit (see sl_bt_gattdb_commit docs). */
static bool add_app_service(uint16_t session)
{
    uint16_t service;

    if (sl_bt_gattdb_add_service(session, sl_bt_gattdb_primary_service, 0,
                                 sizeof s_service_uuid, s_service_uuid,
                                 &service) != SL_STATUS_OK) {
        return false;
    }
    for (size_t i = 0; i < s_count; i++) {
        uuid_128 uuid;
        memcpy(uuid.data, s_chars[i].uuid, sizeof uuid.data);
        if (sl_bt_gattdb_add_uuid128_characteristic(
                session, service, gatt_properties(s_chars[i].properties),
                0, 0, uuid, sl_bt_gattdb_variable_length_value,
                s_chars[i].max_len, s_value_len[i], s_values[i],
                &s_handles[i]) != SL_STATUS_OK) {
            return false;
        }
    }
    return sl_bt_gattdb_start_service(session, service) == SL_STATUS_OK;
}

static bool build_database(void)
{
    uint16_t session;

    if (sl_bt_gattdb_new_session(&session) != SL_STATUS_OK) {
        return false;
    }
    if (!add_gap_service(session) || !add_app_service(session)
        || sl_bt_gattdb_commit(session) != SL_STATUS_OK) {
        (void)sl_bt_gattdb_abort(session);
        return false;
    }
    return true;
}

static bool start_advertising(void)
{
    return sl_bt_legacy_advertiser_start(s_adv_set,
                                         sl_bt_legacy_advertiser_connectable)
           == SL_STATUS_OK;
}

/* Advertising data: flags + 128-bit service UUID. Scan response: name. */
static bool setup_advertising(void)
{
    uint8_t adv[21] = { 2, 0x01, 0x06, 17, 0x07 };
    uint8_t rsp[ADV_PACKET_MAX];
    size_t name_len = strlen(s_name);

    memcpy(&adv[5], s_service_uuid, sizeof s_service_uuid);
    rsp[0] = (uint8_t)(name_len + 1u);
    rsp[1] = 0x09; /* complete local name */
    memcpy(&rsp[2], s_name, name_len);

    return sl_bt_advertiser_create_set(&s_adv_set) == SL_STATUS_OK
        && sl_bt_advertiser_set_timing(s_adv_set, ADV_INTERVAL, ADV_INTERVAL,
                                       0, 0) == SL_STATUS_OK
        && sl_bt_legacy_advertiser_set_data(
               s_adv_set, sl_bt_advertiser_advertising_data_packet,
               sizeof adv, adv) == SL_STATUS_OK
        && sl_bt_legacy_advertiser_set_data(
               s_adv_set, sl_bt_advertiser_scan_response_packet,
               name_len + 2u, rsp) == SL_STATUS_OK;
}

static void start_stack_objects(void)
{
    s_db_ready = build_database();
    s_state = (s_db_ready && setup_advertising() && start_advertising())
              ? HF_BLE_STATE_ADVERTISING : HF_BLE_STATE_FAILED;
}

static bool table_valid(const hf_ble_char_t *chars, size_t count)
{
    const unsigned known = HF_BLE_PROP_READ | HF_BLE_PROP_WRITE
                           | HF_BLE_PROP_WRITE_NO_RSP | HF_BLE_PROP_NOTIFY;

    if (chars == NULL || count == 0 || count > HF_BLE_MAX_CHARS) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (chars[i].properties == 0 || (chars[i].properties & ~known) != 0
            || chars[i].max_len == 0
            || chars[i].max_len > HF_BLE_MAX_VALUE_LEN) {
            return false;
        }
    }
    return true;
}

bool hf_ble_init(const uint8_t service_uuid[16], const hf_ble_char_t *chars,
                 size_t char_count, const char *device_name)
{
    size_t name_len;

    if (s_state != HF_BLE_STATE_OFF || service_uuid == NULL
        || device_name == NULL || !table_valid(chars, char_count)) {
        return false;
    }
    name_len = strlen(device_name);
    if (name_len == 0 || name_len > HF_BLE_MAX_NAME_LEN) {
        return false;
    }

    memcpy(s_service_uuid, service_uuid, sizeof s_service_uuid);
    memcpy(s_name, device_name, name_len + 1u);
    s_chars = chars;
    s_count = char_count;
    s_state = HF_BLE_STATE_STARTING;

    /* Stack commands are only allowed after the boot event. */
    if (s_booted) {
        start_stack_objects();
    }
    return true;
}

bool hf_ble_set_connected_callback(hf_ble_connected_cb_t cb)
{
    s_on_connected = cb;
    return true;
}

bool hf_ble_set_disconnected_callback(hf_ble_disconnected_cb_t cb)
{
    s_on_disconnected = cb;
    return true;
}

bool hf_ble_set_write_callback(hf_ble_write_cb_t cb)
{
    s_on_write = cb;
    return true;
}

bool hf_ble_set_subscribe_callback(hf_ble_subscribe_cb_t cb)
{
    s_on_subscribe = cb;
    return true;
}

void hf_ble_poll(void)
{
}

bool hf_ble_connected(void)
{
    return s_state == HF_BLE_STATE_CONNECTED;
}

hf_ble_state_t hf_ble_state(void)
{
    return s_state;
}

static bool value_args_valid(size_t index, uint8_t needed_prop,
                             const uint8_t *data, size_t len)
{
    return s_state != HF_BLE_STATE_OFF && index < s_count
        && (s_chars[index].properties & needed_prop) != 0
        && data != NULL && len != 0 && len <= s_chars[index].max_len;
}

static bool store_value(size_t index, const uint8_t *data, size_t len)
{
    if (s_db_ready
        && sl_bt_gatt_server_write_attribute_value(s_handles[index], 0, len,
                                                   data) != SL_STATUS_OK) {
        return false;
    }
    memcpy(s_values[index], data, len);
    s_value_len[index] = (uint8_t)len;
    return true;
}

bool hf_ble_char_set(size_t char_index, const uint8_t *data, size_t len)
{
    return value_args_valid(char_index, HF_BLE_PROP_READ, data, len)
        && store_value(char_index, data, len);
}

bool hf_ble_notify(size_t char_index, const uint8_t *data, size_t len)
{
    if (!value_args_valid(char_index, HF_BLE_PROP_NOTIFY, data, len)
        || s_state != HF_BLE_STATE_CONNECTED || !s_subscribed[char_index]) {
        return false;
    }
    if (sl_bt_gatt_server_send_notification(s_connection,
                                            s_handles[char_index], len, data)
        != SL_STATUS_OK) {
        return false;
    }
    if (s_chars[char_index].properties & HF_BLE_PROP_READ) {
        (void)store_value(char_index, data, len);
    }
    return true;
}

static bool find_char(uint16_t handle, size_t *index)
{
    if (!s_db_ready) {
        return false;
    }
    for (size_t i = 0; i < s_count; i++) {
        if (s_handles[i] == handle) {
            *index = i;
            return true;
        }
    }
    return false;
}

void sl_bt_on_event(sl_bt_msg_t *evt)
{
    size_t index;

    switch (SL_BT_MSG_ID(evt->header)) {
    case sl_bt_evt_system_boot_id:
        s_booted = true;
        if (s_state == HF_BLE_STATE_STARTING) {
            start_stack_objects();
        }
        break;

    case sl_bt_evt_connection_opened_id:
        if (s_state != HF_BLE_STATE_ADVERTISING) {
            break;
        }
        s_connection = evt->data.evt_connection_opened.connection;
        s_state = HF_BLE_STATE_CONNECTED;
        if (s_on_connected != NULL) {
            s_on_connected();
        }
        break;

    case sl_bt_evt_connection_closed_id:
        if (s_state != HF_BLE_STATE_CONNECTED
            || evt->data.evt_connection_closed.connection != s_connection) {
            break;
        }
        memset(s_subscribed, 0, sizeof s_subscribed);
        s_state = start_advertising() ? HF_BLE_STATE_ADVERTISING
                                      : HF_BLE_STATE_FAILED;
        if (s_on_disconnected != NULL) {
            s_on_disconnected();
        }
        break;

    case sl_bt_evt_gatt_server_attribute_value_id: {
        const sl_bt_evt_gatt_server_attribute_value_t *w =
            &evt->data.evt_gatt_server_attribute_value;
        /* offset != 0 would be a long write; values here are <= 20 bytes. */
        if (find_char(w->attribute, &index) && w->offset == 0
            && (s_chars[index].properties
                & (HF_BLE_PROP_WRITE | HF_BLE_PROP_WRITE_NO_RSP)) != 0
            && w->value.len != 0 && w->value.len <= s_chars[index].max_len
            && s_on_write != NULL) {
            s_on_write(index, w->value.data, w->value.len);
        }
        break;
    }

    case sl_bt_evt_gatt_server_characteristic_status_id: {
        const sl_bt_evt_gatt_server_characteristic_status_t *c =
            &evt->data.evt_gatt_server_characteristic_status;
        if (c->status_flags == sl_bt_gatt_server_client_config
            && find_char(c->characteristic, &index)
            && (s_chars[index].properties & HF_BLE_PROP_NOTIFY) != 0) {
            s_subscribed[index] =
                (c->client_config_flags & sl_bt_gatt_notification) != 0;
            if (s_on_subscribe != NULL) {
                s_on_subscribe(index, s_subscribed[index]);
            }
        }
        break;
    }

    default:
        break;
    }
}

#ifdef HF_BLE_UNIT_TEST
void hf_ble_test_reset(void)
{
    s_chars = NULL;
    s_count = 0;
    s_state = HF_BLE_STATE_OFF;
    s_booted = false;
    s_db_ready = false;
    s_adv_set = 0xff;
    memset(s_subscribed, 0, sizeof s_subscribed);
    memset(s_value_len, 0, sizeof s_value_len);
    s_on_connected = NULL;
    s_on_disconnected = NULL;
    s_on_write = NULL;
    s_on_subscribe = NULL;
}
#endif

#endif /* HF_ENABLE_BLE && Silicon Labs */
