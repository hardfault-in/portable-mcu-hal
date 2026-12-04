/* Fake Zephyr Bluetooth host + remote central, implementing
 * ble_contract/ble_fake.h for nrf/ble/hal_port_ble.c. */
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>

#include "ble_fake.h"

#define FAKE_VALUE 32u

void hf_ble_test_reset(void);
extern const struct bt_conn_cb fake_bt_conn_cb;

static struct bt_gatt_service *s_svc;
static struct bt_conn s_conn;
static bool s_advertising, s_adv_fail, s_busy;
static size_t s_notify_count, s_notify_len;
static const struct bt_gatt_attr *s_notify_attr;
static uint8_t s_notify_data[FAKE_VALUE];

/* The index-th characteristic value: the attribute after each declaration. */
static const struct bt_gatt_attr *value_attr(size_t index)
{
    size_t seen = 0;
    for (size_t i = 0; s_svc != NULL && i + 1 < s_svc->attr_count; i++) {
        if (s_svc->attrs[i].read == bt_gatt_attr_read_chrc && seen++ == index) {
            return &s_svc->attrs[i + 1];
        }
    }
    return NULL;
}

/* ---- host API ----------------------------------------------------- */
int bt_enable(bt_ready_cb_t cb) { (void)cb; return 0; }
int bt_set_name(const char *name) { (void)name; return 0; }

int bt_le_adv_start(const struct bt_le_adv_param *param, const struct bt_data *ad,
                    size_t ad_len, const struct bt_data *sd, size_t sd_len)
{
    (void)param; (void)ad; (void)ad_len; (void)sd; (void)sd_len;
    if (s_adv_fail) {
        return -1;
    }
    s_advertising = true;
    return 0;
}

struct bt_conn *bt_conn_ref(struct bt_conn *conn) { return conn; }
void bt_conn_unref(struct bt_conn *conn) { (void)conn; }

int bt_gatt_service_register(struct bt_gatt_service *svc) { s_svc = svc; return 0; }
int bt_gatt_service_unregister(struct bt_gatt_service *svc) { (void)svc; s_svc = NULL; return 0; }

ssize_t bt_gatt_attr_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
    void *buf, uint16_t buf_len, uint16_t offset, const void *value, uint16_t value_len)
{
    uint16_t n;
    (void)conn; (void)attr;
    if (offset > value_len) {
        return -1;
    }
    n = (uint16_t)(value_len - offset);
    if (n > buf_len) {
        n = buf_len;
    }
    memcpy(buf, (const uint8_t *)value + offset, n);
    return n;
}

ssize_t bt_gatt_attr_read_service(struct bt_conn *c, const struct bt_gatt_attr *a,
    void *b, uint16_t l, uint16_t o) { (void)c; (void)a; (void)b; (void)l; (void)o; return 0; }
ssize_t bt_gatt_attr_read_chrc(struct bt_conn *c, const struct bt_gatt_attr *a,
    void *b, uint16_t l, uint16_t o) { (void)c; (void)a; (void)b; (void)l; (void)o; return 0; }
ssize_t bt_gatt_attr_read_ccc(struct bt_conn *c, const struct bt_gatt_attr *a,
    void *b, uint16_t l, uint16_t o) { (void)c; (void)a; (void)b; (void)l; (void)o; return 0; }

ssize_t bt_gatt_attr_write_ccc(struct bt_conn *conn, const struct bt_gatt_attr *attr,
    const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
    struct bt_gatt_ccc_managed_user_data *ccc = attr->user_data;
    const uint8_t *b = buf;
    uint16_t value = (uint16_t)(b[0] | (b[1] << 8));
    (void)offset; (void)flags;
    if (ccc->cfg_write != NULL) {
        (void)ccc->cfg_write(conn, attr, value);
    }
    ccc->value = value;
    return len;
}

int bt_gatt_notify(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                   const void *data, uint16_t len)
{
    (void)conn;
    if (s_busy || len > FAKE_VALUE) {
        return -1;
    }
    s_notify_count++;
    s_notify_attr = attr;
    s_notify_len = len;
    memcpy(s_notify_data, data, len);
    return 0;
}

/* ---- contract hooks ----------------------------------------------- */
void ble_fake_reset(void)
{
    hf_ble_test_reset();
    s_svc = NULL;
    s_advertising = s_adv_fail = s_busy = false;
    s_notify_count = s_notify_len = 0;
}

void ble_fake_stack_ready(void) {} /* bt_enable(NULL) is synchronous */
bool ble_fake_is_advertising(void) { return s_advertising; }

void ble_fake_connect(void)
{
    s_advertising = false;
    fake_bt_conn_cb.connected(&s_conn, 0);
}

void ble_fake_disconnect(void)
{
    fake_bt_conn_cb.disconnected(&s_conn, 0);
    fake_bt_conn_cb.recycled();
}

void ble_fake_write(size_t char_index, const uint8_t *data, size_t len)
{
    const struct bt_gatt_attr *a = value_attr(char_index);
    /* A real host rejects writes to attributes without a write handler. */
    if (a != NULL && a->write != NULL) {
        (void)a->write(&s_conn, a, data, (uint16_t)len, 0, 0);
    }
}

void ble_fake_subscribe(size_t char_index, bool enabled)
{
    const struct bt_gatt_attr *a = value_attr(char_index);
    uint8_t value[2] = { enabled ? BT_GATT_CCC_NOTIFY : 0, 0 };
    if (a != NULL && a + 1 < s_svc->attrs + s_svc->attr_count
        && a[1].write == bt_gatt_attr_write_ccc) {
        (void)a[1].write(&s_conn, &a[1], value, 2, 0, 0);
    }
}

size_t ble_fake_read(size_t char_index, uint8_t *out, size_t cap)
{
    const struct bt_gatt_attr *a = value_attr(char_index);
    ssize_t n;
    if (a == NULL || a->read == NULL) {
        return 0;
    }
    n = a->read(&s_conn, a, out, (uint16_t)cap, 0);
    return n < 0 ? 0 : (size_t)n;
}

size_t ble_fake_notify_count(void) { return s_notify_count; }

size_t ble_fake_last_notify(size_t *char_index, uint8_t *out, size_t cap)
{
    if (s_notify_count == 0 || s_notify_len > cap) {
        return 0;
    }
    for (size_t i = 0; value_attr(i) != NULL; i++) {
        if (value_attr(i) == s_notify_attr) {
            *char_index = i;
        }
    }
    memcpy(out, s_notify_data, s_notify_len);
    return s_notify_len;
}

void ble_fake_set_advertising_failure(bool fail) { s_adv_fail = fail; }
void ble_fake_set_busy(bool busy) { s_busy = busy; }
