/* Fake STM32WB BLE stack + remote central, implementing
 * ble_contract/ble_fake.h for stm/ble/hal_port_ble.c. Stimulus is queued
 * and delivered by UTIL_SEQ_Run(), i.e. from hf_ble_poll(). */
#include <stdbool.h>
#include <string.h>

#include "fake_wb.h"
#include "ble_fake.h"
#include "hf_ble_stm32wb.h"

#define FAKE_CHARS 8u
#define FAKE_VALUE 32u
#define FAKE_CONN  1u

void hf_ble_test_reset(void);

typedef struct {
    uint16_t handle;
    uint8_t value[FAKE_VALUE];
    size_t len;
} char_t;

static char_t s_chars[FAKE_CHARS];
static size_t s_char_count;
static uint16_t s_next_handle;
static bool s_advertising, s_adv_fail, s_busy;
static size_t s_notify_count, s_notify_len, s_notify_index;
static uint8_t s_notify_data[FAKE_VALUE];

static void (*s_task)(void);
static bool s_pending;
static void (*s_event_rx)(void *payload);
static TL_EvtPacket_t s_packet;

static char_t *by_handle(uint16_t handle)
{
    for (size_t i = 0; i < s_char_count; i++) {
        if (s_chars[i].handle == handle) {
            return &s_chars[i];
        }
    }
    return NULL;
}

/* ---- sequencer and transport -------------------------------------- */
void UTIL_SEQ_RegTask(uint32_t task_bm, uint32_t flags, void (*task)(void))
{
    (void)task_bm; (void)flags;
    s_task = task;
}

void UTIL_SEQ_SetTask(uint32_t task_bm, uint32_t prio)
{
    (void)task_bm; (void)prio;
    s_pending = true;
}

void UTIL_SEQ_Run(uint32_t mask)
{
    (void)mask;
    if (s_pending && s_task != NULL) {
        s_pending = false;
        s_task();
    }
}

void UTIL_SEQ_PauseTask(uint32_t task_bm) { (void)task_bm; }
void UTIL_SEQ_ResumeTask(uint32_t task_bm) { (void)task_bm; }
void UTIL_SEQ_SetEvt(uint32_t evt_bm) { (void)evt_bm; }
void UTIL_SEQ_WaitEvt(uint32_t evt_bm) { (void)evt_bm; }
void UTIL_LPM_SetOffMode(uint32_t id_bm, int state) { (void)id_bm; (void)state; }

void hci_init(void (*user_evt_rx)(void *payload), void *conf)
{
    (void)conf;
    s_event_rx = user_evt_rx;
}

void hci_user_evt_proc(void)
{
    tHCI_UserEvtRxParam param = { HCI_TL_UserEventFlow_Enable, &s_packet };
    if (s_event_rx != NULL) {
        s_event_rx(&param);
    }
}

void hci_resume_flow(void) {}

SVCCTL_UserEvtFlowStatus_t SVCCTL_UserEvtRx(void *p_packet)
{
    return SVCCTL_App_Notification(p_packet);
}

void SVCCTL_Init(void) {}
SHCI_CmdStatus_t SHCI_C2_BLE_Init(SHCI_C2_Ble_Init_Cmd_Packet_t *p) { (void)p; return SHCI_Success; }

/* ---- commands ----------------------------------------------------- */
tBleStatus hci_reset(void) { return BLE_STATUS_SUCCESS; }

tBleStatus hci_le_set_scan_response_data(uint8_t len, const uint8_t *data)
{
    (void)data;
    return len <= 31u ? BLE_STATUS_SUCCESS : FAKE_ERROR;
}

tBleStatus aci_hal_write_config_data(uint8_t o, uint8_t l, const uint8_t *v)
{ (void)o; (void)l; (void)v; return BLE_STATUS_SUCCESS; }
tBleStatus aci_hal_set_tx_power_level(uint8_t h, uint8_t l)
{ (void)h; (void)l; return BLE_STATUS_SUCCESS; }
tBleStatus aci_gatt_init(void) { return BLE_STATUS_SUCCESS; }

tBleStatus aci_gap_init(uint8_t role, uint8_t privacy, uint8_t name_len,
                        uint16_t *service, uint16_t *name_char, uint16_t *appearance_char)
{
    (void)role; (void)privacy; (void)name_len;
    *service = 0x100; *name_char = 0x101; *appearance_char = 0x103;
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gap_set_io_capability(uint8_t io) { (void)io; return BLE_STATUS_SUCCESS; }

tBleStatus aci_gap_set_authentication_requirement(uint8_t bonding, uint8_t mitm, uint8_t sc,
    uint8_t keypress, uint8_t key_min, uint8_t key_max, uint8_t fixed_pin, uint32_t pin,
    uint8_t identity)
{
    (void)bonding; (void)mitm; (void)sc; (void)keypress; (void)key_min;
    (void)key_max; (void)fixed_pin; (void)pin; (void)identity;
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gap_set_discoverable(uint8_t type, uint16_t min, uint16_t max, uint8_t addr_type,
    uint8_t filter, uint8_t name_len, const uint8_t *name, uint8_t uuid_len,
    const uint8_t *uuids, uint16_t conn_min, uint16_t conn_max)
{
    (void)type; (void)min; (void)max; (void)addr_type; (void)filter;
    (void)name_len; (void)name; (void)uuid_len; (void)uuids;
    (void)conn_min; (void)conn_max;
    if (s_adv_fail) {
        return FAKE_ERROR;
    }
    s_advertising = true;
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gatt_add_service(uint8_t uuid_type, const Service_UUID_t *uuid, uint8_t type,
                                uint8_t max_records, uint16_t *handle)
{
    (void)uuid_type; (void)uuid; (void)type; (void)max_records;
    *handle = s_next_handle++;
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gatt_add_char(uint16_t service, uint8_t uuid_type, const Char_UUID_t *uuid,
    uint16_t len, uint8_t props, uint8_t security, uint8_t events, uint8_t key_size,
    uint8_t variable, uint16_t *handle)
{
    (void)service; (void)uuid_type; (void)uuid; (void)len; (void)security;
    (void)events; (void)key_size; (void)variable;
    if (s_char_count == FAKE_CHARS) {
        return FAKE_ERROR;
    }
    *handle = s_next_handle;
    s_chars[s_char_count].handle = s_next_handle;
    s_chars[s_char_count++].len = 0;
    s_next_handle = (uint16_t)(s_next_handle + ((props & CHAR_PROP_NOTIFY) ? 3 : 2));
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gatt_update_char_value(uint16_t service, uint16_t handle, uint8_t offset,
                                      uint8_t len, const uint8_t *value)
{
    (void)service; (void)handle; (void)offset; (void)len; (void)value;
    return BLE_STATUS_SUCCESS; /* only used for the GAP device name */
}

tBleStatus aci_gatt_update_char_value_ext(uint16_t conn, uint16_t service, uint16_t handle,
    uint8_t update_type, uint16_t char_len, uint16_t offset, uint8_t len, const uint8_t *value)
{
    char_t *c = by_handle(handle);
    (void)conn; (void)service; (void)offset;
    if (c == NULL || len > FAKE_VALUE || (update_type != 0 && s_busy)) {
        return FAKE_ERROR;
    }
    memcpy(c->value, value, len);
    c->len = char_len;
    if (update_type != 0) {
        s_notify_count++;
        s_notify_index = (size_t)(c - s_chars);
        s_notify_len = len;
        memcpy(s_notify_data, value, len);
    }
    return BLE_STATUS_SUCCESS;
}

/* ---- contract hooks ----------------------------------------------- */
static hci_event_pckt *new_event(uint8_t code)
{
    hci_uart_pckt *uart = (hci_uart_pckt *)s_packet.evtserial;
    hci_event_pckt *event = (hci_event_pckt *)uart->data;

    memset(&s_packet, 0, sizeof s_packet);
    event->evt = code;
    return event;
}

void ble_fake_reset(void)
{
    hf_ble_test_reset();
    s_char_count = 0;
    s_next_handle = 1;
    s_advertising = s_adv_fail = s_busy = s_pending = false;
    s_notify_count = s_notify_len = 0;
    s_task = NULL;
    s_event_rx = NULL;
}

void ble_fake_stack_ready(void)
{
    static const uint8_t address[6] = { 1, 2, 3, 4, 5, 6 };
    hf_ble_stm32wb_cpu2_ready(address);
}

bool ble_fake_is_advertising(void) { return s_advertising; }

void ble_fake_connect(void)
{
    hci_event_pckt *event = new_event(HCI_LE_META_EVT_CODE);
    evt_le_meta_event *meta = (evt_le_meta_event *)event->data;
    hci_le_connection_complete_event_rp0 *c =
        (hci_le_connection_complete_event_rp0 *)meta->data;

    s_advertising = false;
    meta->subevent = HCI_LE_CONNECTION_COMPLETE_SUBEVT_CODE;
    c->Connection_Handle = FAKE_CONN;
    hci_notify_asynch_evt(NULL);
}

void ble_fake_disconnect(void)
{
    hci_event_pckt *event = new_event(HCI_DISCONNECTION_COMPLETE_EVT_CODE);
    hci_disconnection_complete_event_rp0 *d =
        (hci_disconnection_complete_event_rp0 *)event->data;

    d->Connection_Handle = FAKE_CONN;
    hci_notify_asynch_evt(NULL);
}

static void attribute_modified(uint16_t handle, const uint8_t *data, size_t len)
{
    hci_event_pckt *event = new_event(HCI_VENDOR_SPECIFIC_DEBUG_EVT_CODE);
    evt_blecore_aci *aci = (evt_blecore_aci *)event->data;
    aci_gatt_attribute_modified_event_rp0 *m =
        (aci_gatt_attribute_modified_event_rp0 *)aci->data;

    aci->ecode = ACI_GATT_ATTRIBUTE_MODIFIED_VSEVT_CODE;
    m->Connection_Handle = FAKE_CONN;
    m->Attr_Handle = handle;
    m->Attr_Data_Length = (uint16_t)len;
    memcpy(m->Attr_Data, data, len);
    hci_notify_asynch_evt(NULL);
}

void ble_fake_write(size_t char_index, const uint8_t *data, size_t len)
{
    if (char_index < s_char_count && len <= FAKE_VALUE) {
        attribute_modified((uint16_t)(s_chars[char_index].handle + 1u), data, len);
    }
}

void ble_fake_subscribe(size_t char_index, bool enabled)
{
    const uint8_t cccd[2] = { enabled ? 1u : 0u, 0 };
    if (char_index < s_char_count) {
        attribute_modified((uint16_t)(s_chars[char_index].handle + 2u), cccd, 2);
    }
}

size_t ble_fake_read(size_t char_index, uint8_t *out, size_t cap)
{
    if (char_index >= s_char_count || s_chars[char_index].len > cap) {
        return 0;
    }
    memcpy(out, s_chars[char_index].value, s_chars[char_index].len);
    return s_chars[char_index].len;
}

size_t ble_fake_notify_count(void) { return s_notify_count; }

size_t ble_fake_last_notify(size_t *char_index, uint8_t *out, size_t cap)
{
    if (s_notify_count == 0 || s_notify_len > cap) {
        return 0;
    }
    *char_index = s_notify_index;
    memcpy(out, s_notify_data, s_notify_len);
    return s_notify_len;
}

void ble_fake_set_advertising_failure(bool fail) { s_adv_fail = fail; }
void ble_fake_set_busy(bool busy) { s_busy = busy; }
