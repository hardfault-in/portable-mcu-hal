#ifndef FAKE_BT_CONN_H
#define FAKE_BT_CONN_H
#include <stdint.h>
struct bt_conn { int unused; };
struct bt_conn_cb {
    void (*connected)(struct bt_conn *conn, uint8_t err);
    void (*disconnected)(struct bt_conn *conn, uint8_t reason);
    void (*recycled)(void);
};
/* One definition only, so the fake stack can call it. */
#define BT_CONN_CB_DEFINE(name) const struct bt_conn_cb fake_bt_conn_cb
struct bt_conn *bt_conn_ref(struct bt_conn *conn);
void bt_conn_unref(struct bt_conn *conn);
#endif
