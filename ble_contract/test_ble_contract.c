/* Vendor-independent contract tests for include/hal_ble_wrapper.h.
 * Link with one BLE adapter, its fake (implements ble_fake.h) and Unity. */
#include <string.h>

#include "unity.h"
#include "hal_ble_wrapper.h"
#include "ble_fake.h"

enum { RW = 0, NTF = 1, RO = 2, WNR = 3, TABLE_LEN = 4 };

static const uint8_t SERVICE[16] = { 0x01 };
static const hf_ble_char_t CHARS[TABLE_LEN] = {
    [RW]  = { { 0x02 }, HF_BLE_PROP_READ | HF_BLE_PROP_WRITE, 4 },
    [NTF] = { { 0x03 }, HF_BLE_PROP_READ | HF_BLE_PROP_NOTIFY, HF_BLE_MAX_VALUE_LEN },
    [RO]  = { { 0x04 }, HF_BLE_PROP_READ, 4 },
    [WNR] = { { 0x05 }, HF_BLE_PROP_WRITE_NO_RSP, 4 },
};

static const uint8_t DATA[HF_BLE_MAX_VALUE_LEN + 1] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21
};

/* ---- callback recorder ------------------------------------------- */
static int s_connected, s_disconnected, s_writes, s_subscribes;
static size_t s_index, s_len;
static uint8_t s_data[HF_BLE_MAX_VALUE_LEN];
static bool s_enabled, s_echo_result;

static void on_connected(void) { s_connected++; }
static void on_disconnected(void) { s_disconnected++; }

static void on_write(size_t index, const uint8_t *data, size_t len)
{
    s_writes++;
    s_index = index;
    s_len = len;
    if (len <= sizeof s_data) {
        memcpy(s_data, data, len);
    }
}

static void on_subscribe(size_t index, bool enabled)
{
    s_subscribes++;
    s_index = index;
    s_enabled = enabled;
}

static void echo_on_write(size_t index, const uint8_t *data, size_t len)
{
    (void)index;
    s_echo_result = hf_ble_notify(NTF, data, len);
}

/* ---- helpers ------------------------------------------------------ */
static void start(void)
{
    TEST_ASSERT_TRUE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, "hf-test"));
    ble_fake_stack_ready();
    hf_ble_poll();
}

static void connect(void)    { ble_fake_connect();    hf_ble_poll(); }
static void disconnect(void) { ble_fake_disconnect(); hf_ble_poll(); }

static void write(size_t index, size_t len)
{
    ble_fake_write(index, DATA, len);
    hf_ble_poll();
}

static void subscribe(size_t index, bool on)
{
    ble_fake_subscribe(index, on);
    hf_ble_poll();
}

void setUp(void)
{
    ble_fake_reset();
    s_connected = s_disconnected = s_writes = s_subscribes = 0;
    s_index = s_len = 0;
    s_enabled = s_echo_result = false;
    memset(s_data, 0, sizeof s_data);
    hf_ble_set_connected_callback(on_connected);
    hf_ble_set_disconnected_callback(on_disconnected);
    hf_ble_set_write_callback(on_write);
    hf_ble_set_subscribe_callback(on_subscribe);
}

void tearDown(void) {}

/* ---- init --------------------------------------------------------- */
void test_init_valid_table_advertises(void)
{
    start();
    TEST_ASSERT_TRUE(ble_fake_is_advertising());
    TEST_ASSERT_FALSE(hf_ble_connected());
}

void test_init_rejects_null_pointers(void)
{
    TEST_ASSERT_FALSE(hf_ble_init(NULL, CHARS, TABLE_LEN, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, NULL, TABLE_LEN, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, NULL));
    ble_fake_stack_ready();
    hf_ble_poll();
    TEST_ASSERT_FALSE(ble_fake_is_advertising());
}

void test_init_rejects_bad_count(void)
{
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, 0, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, HF_BLE_MAX_CHARS + 1u, "n"));
}

void test_init_rejects_bad_entry(void)
{
    static const hf_ble_char_t no_props = { { 1 }, 0, 4 };
    static const hf_ble_char_t unknown_prop = { { 1 }, 0x80, 4 };
    static const hf_ble_char_t zero_len = { { 1 }, HF_BLE_PROP_READ, 0 };
    static const hf_ble_char_t too_long = { { 1 }, HF_BLE_PROP_READ, HF_BLE_MAX_VALUE_LEN + 1 };

    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, &no_props, 1, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, &unknown_prop, 1, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, &zero_len, 1, "n"));
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, &too_long, 1, "n"));
}

void test_init_checks_name_length(void)
{
    char name[HF_BLE_MAX_NAME_LEN + 2u];
    memset(name, 'a', sizeof name);

    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, ""));
    name[HF_BLE_MAX_NAME_LEN + 1u] = '\0';
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, name));
    name[HF_BLE_MAX_NAME_LEN] = '\0';
    TEST_ASSERT_TRUE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, name));
}

void test_second_init_fails(void)
{
    start();
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, TABLE_LEN, "again"));
}

void test_maximum_table_works_at_last_index(void)
{
    static hf_ble_char_t full[HF_BLE_MAX_CHARS];
    for (size_t i = 0; i < HF_BLE_MAX_CHARS; i++) {
        full[i].uuid[0] = (uint8_t)(i + 2u);
        full[i].properties = HF_BLE_PROP_WRITE;
        full[i].max_len = HF_BLE_MAX_VALUE_LEN;
    }
    TEST_ASSERT_TRUE(hf_ble_init(SERVICE, full, HF_BLE_MAX_CHARS, "full"));
    ble_fake_stack_ready();
    hf_ble_poll();
    connect();
    write(HF_BLE_MAX_CHARS - 1u, HF_BLE_MAX_VALUE_LEN);
    TEST_ASSERT_EQUAL_INT(1, s_writes);
    TEST_ASSERT_EQUAL_size_t(HF_BLE_MAX_CHARS - 1u, s_index);
    TEST_ASSERT_EQUAL_size_t(HF_BLE_MAX_VALUE_LEN, s_len);
}

/* ---- before init -------------------------------------------------- */
void test_calls_before_init_are_safe(void)
{
    hf_ble_poll();
    TEST_ASSERT_FALSE(hf_ble_connected());
    TEST_ASSERT_FALSE(hf_ble_char_set(RW, DATA, 1));
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 1));
}

/* ---- state -------------------------------------------------------- */
void test_state_follows_init_connect_disconnect(void)
{
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_OFF, hf_ble_state());
    start();
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_ADVERTISING, hf_ble_state());
    connect();
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_CONNECTED, hf_ble_state());
    disconnect();
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_ADVERTISING, hf_ble_state());
}

void test_rejected_init_leaves_state_off(void)
{
    TEST_ASSERT_FALSE(hf_ble_init(SERVICE, CHARS, 0, "n"));
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_OFF, hf_ble_state());
}

void test_setup_failure_is_reported(void)
{
    ble_fake_set_advertising_failure(true);
    /* Synchronous stacks reject init; deferred ones accept, then fail. */
    bool accepted = hf_ble_init(SERVICE, CHARS, TABLE_LEN, "hf-test");
    ble_fake_stack_ready();
    hf_ble_poll();
    TEST_ASSERT_EQUAL_INT(accepted ? HF_BLE_STATE_FAILED : HF_BLE_STATE_OFF,
                          hf_ble_state());
    TEST_ASSERT_FALSE(ble_fake_is_advertising());
}

void test_failed_advertising_restart_is_reported(void)
{
    start();
    connect();
    ble_fake_set_advertising_failure(true);
    disconnect();
    TEST_ASSERT_EQUAL_INT(HF_BLE_STATE_FAILED, hf_ble_state());
    TEST_ASSERT_FALSE(hf_ble_connected());
}

/* ---- connection --------------------------------------------------- */
void test_connect_and_disconnect_callbacks(void)
{
    start();
    connect();
    TEST_ASSERT_TRUE(hf_ble_connected());
    TEST_ASSERT_EQUAL_INT(1, s_connected);
    disconnect();
    TEST_ASSERT_FALSE(hf_ble_connected());
    TEST_ASSERT_EQUAL_INT(1, s_disconnected);
}

void test_advertising_restarts_and_reconnect_works(void)
{
    start();
    connect();
    disconnect();
    TEST_ASSERT_TRUE(ble_fake_is_advertising());
    connect();
    TEST_ASSERT_TRUE(hf_ble_connected());
    TEST_ASSERT_EQUAL_INT(2, s_connected);
}

void test_null_callbacks_are_ignored(void)
{
    TEST_ASSERT_TRUE(hf_ble_set_connected_callback(NULL));
    TEST_ASSERT_TRUE(hf_ble_set_disconnected_callback(NULL));
    TEST_ASSERT_TRUE(hf_ble_set_write_callback(NULL));
    TEST_ASSERT_TRUE(hf_ble_set_subscribe_callback(NULL));
    start();
    connect();
    write(RW, 1);
    subscribe(NTF, true);
    disconnect();
    TEST_ASSERT_EQUAL_INT(0, s_connected + s_disconnected + s_writes + s_subscribes);
}

void test_poll_with_nothing_pending_does_nothing(void)
{
    start();
    hf_ble_poll();
    hf_ble_poll();
    TEST_ASSERT_EQUAL_INT(0, s_connected + s_disconnected + s_writes + s_subscribes);
}

/* ---- writes ------------------------------------------------------- */
void test_write_delivers_index_length_and_data(void)
{
    start();
    connect();
    write(RW, 3);
    TEST_ASSERT_EQUAL_INT(1, s_writes);
    TEST_ASSERT_EQUAL_size_t(RW, s_index);
    TEST_ASSERT_EQUAL_size_t(3, s_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(DATA, s_data, 3);
}

void test_write_without_response_is_delivered(void)
{
    start();
    connect();
    write(WNR, 4);
    TEST_ASSERT_EQUAL_INT(1, s_writes);
    TEST_ASSERT_EQUAL_size_t(WNR, s_index);
}

void test_disallowed_writes_are_not_delivered(void)
{
    start();
    connect();
    write(RO, 1);               /* not writable */
    write(RW, 5);               /* longer than max_len 4 */
    write(RW, 0);               /* empty */
    TEST_ASSERT_EQUAL_INT(0, s_writes);
}

/* ---- subscribe ---------------------------------------------------- */
void test_subscribe_on_and_off(void)
{
    start();
    connect();
    subscribe(NTF, true);
    TEST_ASSERT_EQUAL_INT(1, s_subscribes);
    TEST_ASSERT_EQUAL_size_t(NTF, s_index);
    TEST_ASSERT_TRUE(s_enabled);
    subscribe(NTF, false);
    TEST_ASSERT_EQUAL_INT(2, s_subscribes);
    TEST_ASSERT_FALSE(s_enabled);
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 1));
}

/* ---- read value --------------------------------------------------- */
void test_value_is_empty_until_set(void)
{
    uint8_t out[HF_BLE_MAX_VALUE_LEN];
    start();
    TEST_ASSERT_EQUAL_size_t(0, ble_fake_read(RO, out, sizeof out));
}

void test_char_set_copies_and_survives_disconnect(void)
{
    uint8_t src[2] = { 0xAA, 0xBB };
    uint8_t out[HF_BLE_MAX_VALUE_LEN];
    start();
    TEST_ASSERT_TRUE(hf_ble_char_set(RO, src, sizeof src));
    src[0] = 0;
    connect();
    disconnect();
    TEST_ASSERT_EQUAL_size_t(2, ble_fake_read(RO, out, sizeof out));
    TEST_ASSERT_EQUAL_HEX8(0xAA, out[0]);
    TEST_ASSERT_EQUAL_HEX8(0xBB, out[1]);
}

void test_char_set_rejects_bad_arguments(void)
{
    start();
    TEST_ASSERT_FALSE(hf_ble_char_set(TABLE_LEN, DATA, 1));
    TEST_ASSERT_FALSE(hf_ble_char_set(WNR, DATA, 1));   /* no READ */
    TEST_ASSERT_FALSE(hf_ble_char_set(RO, NULL, 1));
    TEST_ASSERT_FALSE(hf_ble_char_set(RO, DATA, 0));
    TEST_ASSERT_FALSE(hf_ble_char_set(RO, DATA, 5));
}

/* ---- notify ------------------------------------------------------- */
void test_notify_when_not_connected_fails(void)
{
    start();
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 1));
    TEST_ASSERT_EQUAL_size_t(0, ble_fake_notify_count());
}

void test_notify_when_not_subscribed_fails_and_keeps_value(void)
{
    uint8_t out[HF_BLE_MAX_VALUE_LEN];
    start();
    connect();
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 2));
    TEST_ASSERT_EQUAL_size_t(0, ble_fake_notify_count());
    TEST_ASSERT_EQUAL_size_t(0, ble_fake_read(NTF, out, sizeof out));
}

void test_notify_sends_data_and_updates_value(void)
{
    uint8_t out[HF_BLE_MAX_VALUE_LEN];
    size_t index = TABLE_LEN;
    start();
    connect();
    subscribe(NTF, true);
    TEST_ASSERT_TRUE(hf_ble_notify(NTF, DATA, HF_BLE_MAX_VALUE_LEN));
    TEST_ASSERT_EQUAL_size_t(1, ble_fake_notify_count());
    TEST_ASSERT_EQUAL_size_t(HF_BLE_MAX_VALUE_LEN, ble_fake_last_notify(&index, out, sizeof out));
    TEST_ASSERT_EQUAL_size_t(NTF, index);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(DATA, out, HF_BLE_MAX_VALUE_LEN);
    TEST_ASSERT_EQUAL_size_t(HF_BLE_MAX_VALUE_LEN, ble_fake_read(NTF, out, sizeof out));
}

void test_notify_rejects_bad_arguments(void)
{
    start();
    connect();
    subscribe(NTF, true);
    TEST_ASSERT_FALSE(hf_ble_notify(TABLE_LEN, DATA, 1));
    TEST_ASSERT_FALSE(hf_ble_notify(RO, DATA, 1));      /* no NOTIFY */
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, NULL, 1));
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 0));
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, HF_BLE_MAX_VALUE_LEN + 1u));
    TEST_ASSERT_EQUAL_size_t(0, ble_fake_notify_count());
}

void test_notify_fails_while_stack_busy_then_succeeds(void)
{
    start();
    connect();
    subscribe(NTF, true);
    ble_fake_set_busy(true);
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 1));
    ble_fake_set_busy(false);
    TEST_ASSERT_TRUE(hf_ble_notify(NTF, DATA, 1));
}

void test_disconnect_clears_subscription_silently(void)
{
    start();
    connect();
    subscribe(NTF, true);
    disconnect();
    TEST_ASSERT_EQUAL_INT(1, s_subscribes);
    connect();
    TEST_ASSERT_FALSE(hf_ble_notify(NTF, DATA, 1));
}

void test_notify_from_write_callback(void)
{
    TEST_ASSERT_TRUE(hf_ble_set_write_callback(echo_on_write));
    start();
    connect();
    subscribe(NTF, true);
    write(RW, 2);
    TEST_ASSERT_TRUE(s_echo_result);
    TEST_ASSERT_EQUAL_size_t(1, ble_fake_notify_count());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_valid_table_advertises);
    RUN_TEST(test_init_rejects_null_pointers);
    RUN_TEST(test_init_rejects_bad_count);
    RUN_TEST(test_init_rejects_bad_entry);
    RUN_TEST(test_init_checks_name_length);
    RUN_TEST(test_second_init_fails);
    RUN_TEST(test_maximum_table_works_at_last_index);
    RUN_TEST(test_calls_before_init_are_safe);
    RUN_TEST(test_state_follows_init_connect_disconnect);
    RUN_TEST(test_rejected_init_leaves_state_off);
    RUN_TEST(test_setup_failure_is_reported);
    RUN_TEST(test_failed_advertising_restart_is_reported);
    RUN_TEST(test_connect_and_disconnect_callbacks);
    RUN_TEST(test_advertising_restarts_and_reconnect_works);
    RUN_TEST(test_null_callbacks_are_ignored);
    RUN_TEST(test_poll_with_nothing_pending_does_nothing);
    RUN_TEST(test_write_delivers_index_length_and_data);
    RUN_TEST(test_write_without_response_is_delivered);
    RUN_TEST(test_disallowed_writes_are_not_delivered);
    RUN_TEST(test_subscribe_on_and_off);
    RUN_TEST(test_value_is_empty_until_set);
    RUN_TEST(test_char_set_copies_and_survives_disconnect);
    RUN_TEST(test_char_set_rejects_bad_arguments);
    RUN_TEST(test_notify_when_not_connected_fails);
    RUN_TEST(test_notify_when_not_subscribed_fails_and_keeps_value);
    RUN_TEST(test_notify_sends_data_and_updates_value);
    RUN_TEST(test_notify_rejects_bad_arguments);
    RUN_TEST(test_notify_fails_while_stack_busy_then_succeeds);
    RUN_TEST(test_disconnect_clears_subscription_silently);
    RUN_TEST(test_notify_from_write_callback);
    return UNITY_END();
}
