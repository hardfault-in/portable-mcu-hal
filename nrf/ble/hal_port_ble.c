/* Nordic nRF52 BLE adapter for include/hal_ble_wrapper.h.
 * nRF Connect SDK (Zephyr) only - NOT the legacy nRF5 SDK, and unlike the
 * rest of this library it needs the Zephyr kernel.
 * Written against nRF Connect SDK 3.4.3. Advertising restart (recycled
 * callback + work item) follows nrf/samples/bluetooth/peripheral_lbs.
 *
 * STATUS: not verified on hardware.
 *
 * prj.conf requirements:
 *   CONFIG_BT=y
 *   CONFIG_BT_PERIPHERAL=y
 *   CONFIG_BT_GATT_DYNAMIC_DB=y
 *   CONFIG_BT_DEVICE_NAME_DYNAMIC=y
 *   CONFIG_BT_DEVICE_NAME_MAX=29
 *   CONFIG_BT_MAX_CONN=1
 *
 * Callbacks run in Zephyr's Bluetooth threads, so hf_ble_poll() has
 * nothing to do. All tables are static; no heap is used. */
#include "hal_ble_wrapper.h"

#if HF_ENABLE_BLE && defined(TARGET_NRF52)

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>

#if !defined(CONFIG_BT_GATT_DYNAMIC_DB) || !defined(CONFIG_BT_DEVICE_NAME_DYNAMIC)
#error "Set CONFIG_BT_GATT_DYNAMIC_DB=y and CONFIG_BT_DEVICE_NAME_DYNAMIC=y"
#endif
#if CONFIG_BT_DEVICE_NAME_MAX < 29
#error "Set CONFIG_BT_DEVICE_NAME_MAX=29 or more"
#endif

/* service declaration + (declaration, value, CCC) per characteristic */
#define MAX_ATTRS (1u + 3u * HF_BLE_MAX_CHARS)

static const struct bt_uuid_16 s_primary_uuid = BT_UUID_INIT_16(BT_UUID_GATT_PRIMARY_VAL);
static const struct bt_uuid_16 s_chrc_uuid = BT_UUID_INIT_16(BT_UUID_GATT_CHRC_VAL);
static const struct bt_uuid_16 s_ccc_uuid = BT_UUID_INIT_16(BT_UUID_GATT_CCC_VAL);

static struct bt_uuid_128 s_service_uuid;
static struct bt_uuid_128 s_char_uuid[HF_BLE_MAX_CHARS];
static struct bt_gatt_chrc s_chrc[HF_BLE_MAX_CHARS];
static struct bt_gatt_ccc_managed_user_data s_ccc[HF_BLE_MAX_CHARS];
static struct bt_gatt_attr s_attrs[MAX_ATTRS];
static struct bt_gatt_service s_service;
static const struct bt_gatt_attr *s_value_attr[HF_BLE_MAX_CHARS];

static const hf_ble_char_t *s_chars;
static size_t s_count;
static char s_name[HF_BLE_MAX_NAME_LEN + 1u];

/* Values are written by the application and read by BT threads. */
static struct k_spinlock s_lock;
static uint8_t s_values[HF_BLE_MAX_CHARS][HF_BLE_MAX_VALUE_LEN];
static uint8_t s_value_len[HF_BLE_MAX_CHARS];
static bool s_subscribed[HF_BLE_MAX_CHARS];

static volatile hf_ble_state_t s_state;
static struct bt_conn *s_conn;
static bool s_restart_pending;

static hf_ble_connected_cb_t s_on_connected;
static hf_ble_disconnected_cb_t s_on_disconnected;
static hf_ble_write_cb_t s_on_write;
static hf_ble_subscribe_cb_t s_on_subscribe;

static const struct bt_data s_adv_flags_template =
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR));

/* ---- values ------------------------------------------------------- */
static void store_value(size_t index, const void *data, size_t len)
{
    k_spinlock_key_t key = k_spin_lock(&s_lock);
    memcpy(s_values[index], data, len);
    s_value_len[index] = (uint8_t)len;
    k_spin_unlock(&s_lock, key);
}

static ssize_t on_att_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                           void *buf, uint16_t len, uint16_t offset)
{
    size_t index = (size_t)(uintptr_t)attr->user_data;
    uint8_t copy[HF_BLE_MAX_VALUE_LEN];
    uint8_t copy_len;
    k_spinlock_key_t key = k_spin_lock(&s_lock);

    copy_len = s_value_len[index];
    memcpy(copy, s_values[index], copy_len);
    k_spin_unlock(&s_lock, key);

    return bt_gatt_attr_read(conn, attr, buf, len, offset, copy, copy_len);
}

static ssize_t on_att_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                            const void *buf, uint16_t len, uint16_t offset,
                            uint8_t flags)
{
    size_t index = (size_t)(uintptr_t)attr->user_data;

    (void)conn;
    (void)flags;
    if ((s_chars[index].properties
         & (HF_BLE_PROP_WRITE | HF_BLE_PROP_WRITE_NO_RSP)) == 0) {
        return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
    }
    if (offset != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len > s_chars[index].max_len) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }
    if (len != 0) {
        if (s_chars[index].properties & HF_BLE_PROP_READ) {
            store_value(index, buf, len);
        }
        if (s_on_write != NULL) {
            s_on_write(index, buf, len);
        }
    }
    return len;
}

/* Called only when the central writes the CCC, not on disconnect. */
static ssize_t on_ccc_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                            uint16_t value)
{
    size_t index = (size_t)((struct bt_gatt_ccc_managed_user_data *)attr->user_data
                            - s_ccc);

    (void)conn;
    if (index < s_count) {
        s_subscribed[index] = (value & BT_GATT_CCC_NOTIFY) != 0;
        if (s_on_subscribe != NULL) {
            s_on_subscribe(index, s_subscribed[index]);
        }
    }
    return sizeof(value);
}

/* ---- table -------------------------------------------------------- */
static void set_uuid(struct bt_uuid_128 *out, const uint8_t uuid[16])
{
    out->uuid.type = BT_UUID_TYPE_128;
    memcpy(out->val, uuid, sizeof out->val);
}

static void add_attr(size_t *n, const struct bt_uuid *uuid, uint16_t perm,
                     bt_gatt_attr_read_func_t read,
                     bt_gatt_attr_write_func_t write, void *user_data)
{
    s_attrs[*n] = (struct bt_gatt_attr){
        .uuid = uuid, .read = read, .write = write,
        .user_data = user_data, .perm = perm,
    };
    (*n)++;
}

static void build_table(void)
{
    size_t n = 0;

    memset(s_ccc, 0, sizeof s_ccc);
    add_attr(&n, &s_primary_uuid.uuid, BT_GATT_PERM_READ,
             bt_gatt_attr_read_service, NULL, &s_service_uuid.uuid);

    for (size_t i = 0; i < s_count; i++) {
        uint8_t props = s_chars[i].properties;
        uint8_t chrc_props = 0;
        uint16_t perm = 0;

        if (props & HF_BLE_PROP_READ) {
            chrc_props |= BT_GATT_CHRC_READ;
            perm |= BT_GATT_PERM_READ;
        }
        if (props & HF_BLE_PROP_WRITE) {
            chrc_props |= BT_GATT_CHRC_WRITE;
            perm |= BT_GATT_PERM_WRITE;
        }
        if (props & HF_BLE_PROP_WRITE_NO_RSP) {
            chrc_props |= BT_GATT_CHRC_WRITE_WITHOUT_RESP;
            perm |= BT_GATT_PERM_WRITE;
        }
        if (props & HF_BLE_PROP_NOTIFY) {
            chrc_props |= BT_GATT_CHRC_NOTIFY;
        }

        set_uuid(&s_char_uuid[i], s_chars[i].uuid);
        s_chrc[i] = (struct bt_gatt_chrc){
            .uuid = &s_char_uuid[i].uuid, .properties = chrc_props,
        };
        add_attr(&n, &s_chrc_uuid.uuid, BT_GATT_PERM_READ,
                 bt_gatt_attr_read_chrc, NULL, &s_chrc[i]);
        s_value_attr[i] = &s_attrs[n];
        add_attr(&n, &s_char_uuid[i].uuid, perm,
                 (perm & BT_GATT_PERM_READ) ? on_att_read : NULL,
                 (perm & BT_GATT_PERM_WRITE) ? on_att_write : NULL,
                 (void *)(uintptr_t)i);
        if (props & HF_BLE_PROP_NOTIFY) {
            s_ccc[i].cfg_write = on_ccc_write;
            add_attr(&n, &s_ccc_uuid.uuid,
                     BT_GATT_PERM_READ | BT_GATT_PERM_WRITE,
                     bt_gatt_attr_read_ccc, bt_gatt_attr_write_ccc, &s_ccc[i]);
        }
    }
    s_service = (struct bt_gatt_service){ .attrs = s_attrs, .attr_count = n };
}

/* ---- advertising and connection ----------------------------------- */
/* Advertising data: flags + 128-bit service UUID. Scan response: name. */
static void start_advertising(void)
{
    const struct bt_data ad[] = {
        s_adv_flags_template,
        BT_DATA(BT_DATA_UUID128_ALL, s_service_uuid.val, sizeof s_service_uuid.val),
    };
    const struct bt_data sd[] = {
        BT_DATA(BT_DATA_NAME_COMPLETE, s_name, (uint8_t)strlen(s_name)),
    };
    int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, ad, ARRAY_SIZE(ad),
                              sd, ARRAY_SIZE(sd));

    s_state = err ? HF_BLE_STATE_FAILED : HF_BLE_STATE_ADVERTISING;
}

static void restart_work_handler(struct k_work *work)
{
    (void)work;
    start_advertising();
}

K_WORK_DEFINE(s_restart_work, restart_work_handler);

static void on_connected(struct bt_conn *conn, uint8_t err)
{
    if (s_state != HF_BLE_STATE_ADVERTISING) {
        return;
    }
    if (err) {
        /* Advertising has stopped; restart once the object is free. */
        s_restart_pending = true;
        s_state = HF_BLE_STATE_STARTING;
        return;
    }
    s_conn = bt_conn_ref(conn);
    s_state = HF_BLE_STATE_CONNECTED;
    if (s_on_connected != NULL) {
        s_on_connected();
    }
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
    (void)reason;
    if (conn != s_conn) {
        return;
    }
    k_spinlock_key_t key = k_spin_lock(&s_lock);
    s_conn = NULL;
    k_spin_unlock(&s_lock, key);
    bt_conn_unref(conn);
    memset(s_subscribed, 0, sizeof s_subscribed);
    s_restart_pending = true;
    s_state = HF_BLE_STATE_STARTING;
    if (s_on_disconnected != NULL) {
        s_on_disconnected();
    }
}

/* Connectable advertising cannot restart until the connection object has
 * been returned to the pool. */
static void on_recycled(void)
{
    if (s_restart_pending) {
        s_restart_pending = false;
        k_work_submit(&s_restart_work);
    }
}

BT_CONN_CB_DEFINE(s_conn_callbacks) = {
    .connected = on_connected,
    .disconnected = on_disconnected,
    .recycled = on_recycled,
};

/* ---- public API --------------------------------------------------- */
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
    int err;

    if (s_state != HF_BLE_STATE_OFF || service_uuid == NULL
        || device_name == NULL || !table_valid(chars, char_count)) {
        return false;
    }
    name_len = strlen(device_name);
    if (name_len == 0 || name_len > HF_BLE_MAX_NAME_LEN) {
        return false;
    }

    set_uuid(&s_service_uuid, service_uuid);
    memcpy(s_name, device_name, name_len + 1u);
    s_chars = chars;
    s_count = char_count;

    /* Registering before bt_enable() is one of the two supported points. */
    build_table();
    if (bt_gatt_service_register(&s_service) != 0) {
        return false;
    }
    err = bt_enable(NULL);
    if (err != 0 && err != -EALREADY) {
        (void)bt_gatt_service_unregister(&s_service);
        return false;
    }
    if (bt_set_name(s_name) != 0) {
        (void)bt_gatt_service_unregister(&s_service);
        return false;
    }
    start_advertising();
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

bool hf_ble_char_set(size_t char_index, const uint8_t *data, size_t len)
{
    if (!value_args_valid(char_index, HF_BLE_PROP_READ, data, len)) {
        return false;
    }
    store_value(char_index, data, len);
    return true;
}

bool hf_ble_notify(size_t char_index, const uint8_t *data, size_t len)
{
    if (!value_args_valid(char_index, HF_BLE_PROP_NOTIFY, data, len)
        || s_state != HF_BLE_STATE_CONNECTED || !s_subscribed[char_index]) {
        return false;
    }
    /* A BT thread may drop the connection while we are using it. */
    k_spinlock_key_t key = k_spin_lock(&s_lock);
    struct bt_conn *conn = s_conn != NULL ? bt_conn_ref(s_conn) : NULL;
    k_spin_unlock(&s_lock, key);
    if (conn == NULL) {
        return false;
    }
    int err = bt_gatt_notify(conn, s_value_attr[char_index], data,
                             (uint16_t)len);
    bt_conn_unref(conn);
    if (err != 0) {
        return false;
    }
    if (s_chars[char_index].properties & HF_BLE_PROP_READ) {
        store_value(char_index, data, len);
    }
    return true;
}

#ifdef HF_BLE_UNIT_TEST
void hf_ble_test_reset(void)
{
    s_chars = NULL;
    s_count = 0;
    s_state = HF_BLE_STATE_OFF;
    s_conn = NULL;
    s_restart_pending = false;
    memset(s_subscribed, 0, sizeof s_subscribed);
    memset(s_value_len, 0, sizeof s_value_len);
    s_on_connected = NULL;
    s_on_disconnected = NULL;
    s_on_write = NULL;
    s_on_subscribe = NULL;
}
#endif

#endif /* HF_ENABLE_BLE && TARGET_NRF52 */
