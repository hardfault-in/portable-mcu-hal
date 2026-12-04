#ifndef FAKE_WB_H
#define FAKE_WB_H
/* Fake of the STM32CubeWB names used by stm/ble/hal_port_ble.c. Values
 * and layouts mirror CubeWB v1.25.0; only what the adapter touches. */
#include <stdint.h>
#include <stddef.h>

#define __FAKE_PACKED __attribute__((packed))
#define PLACE_IN_SECTION(x)
#define ALIGN(n)

/* app_conf.h */
#define PRIVACY_DISABLED 0
#define GAP_PUBLIC_ADDR 0x00
#define CFG_PRIVACY PRIVACY_DISABLED
#define CFG_BLE_ADDRESS_TYPE GAP_PUBLIC_ADDR
#define CFG_IDENTITY_ADDRESS GAP_PUBLIC_ADDR
#define CFG_BLE_IR {0}
#define CFG_BLE_ER {0}
#define CFG_TX_POWER 0x18
#define CFG_IO_CAPABILITY 1
#define CFG_BONDING_MODE 1
#define CFG_MITM_PROTECTION 1
#define CFG_SC_SUPPORT 1
#define CFG_KEYPRESS_NOTIFICATION_SUPPORT 0
#define CFG_ENCRYPTION_KEY_SIZE_MIN 8
#define CFG_ENCRYPTION_KEY_SIZE_MAX 16
#define CFG_FAST_CONN_ADV_INTERVAL_MIN 0x80
#define CFG_FAST_CONN_ADV_INTERVAL_MAX 0xa0
#define CFG_TASK_HCI_ASYNCH_EVT_ID 2
#define CFG_LAST_TASK_ID_WITH_HCICMD 6
#define CFG_SCH_PRIO_0 0
#define CFG_IDLEEVT_HCI_CMD_EVT_RSP_ID 0
#define CFG_LPM_APP_BLE 0
#define CFG_BLE_NUM_GATT_ATTRIBUTES 68
#define CFG_BLE_NUM_GATT_SERVICES 8
#define CFG_BLE_ATT_VALUE_ARRAY_SIZE 1344
#define CFG_BLE_NUM_LINK 2
#define CFG_BLE_DATA_LENGTH_EXTENSION 1
#define CFG_BLE_PREPARE_WRITE_LIST_SIZE 5
#define CFG_BLE_MBLOCK_COUNT 8
#define CFG_BLE_MAX_ATT_MTU 156
#define CFG_BLE_PERIPHERAL_SCA 500
#define CFG_BLE_CENTRAL_SCA 0
#define CFG_BLE_LS_SOURCE 0
#define CFG_BLE_MAX_CONN_EVENT_LENGTH 0xFFFFFFFFu
#define CFG_BLE_HSE_STARTUP_TIME 0x148
#define CFG_BLE_VITERBI_MODE 1
#define CFG_BLE_OPTIONS 0
#define CFG_BLE_MAX_COC_INITIATOR_NBR 32
#define CFG_BLE_MIN_TX_POWER 0
#define CFG_BLE_MAX_TX_POWER 0
#define CFG_BLE_RX_MODEL_CONFIG 0
#define CFG_BLE_MAX_ADV_SET_NBR 8
#define CFG_BLE_MAX_ADV_DATA_LEN 207
#define CFG_BLE_TX_PATH_COMPENS 0
#define CFG_BLE_RX_PATH_COMPENS 0
#define CFG_BLE_CORE_VERSION 12
#define CFG_BLE_OPTIONS_EXT 0
#define CFG_BLE_MAX_ADD_EATT_BEARERS 0

/* BLE definitions */
#define BLE_STATUS_SUCCESS 0x00
#define FAKE_ERROR 0x01
#define GAP_PERIPHERAL_ROLE 0x01
#define CHAR_PROP_NONE 0x00
#define CHAR_PROP_READ 0x02
#define CHAR_PROP_WRITE_WITHOUT_RESP 0x04
#define CHAR_PROP_WRITE 0x08
#define CHAR_PROP_NOTIFY 0x10
#define ATTR_PERMISSION_NONE 0x00
#define UUID_TYPE_128 0x02
#define PRIMARY_SERVICE 0x01
#define GATT_DONT_NOTIFY_EVENTS 0x00
#define GATT_NOTIFY_ATTRIBUTE_WRITE 0x01
#define CHAR_VALUE_LEN_VARIABLE 0x01
#define GATT_NOTIFY_TO_ALL_CLIENTS 0x0FFF
#define ADV_IND 0
#define NO_WHITE_LIST_USE 0
#define USE_FIXED_PIN_FOR_PAIRING_FORBIDDEN 1
#define CONFIG_DATA_PUBLIC_ADDRESS_OFFSET 0x00
#define CONFIG_DATA_PUBLIC_ADDRESS_LEN 6
#define CONFIG_DATA_ER_OFFSET 0x08
#define CONFIG_DATA_IR_OFFSET 0x18
#define CONFIG_DATA_ER_LEN 16
#define CONFIG_DATA_IR_LEN 16
#define AD_TYPE_128_BIT_SERV_UUID_CMPLT_LIST 0x07
#define AD_TYPE_COMPLETE_LOCAL_NAME 0x09
#define HCI_DISCONNECTION_COMPLETE_EVT_CODE 0x05
#define HCI_LE_META_EVT_CODE 0x3E
#define HCI_VENDOR_SPECIFIC_DEBUG_EVT_CODE 0xFF
#define HCI_LE_CONNECTION_COMPLETE_SUBEVT_CODE 0x01
#define ACI_GATT_ATTRIBUTE_MODIFIED_VSEVT_CODE 0x0C01

typedef uint8_t tBleStatus;
typedef union { uint16_t Service_UUID_16; uint8_t Service_UUID_128[16]; } Service_UUID_t;
typedef union { uint16_t Char_UUID_16; uint8_t Char_UUID_128[16]; } Char_UUID_t;

typedef struct __FAKE_PACKED { uint8_t type; uint8_t data[1]; } hci_uart_pckt;
typedef struct __FAKE_PACKED { uint8_t evt; uint8_t plen; uint8_t data[1]; } hci_event_pckt;
typedef struct __FAKE_PACKED { uint8_t subevent; uint8_t data[1]; } evt_le_meta_event;
typedef struct __FAKE_PACKED { uint16_t ecode; uint8_t data[1]; } evt_blecore_aci;
typedef struct __FAKE_PACKED {
    uint8_t Status; uint16_t Connection_Handle; uint8_t Reason;
} hci_disconnection_complete_event_rp0;
typedef struct __FAKE_PACKED {
    uint8_t Status; uint16_t Connection_Handle;
} hci_le_connection_complete_event_rp0;
typedef struct __FAKE_PACKED {
    uint16_t Connection_Handle; uint16_t Attr_Handle; uint16_t Offset;
    uint16_t Attr_Data_Length; uint8_t Attr_Data[32];
} aci_gatt_attribute_modified_event_rp0;

typedef enum { SVCCTL_UserEvtFlowDisable, SVCCTL_UserEvtFlowEnable } SVCCTL_UserEvtFlowStatus_t;
SVCCTL_UserEvtFlowStatus_t SVCCTL_App_Notification(void *p_packet);
SVCCTL_UserEvtFlowStatus_t SVCCTL_UserEvtRx(void *p_packet);
void SVCCTL_ResumeUserEventFlow(void);
void SVCCTL_Init(void);

/* transport */
typedef struct { uint8_t bytes[64]; } TL_CmdPacket_t;
typedef struct { uint32_t header; uint8_t evtserial[64]; } TL_EvtPacket_t;
typedef enum { HCI_TL_UserEventFlow_Disable, HCI_TL_UserEventFlow_Enable } HCI_TL_UserEventFlowStatus_t;
typedef enum { HCI_TL_CmdBusy, HCI_TL_CmdAvailable } HCI_TL_CmdStatus_t;
typedef struct { HCI_TL_UserEventFlowStatus_t status; TL_EvtPacket_t *pckt; } tHCI_UserEvtRxParam;
typedef struct {
    uint8_t *p_cmdbuffer;
    void (*StatusNotCallBack)(HCI_TL_CmdStatus_t status);
} HCI_TL_HciInitConf_t;
void hci_init(void (*user_evt_rx)(void *payload), void *conf);
void hci_user_evt_proc(void);
void hci_resume_flow(void);
void hci_notify_asynch_evt(void *p_data);
void hci_cmd_resp_release(uint32_t flag);
void hci_cmd_resp_wait(uint32_t timeout);

/* system channel */
typedef enum { SHCI_Success, SHCI_Fail } SHCI_CmdStatus_t;
typedef struct { uint32_t header[3]; } SHCI_Header_t;
typedef struct { uint32_t Param[32]; } SHCI_C2_Ble_Init_Cmd_Param_t;
typedef struct {
    SHCI_Header_t Header;
    SHCI_C2_Ble_Init_Cmd_Param_t Param;
} SHCI_C2_Ble_Init_Cmd_Packet_t;
SHCI_CmdStatus_t SHCI_C2_BLE_Init(SHCI_C2_Ble_Init_Cmd_Packet_t *packet);

/* sequencer and low power */
#define UTIL_SEQ_RFU 0
#define UTIL_SEQ_DEFAULT 0xFFFFFFFFu
#define UTIL_LPM_DISABLE 1
void UTIL_SEQ_RegTask(uint32_t task_bm, uint32_t flags, void (*task)(void));
void UTIL_SEQ_Run(uint32_t mask);
void UTIL_SEQ_SetTask(uint32_t task_bm, uint32_t prio);
void UTIL_SEQ_PauseTask(uint32_t task_bm);
void UTIL_SEQ_ResumeTask(uint32_t task_bm);
void UTIL_SEQ_SetEvt(uint32_t evt_bm);
void UTIL_SEQ_WaitEvt(uint32_t evt_bm);
void UTIL_LPM_SetOffMode(uint32_t id_bm, int state);

/* commands */
tBleStatus hci_reset(void);
tBleStatus hci_le_set_scan_response_data(uint8_t len, const uint8_t *data);
tBleStatus aci_hal_write_config_data(uint8_t offset, uint8_t len, const uint8_t *value);
tBleStatus aci_hal_set_tx_power_level(uint8_t high_power, uint8_t level);
tBleStatus aci_gatt_init(void);
tBleStatus aci_gap_init(uint8_t role, uint8_t privacy, uint8_t name_len,
                        uint16_t *service, uint16_t *name_char, uint16_t *appearance_char);
tBleStatus aci_gap_set_io_capability(uint8_t io);
tBleStatus aci_gap_set_authentication_requirement(uint8_t bonding, uint8_t mitm, uint8_t sc,
    uint8_t keypress, uint8_t key_min, uint8_t key_max, uint8_t fixed_pin, uint32_t pin,
    uint8_t identity);
tBleStatus aci_gap_set_discoverable(uint8_t type, uint16_t min, uint16_t max, uint8_t addr_type,
    uint8_t filter, uint8_t name_len, const uint8_t *name, uint8_t uuid_len,
    const uint8_t *uuids, uint16_t conn_min, uint16_t conn_max);
tBleStatus aci_gatt_add_service(uint8_t uuid_type, const Service_UUID_t *uuid, uint8_t type,
                                uint8_t max_records, uint16_t *handle);
tBleStatus aci_gatt_add_char(uint16_t service, uint8_t uuid_type, const Char_UUID_t *uuid,
    uint16_t len, uint8_t props, uint8_t security, uint8_t events, uint8_t key_size,
    uint8_t variable, uint16_t *handle);
tBleStatus aci_gatt_update_char_value(uint16_t service, uint16_t handle, uint8_t offset,
                                      uint8_t len, const uint8_t *value);
tBleStatus aci_gatt_update_char_value_ext(uint16_t conn, uint16_t service, uint16_t handle,
    uint8_t update_type, uint16_t char_len, uint16_t offset, uint8_t len, const uint8_t *value);
#endif
