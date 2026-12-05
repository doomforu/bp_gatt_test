#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "services/gap/ble_svc_gap.h"
#include "gatt.h"
#include "gap.h"
#include "esp_random.h"
#include "ctrl.h"

#define TAG "GAP"

typedef enum{
    ADV_MODE_OFF,
    ADV_MODE_UNDIRECTED,
    ADV_MODE_FILTERED,
} adv_mode_t;

static int gap_event(struct ble_gap_event *event, void *arg);
static char *ble_addr_to_str(const ble_addr_t *addr, char *buf);
static adv_mode_t adv_sel_mode(ble_addr_t *target_addr, int *num_peers);
static void start_advertising(adv_mode_t mode, const ble_addr_t *target_addr, int num_peers);

static bool pairing_enabled = false;
static uint16_t cur_conn_handle = BLE_HS_CONN_HANDLE_NONE;

void gap_set_pairing(bool val)
{
    pairing_enabled = val;
    adv_status_update();
}

void adv_status_update() {
    int num_peers = 0;
    ble_addr_t target_addr[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    if(ble_gap_adv_active()) {
        ble_gap_adv_stop();
        ESP_LOGI(TAG, "Advertising stopped");
    }

    adv_mode_t mode = adv_sel_mode(target_addr, &num_peers);
    if(mode != ADV_MODE_OFF) {
        start_advertising(mode, target_addr, num_peers);
    }
    if(mode == ADV_MODE_OFF) {
        ESP_LOGI(TAG, "No advertising started");
        return;
    }
    ESP_LOGI(TAG, "Advertising started in mode: %s", mode == ADV_MODE_UNDIRECTED ? "UNDIRECTED" : "FILTERED");
    return;
}

static adv_mode_t adv_sel_mode(ble_addr_t *target_addr, int *num_peers) {
    int rc = 0;
    if(cur_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGI(TAG, "Connection active, advertising will not be started");
        return ADV_MODE_OFF;
    }
    rc = ble_store_util_bonded_peers(target_addr, num_peers, MYNEWT_VAL(BLE_STORE_MAX_BONDS));
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to retrieve bonded peers; rc=%d", rc);
        return ADV_MODE_OFF;
    }
    if (pairing_enabled || *num_peers == 0) {
        ESP_LOGI(TAG, "Undirected advertising; %s", pairing_enabled ? "pairing enabled" : "no bonds");
        return ADV_MODE_UNDIRECTED;
       
    } else {
        ESP_LOGI(TAG, "Bonded peers exist, advertising will be filtered");
        return ADV_MODE_FILTERED;
    }
}

static void start_advertising(adv_mode_t mode, const ble_addr_t *target_addr, int num_peers) {
    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    int rc;
    

    memset(&fields, 0, sizeof(fields));

    /* Nastaveni priznaku pro advertising:
        BLE obecny discoverable rezim
        BLE only
     */
    fields.flags = BLE_HS_ADV_F_BREDR_UNSUP;
    if(mode == ADV_MODE_UNDIRECTED) {
        fields.flags |= BLE_HS_ADV_F_DISC_GEN;
    }

    // Nastaveni jmena pro advertising a uvedeni tx power level do advertising dat.
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.name = (uint8_t *)"BP_GATT_Server";
    fields.name_len = strlen((char *)fields.name);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "Error setting advertisement data; rc=%d", rc);
        return;
    }

    //Zapnuti advertisingu
    memset(&adv_params, 0, sizeof(adv_params));

    switch(mode){
        case ADV_MODE_UNDIRECTED:
            adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
            adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
            break;
        case ADV_MODE_FILTERED:
            rc = ble_gap_wl_set(target_addr, (uint8_t)num_peers);
            if (rc != 0) {
                ESP_LOGE(TAG, "Error setting whitelist; rc=%d", rc);
                return;
            }
            adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
            adv_params.filter_policy = BLE_HCI_ADV_FILT_BOTH;
            adv_params.disc_mode = BLE_GAP_DISC_MODE_NON;
            break;
        default:
            ESP_LOGE(TAG, "Invalid advertising mode");
            return;
    }

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                           &adv_params, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "Error enabling advertisement; rc=%d", rc);
        return;
    }
}

bool is_connection_encrypted(uint16_t conn_handle) {
    struct ble_gap_conn_desc desc;
    int rc = ble_gap_conn_find(conn_handle, &desc);
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to find connection; rc=%d", rc);
        return false;
    }
    return desc.sec_state.encrypted;
}

int gap_init(void) {
    int rc = 0;
    ble_svc_gap_init();
    
    rc = ble_svc_gap_device_name_set("BP_GATT_Server");
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to set device name; rc=%d", rc);
        return rc;
    }
 
    return rc;
}

static char *ble_addr_to_str(const ble_addr_t *addr, char *buf)
{
    snprintf(buf, BLE_ADDR_STR_LEN, "%02X:%02X:%02X:%02X:%02X:%02X",
             addr->val[5], addr->val[4], addr->val[3],
             addr->val[2], addr->val[1], addr->val[0]);
    return buf;
}

void list_saved_bonds(void) {
    int rc = 0;
    int num_peers = 0;
    ble_addr_t peer_id_addrs[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    rc = ble_store_util_bonded_peers(peer_id_addrs, &num_peers, MYNEWT_VAL(BLE_STORE_MAX_BONDS));
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to retrieve bonded peers; rc=%d", rc);
        return;
    }

    ESP_LOGI(TAG, "Number of bonded peers: %d", num_peers);
    for (int i = 0; i < num_peers; i++) {
        char addr_str[BLE_ADDR_STR_LEN];
        ESP_LOGI(TAG, "Bonded peer %d: %s", i + 1, ble_addr_to_str(&peer_id_addrs[i], addr_str));
    }

    
}

static int gap_event(struct ble_gap_event *event, void *arg) {
    int rc = 0;
    struct ble_gap_conn_desc desc;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                cur_conn_handle = event->connect.conn_handle;
                ble_gap_security_initiate(event->connect.conn_handle); //Zahajit parovani/sifrovani po pripojeni
                ESP_LOGI(TAG, "Connection established; handle=%d", event->connect.conn_handle);           
            } else {
                ESP_LOGE(TAG, "Connection failed; status=%d", event->connect.status);
                ctrl_post(CTRL_EVT_ADV_UPDATE); // Obnovit advertising po neuspesnem pripojeni
            }
            if(event->connect.status == 0) {
                rc = ble_gap_conn_find(event->connect.conn_handle, &desc);
                if (rc != 0) {
                    ESP_LOGE(TAG, "Failed to find connection handle; rc=%d", rc);
                    return rc;
                }
                char addr_str[BLE_ADDR_STR_LEN];
                ESP_LOGI(TAG, "Our address: %s", ble_addr_to_str(&desc.our_id_addr, addr_str));
            }
            return rc;       

        case BLE_GAP_EVENT_DISCONNECT:
            cur_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            ESP_LOGI(TAG, "Disconnected; reason=%d", event->disconnect.reason);
            reset_rssi_subscription(); // Resetovat stav notifikace RSSI
            ctrl_post(CTRL_EVT_ADV_UPDATE); // Obnovit advertising po odpojeni
            return rc;

        case BLE_GAP_EVENT_SUBSCRIBE:
            ESP_LOGI(TAG, "Subscribe event; conn_handle=%d, attr_handle=%d, reason=%d, prev_notify=%d, cur_notify=%d, prev_indicate=%d, cur_indicate=%d",
                     event->subscribe.conn_handle,
                     event->subscribe.attr_handle,
                     event->subscribe.reason,
                     event->subscribe.prev_notify,
                     event->subscribe.cur_notify,
                     event->subscribe.prev_indicate,
                     event->subscribe.cur_indicate);
            gatt_subscribe_cb(event); // Zpracovat subscribe udalost
            return rc;

        case BLE_GAP_EVENT_ENC_CHANGE:
            if(event->enc_change.status == 0) {
                ESP_LOGI(TAG, "Encryption change; conn_handle=%d, encrypted=%d",
                         event->enc_change.conn_handle,
                         is_connection_encrypted(event->enc_change.conn_handle));
            } else {
                ESP_LOGE(TAG, "Encryption change failed, incorrect client bond; conn_handle=%d, status=%d",
                         event->enc_change.conn_handle,
                         event->enc_change.status);
            }
            return rc;

        case BLE_GAP_EVENT_REPEAT_PAIRING: //Pri opakovanem parovani smazat stary bond
                rc = ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
                if (rc != 0) {
                    ESP_LOGE(TAG, "Failed to find connection for repeat pairing; rc=%d", rc);
                    return rc;
                }
                ble_store_util_delete_peer(&desc.peer_id_addr);
                ESP_LOGI(TAG, "Re-pairing: deleted existing bond for peer; conn_handle=%d", event->repeat_pairing.conn_handle);
                return BLE_GAP_REPEAT_PAIRING_RETRY;

        case BLE_GAP_EVENT_CONN_UPDATE:
            ESP_LOGI(TAG, "Connection update; conn_handle=%d, status=%d",
                     event->conn_update.conn_handle,
                     event->conn_update.status);
            return rc;

        case BLE_GAP_EVENT_PASSKEY_ACTION: //Vygenerovat a zobrazit passkey
            if(!pairing_enabled) {
                ESP_LOGW(TAG, "Passkey action received while pairing is disabled; conn_handle=%d", event->passkey.conn_handle);
                return rc;
            }
            if(event->passkey.params.action == BLE_SM_IOACT_DISP) {
                struct ble_sm_io pk = {0};
                pk.action = event->passkey.params.action;
                pk.passkey = 100000 + esp_random() % 900000;
                ESP_LOGI(TAG, "Passkey display: %06" PRIu32, pk.passkey);
                rc = ble_sm_inject_io(event->passkey.conn_handle, &pk);
                if (rc != 0) {
                    ESP_LOGE(TAG, "Failed to inject sm io; rc=%d", rc);
                    return rc;
                }
            }
            return rc;

        case BLE_GAP_EVENT_NOTIFY_TX:
            ESP_LOGI(TAG, "Notification transmitted; conn_handle=%d, attr_handle=%d, status=%d",
                     event->notify_tx.conn_handle,
                     event->notify_tx.attr_handle,
                     event->notify_tx.status);
            return rc;

        case BLE_GAP_EVENT_PARING_COMPLETE:
            if (event->pairing_complete.status == 0) {
                ESP_LOGI(TAG, "Pairing complete; conn_handle=%d, encrypted=%d",
                         event->pairing_complete.conn_handle,
                         is_connection_encrypted(event->pairing_complete.conn_handle));
                         ctrl_post(CTRL_EVT_PAIRING_DONE); // Odeslat udalost o uspesnem parovani
            } else {
                ESP_LOGE(TAG, "Pairing failed; conn_handle=%d, status=%d",
                         event->pairing_complete.conn_handle,
                         event->pairing_complete.status);
            }
            return rc;

        case BLE_GAP_EVENT_LINK_ESTAB:
            ESP_LOGI(TAG, "Link established; conn_handle=%d, status=%d",
                     event->link_estab.conn_handle,
                     event->link_estab.status);
            return rc;

        case BLE_GAP_EVENT_CONN_UPDATE_REQ:
            ESP_LOGI(TAG, "Connection update request; conn_handle=%d",
                     event->conn_update_req.conn_handle);
            return rc;    

        case BLE_GAP_EVENT_DATA_LEN_CHG:
            ESP_LOGI(TAG, "Data length change; conn_handle=%d, max_tx_octets=%d, max_tx_time=%d, max_rx_octets=%d, max_rx_time=%d",
                     event->data_len_chg.conn_handle,
                     event->data_len_chg.max_tx_octets,
                     event->data_len_chg.max_tx_time,
                     event->data_len_chg.max_rx_octets,
                     event->data_len_chg.max_rx_time);
            return rc;

        default:
            ESP_LOGI(TAG, "Unhandled GAP event: %d", event->type);
            break;
    }
    return 0;
}