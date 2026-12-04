/* STM32WB55 BLE adapter for include/hal_ble_wrapper.h.
 * Written against STM32CubeWB v1.25.0. The start-up order, transport
 * hooks and event handling follow Applications/BLE/BLE_p2pServer
 * (STM32_WPAN/App/app_ble.c) and svc/Src/p2p_stm.c.
 *
 * STATUS: builds only. Never run on hardware.
 *
 * Project requirements: see README.md in this folder. In short:
 *   - Your project does chip and CPU2 start-up and calls
 *     hf_ble_stm32wb_cpu2_ready() instead of APP_BLE_Init().
 *   - Remove app_ble.c; this file defines SVCCTL_App_Notification(),
 *     SVCCTL_ResumeUserEventFlow() and the hci_* wait hooks.
 *   - Call hf_ble_poll() from the main loop in place of MX_APPE_Process().
 *     It runs the sequencer, and callbacks run only from inside it. */
#include "hal_ble_wrapper.h"

#if HF_ENABLE_BLE && defined(TARGET_STM32WB55)

#include <string.h>

#include "app_common.h"   /* project header; brings in app_conf.h */
#include "ble.h"
#include "tl.h"
#include "hci_tl.h"
#include "shci.h"
#include "stm32_seq.h"
#include "stm32_lpm.h"

#include "hf_ble_stm32wb.h"

#if (CFG_PRIVACY != PRIVACY_DISABLED) || (CFG_BLE_ADDRESS_TYPE != GAP_PUBLIC_ADDR)
#error "This adapter supports only CFG_PRIVACY disabled with a public address."
#endif

/* Update_Type values of aci_gatt_update_char_value_ext(). */
#define UPDATE_NO_NOTIFY   0x00u
#define UPDATE_NOTIFY      0x01u
/* Encryption key size passed by p2p_stm.c; unused without security. */
#define ENC_KEY_SIZE       10u
/* Bit 0 of the Client Characteristic Configuration descriptor. */
#define CCCD_NOTIFY        0x01u
#define SCAN_RSP_SIZE      31u

PLACE_IN_SECTION("MB_MEM1") ALIGN(4) static TL_CmdPacket_t s_cmd_buffer;

static const uint8_t s_ir[CONFIG_DATA_IR_LEN] = CFG_BLE_IR;
static const uint8_t s_er[CONFIG_DATA_ER_LEN] = CFG_BLE_ER;

static const hf_ble_char_t *s_chars;
static size_t s_count;
static uint8_t s_service_uuid[16];
static char s_name[HF_BLE_MAX_NAME_LEN + 1u];
static uint8_t s_address[6];

static uint16_t s_service;
static uint16_t s_handles[HF_BLE_MAX_CHARS]; /* declaration handles */
static bool s_subscribed[HF_BLE_MAX_CHARS];
/* Values set before the database exists. */
static uint8_t s_values[HF_BLE_MAX_CHARS][HF_BLE_MAX_VALUE_LEN];
static uint8_t s_value_len[HF_BLE_MAX_CHARS];

static hf_ble_state_t s_state;
static bool s_cpu2_ready;
static bool s_db_ready;
static uint16_t s_connection;

static hf_ble_connected_cb_t s_on_connected;
static hf_ble_disconnected_cb_t s_on_disconnected;
static hf_ble_write_cb_t s_on_write;
static hf_ble_subscribe_cb_t s_on_subscribe;

/* ---- transport hooks (as in app_ble.c) ---------------------------- */
void hci_notify_asynch_evt(void *p_data)
{
    (void)p_data;
    UTIL_SEQ_SetTask(1u << CFG_TASK_HCI_ASYNCH_EVT_ID, CFG_SCH_PRIO_0);
}

void hci_cmd_resp_release(uint32_t flag)
{
    (void)flag;
    UTIL_SEQ_SetEvt(1u << CFG_IDLEEVT_HCI_CMD_EVT_RSP_ID);
}

void hci_cmd_resp_wait(uint32_t timeout)
{
    (void)timeout;
    UTIL_SEQ_WaitEvt(1u << CFG_IDLEEVT_HCI_CMD_EVT_RSP_ID);
}

static void user_event_rx(void *p_payload)
{
    tHCI_UserEvtRxParam *param = (tHCI_UserEvtRxParam *)p_payload;

    param->status =
        SVCCTL_UserEvtRx((void *)&(param->pckt->evtserial))
                != SVCCTL_UserEvtFlowDisable
            ? HCI_TL_UserEventFlow_Enable
            : HCI_TL_UserEventFlow_Disable;
}

/* Pause every task that may send a command while one is pending. */
static void command_status(HCI_TL_CmdStatus_t status)
{
    const uint32_t tasks = (1u << CFG_LAST_TASK_ID_WITH_HCICMD) - 1u;

    if (status == HCI_TL_CmdBusy) {
        UTIL_SEQ_PauseTask(tasks);
    } else if (status == HCI_TL_CmdAvailable) {
        UTIL_SEQ_ResumeTask(tasks);
    }
}

void SVCCTL_ResumeUserEventFlow(void)
{
    hci_resume_flow();
}

/* ---- stack start-up ----------------------------------------------- */
static bool start_cpu2_ble(void)
{
    SHCI_C2_Ble_Init_Cmd_Packet_t packet = {
        { { 0, 0, 0 } },
        { 0, 0,
          CFG_BLE_NUM_GATT_ATTRIBUTES, CFG_BLE_NUM_GATT_SERVICES,
          CFG_BLE_ATT_VALUE_ARRAY_SIZE, CFG_BLE_NUM_LINK,
          CFG_BLE_DATA_LENGTH_EXTENSION, CFG_BLE_PREPARE_WRITE_LIST_SIZE,
          CFG_BLE_MBLOCK_COUNT, CFG_BLE_MAX_ATT_MTU,
          CFG_BLE_PERIPHERAL_SCA, CFG_BLE_CENTRAL_SCA, CFG_BLE_LS_SOURCE,
          CFG_BLE_MAX_CONN_EVENT_LENGTH, CFG_BLE_HSE_STARTUP_TIME,
          CFG_BLE_VITERBI_MODE, CFG_BLE_OPTIONS, 0,
          CFG_BLE_MAX_COC_INITIATOR_NBR, CFG_BLE_MIN_TX_POWER,
          CFG_BLE_MAX_TX_POWER, CFG_BLE_RX_MODEL_CONFIG,
          CFG_BLE_MAX_ADV_SET_NBR, CFG_BLE_MAX_ADV_DATA_LEN,
          CFG_BLE_TX_PATH_COMPENS, CFG_BLE_RX_PATH_COMPENS,
          CFG_BLE_CORE_VERSION, CFG_BLE_OPTIONS_EXT,
          CFG_BLE_MAX_ADD_EATT_BEARERS }
    };
    HCI_TL_HciInitConf_t transport;

    transport.p_cmdbuffer = (uint8_t *)&s_cmd_buffer;
    transport.StatusNotCallBack = command_status;
    hci_init(user_event_rx, (void *)&transport);

    UTIL_LPM_SetOffMode(1u << CFG_LPM_APP_BLE, UTIL_LPM_DISABLE);
    UTIL_SEQ_RegTask(1u << CFG_TASK_HCI_ASYNCH_EVT_ID, UTIL_SEQ_RFU,
                     hci_user_evt_proc);

    return SHCI_C2_BLE_Init(&packet) == SHCI_Success;
}

static bool start_gap_gatt(void)
{
    uint16_t gap_service, name_char, appearance_char;
    uint8_t name_len = (uint8_t)strlen(s_name);

    if (hci_reset() != BLE_STATUS_SUCCESS
        || aci_hal_write_config_data(CONFIG_DATA_PUBLIC_ADDRESS_OFFSET,
                                     CONFIG_DATA_PUBLIC_ADDRESS_LEN,
                                     s_address) != BLE_STATUS_SUCCESS
        || aci_hal_write_config_data(CONFIG_DATA_IR_OFFSET, CONFIG_DATA_IR_LEN,
                                     (uint8_t *)s_ir) != BLE_STATUS_SUCCESS
        || aci_hal_write_config_data(CONFIG_DATA_ER_OFFSET, CONFIG_DATA_ER_LEN,
                                     (uint8_t *)s_er) != BLE_STATUS_SUCCESS
        || aci_hal_set_tx_power_level(1, CFG_TX_POWER) != BLE_STATUS_SUCCESS
        || aci_gatt_init() != BLE_STATUS_SUCCESS
        || aci_gap_init(GAP_PERIPHERAL_ROLE, CFG_PRIVACY, name_len,
                        &gap_service, &name_char,
                        &appearance_char) != BLE_STATUS_SUCCESS
        || aci_gatt_update_char_value(gap_service, name_char, 0, name_len,
                                      (const uint8_t *)s_name)
               != BLE_STATUS_SUCCESS) {
        return false;
    }

    /* The security settings are the project's (app_conf.h), as in ST's
     * example. The wrapper's characteristics ask for no security. */
    if (aci_gap_set_io_capability(CFG_IO_CAPABILITY) != BLE_STATUS_SUCCESS
        || aci_gap_set_authentication_requirement(
               CFG_BONDING_MODE, CFG_MITM_PROTECTION, CFG_SC_SUPPORT,
               CFG_KEYPRESS_NOTIFICATION_SUPPORT, CFG_ENCRYPTION_KEY_SIZE_MIN,
               CFG_ENCRYPTION_KEY_SIZE_MAX, USE_FIXED_PIN_FOR_PAIRING_FORBIDDEN,
               0, CFG_IDENTITY_ADDRESS) != BLE_STATUS_SUCCESS) {
        return false;
    }
    SVCCTL_Init();
    return true;
}

/* ---- GATT database ------------------------------------------------ */
static uint8_t gatt_properties(uint8_t props)
{
    uint8_t out = CHAR_PROP_NONE;
    if (props & HF_BLE_PROP_READ) {
        out |= CHAR_PROP_READ;
    }
    if (props & HF_BLE_PROP_WRITE) {
        out |= CHAR_PROP_WRITE;
    }
    if (props & HF_BLE_PROP_WRITE_NO_RSP) {
        out |= CHAR_PROP_WRITE_WITHOUT_RESP;
    }
    if (props & HF_BLE_PROP_NOTIFY) {
        out |= CHAR_PROP_NOTIFY;
    }
    return out;
}

static bool update_value(size_t index, uint16_t connection, uint8_t type,
                         const uint8_t *data, size_t len)
{
    return aci_gatt_update_char_value_ext(connection, s_service,
                                          s_handles[index], type,
                                          (uint16_t)len, 0, (uint8_t)len,
                                          data) == BLE_STATUS_SUCCESS;
}

static bool build_database(void)
{
    Service_UUID_t service_uuid;
    /* Service declaration, then declaration + value per characteristic,
     * plus one descriptor for each that can notify. */
    uint8_t records = 1;

    for (size_t i = 0; i < s_count; i++) {
        records += (s_chars[i].properties & HF_BLE_PROP_NOTIFY) ? 3u : 2u;
    }
    memcpy(service_uuid.Service_UUID_128, s_service_uuid, sizeof s_service_uuid);
    if (aci_gatt_add_service(UUID_TYPE_128, &service_uuid, PRIMARY_SERVICE,
                             records, &s_service) != BLE_STATUS_SUCCESS) {
        return false;
    }

    for (size_t i = 0; i < s_count; i++) {
        Char_UUID_t uuid;
        uint8_t events = GATT_DONT_NOTIFY_EVENTS;

        /* Attribute-modified events cover value and CCCD writes. */
        if (s_chars[i].properties
            & (HF_BLE_PROP_WRITE | HF_BLE_PROP_WRITE_NO_RSP
               | HF_BLE_PROP_NOTIFY)) {
            events = GATT_NOTIFY_ATTRIBUTE_WRITE;
        }
        memcpy(uuid.Char_UUID_128, s_chars[i].uuid, sizeof uuid.Char_UUID_128);
        if (aci_gatt_add_char(s_service, UUID_TYPE_128, &uuid,
                              s_chars[i].max_len,
                              gatt_properties(s_chars[i].properties),
                              ATTR_PERMISSION_NONE, events, ENC_KEY_SIZE,
                              CHAR_VALUE_LEN_VARIABLE,
                              &s_handles[i]) != BLE_STATUS_SUCCESS) {
            return false;
        }
        if (s_value_len[i] != 0
            && !update_value(i, GATT_NOTIFY_TO_ALL_CLIENTS, UPDATE_NO_NOTIFY,
                             s_values[i], s_value_len[i])) {
            return false;
        }
    }
    return true;
}

/* ---- advertising -------------------------------------------------- */
/* Advertising data: service UUID (the stack adds flags and TX power).
 * Scan response: name. Both would not fit in one 31-byte packet. */
static bool start_advertising(void)
{
    uint8_t uuids[17];
    uint8_t rsp[SCAN_RSP_SIZE] = { 0 };
    size_t name_len = strlen(s_name);

    uuids[0] = AD_TYPE_128_BIT_SERV_UUID_CMPLT_LIST;
    memcpy(&uuids[1], s_service_uuid, sizeof s_service_uuid);
    rsp[0] = (uint8_t)(name_len + 1u);
    rsp[1] = AD_TYPE_COMPLETE_LOCAL_NAME;
    memcpy(&rsp[2], s_name, name_len);

    return hci_le_set_scan_response_data((uint8_t)(name_len + 2u), rsp)
               == BLE_STATUS_SUCCESS
        && aci_gap_set_discoverable(
               ADV_IND, CFG_FAST_CONN_ADV_INTERVAL_MIN,
               CFG_FAST_CONN_ADV_INTERVAL_MAX, CFG_BLE_ADDRESS_TYPE,
               NO_WHITE_LIST_USE, 0, NULL, (uint8_t)sizeof uuids, uuids, 0, 0)
               == BLE_STATUS_SUCCESS;
}

static void start_stack(void)
{
    bool ok = start_cpu2_ble() && start_gap_gatt();

    s_db_ready = ok && build_database();
    s_state = (s_db_ready && start_advertising()) ? HF_BLE_STATE_ADVERTISING
                                                  : HF_BLE_STATE_FAILED;
}

void hf_ble_stm32wb_cpu2_ready(const uint8_t public_address[6])
{
    if (s_cpu2_ready || public_address == NULL) {
        return;
    }
    memcpy(s_address, public_address, sizeof s_address);
    s_cpu2_ready = true;
    if (s_state == HF_BLE_STATE_STARTING) {
        start_stack();
    }
}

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

    if (s_cpu2_ready) {
        start_stack();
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
    UTIL_SEQ_Run(UTIL_SEQ_DEFAULT);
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
    if (s_db_ready) {
        return update_value(char_index, GATT_NOTIFY_TO_ALL_CLIENTS,
                            UPDATE_NO_NOTIFY, data, len);
    }
    memcpy(s_values[char_index], data, len);
    s_value_len[char_index] = (uint8_t)len;
    return true;
}

bool hf_ble_notify(size_t char_index, const uint8_t *data, size_t len)
{
    /* The one update command both sends and stores the value. */
    return value_args_valid(char_index, HF_BLE_PROP_NOTIFY, data, len)
        && s_state == HF_BLE_STATE_CONNECTED && s_subscribed[char_index]
        && update_value(char_index, s_connection, UPDATE_NOTIFY, data, len);
}

/* ---- events ------------------------------------------------------- */
static void on_connection(uint8_t status, uint16_t handle)
{
    if (status != BLE_STATUS_SUCCESS || s_state != HF_BLE_STATE_ADVERTISING) {
        return;
    }
    s_connection = handle;
    s_state = HF_BLE_STATE_CONNECTED;
    if (s_on_connected != NULL) {
        s_on_connected();
    }
}

static void on_disconnection(uint16_t handle)
{
    if (s_state != HF_BLE_STATE_CONNECTED || handle != s_connection) {
        return;
    }
    memset(s_subscribed, 0, sizeof s_subscribed);
    s_state = start_advertising() ? HF_BLE_STATE_ADVERTISING
                                  : HF_BLE_STATE_FAILED;
    if (s_on_disconnected != NULL) {
        s_on_disconnected();
    }
}

static void on_attribute_modified(const aci_gatt_attribute_modified_event_rp0 *e)
{
    if (!s_db_ready) {
        return;
    }
    for (size_t i = 0; i < s_count; i++) {
        uint8_t props = s_chars[i].properties;

        /* Value attribute: declaration handle + 1. A non-zero Offset would
         * be a long or fragmented write; values here are <= 20 bytes. */
        if (e->Attr_Handle == s_handles[i] + 1u) {
            if ((props & (HF_BLE_PROP_WRITE | HF_BLE_PROP_WRITE_NO_RSP)) != 0
                && e->Offset == 0 && e->Attr_Data_Length != 0
                && e->Attr_Data_Length <= s_chars[i].max_len
                && s_on_write != NULL) {
                s_on_write(i, e->Attr_Data, e->Attr_Data_Length);
            }
            return;
        }
        /* CCCD: declaration handle + 2. */
        if ((props & HF_BLE_PROP_NOTIFY) != 0
            && e->Attr_Handle == s_handles[i] + 2u) {
            if (e->Attr_Data_Length != 0) {
                s_subscribed[i] = (e->Attr_Data[0] & CCCD_NOTIFY) != 0;
                if (s_on_subscribe != NULL) {
                    s_on_subscribe(i, s_subscribed[i]);
                }
            }
            return;
        }
    }
}

SVCCTL_UserEvtFlowStatus_t SVCCTL_App_Notification(void *p_packet)
{
    hci_event_pckt *event =
        (hci_event_pckt *)((hci_uart_pckt *)p_packet)->data;

    switch (event->evt) {
    case HCI_DISCONNECTION_COMPLETE_EVT_CODE: {
        const hci_disconnection_complete_event_rp0 *d =
            (const hci_disconnection_complete_event_rp0 *)event->data;
        on_disconnection(d->Connection_Handle);
        break;
    }

    case HCI_LE_META_EVT_CODE: {
        evt_le_meta_event *meta = (evt_le_meta_event *)event->data;
        if (meta->subevent == HCI_LE_CONNECTION_COMPLETE_SUBEVT_CODE) {
            const hci_le_connection_complete_event_rp0 *c =
                (const hci_le_connection_complete_event_rp0 *)meta->data;
            on_connection(c->Status, c->Connection_Handle);
        }
        break;
    }

    case HCI_VENDOR_SPECIFIC_DEBUG_EVT_CODE: {
        /* No service handler is registered, so GATT events arrive here. */
        evt_blecore_aci *aci = (evt_blecore_aci *)event->data;
        if (aci->ecode == ACI_GATT_ATTRIBUTE_MODIFIED_VSEVT_CODE) {
            on_attribute_modified(
                (const aci_gatt_attribute_modified_event_rp0 *)aci->data);
        }
        break;
    }

    default:
        break;
    }
    return SVCCTL_UserEvtFlowEnable;
}

#ifdef HF_BLE_UNIT_TEST
void hf_ble_test_reset(void)
{
    s_chars = NULL;
    s_count = 0;
    s_state = HF_BLE_STATE_OFF;
    s_cpu2_ready = false;
    s_db_ready = false;
    memset(s_subscribed, 0, sizeof s_subscribed);
    memset(s_value_len, 0, sizeof s_value_len);
    s_on_connected = NULL;
    s_on_disconnected = NULL;
    s_on_write = NULL;
    s_on_subscribe = NULL;
}
#endif

#endif /* HF_ENABLE_BLE && TARGET_STM32WB55 */
