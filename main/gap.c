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

#define TAG "GAP"

static int gap_event(struct ble_gap_event *event, void *arg);

void start_advertising(void) {
    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    int rc;

    memset(&fields, 0, sizeof(fields));

    /* Nastaveni priznaku pro advertising:
        BLE obecny discoverable rezim
        BLE only
     */
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;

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
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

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

static int gap_event(struct ble_gap_event *event, void *arg) {
    int rc = 0;
    struct ble_gap_conn_desc desc;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                ble_gap_security_initiate(event->connect.conn_handle); //Zahajit parovani/sifrovani po pripojeni
                ESP_LOGI(TAG, "Connection established; handle=%d", event->connect.conn_handle);
            } else {
                ESP_LOGE(TAG, "Connection failed; status=%d", event->connect.status);
                start_advertising(); // Obnovit advertising po neuspesnem pripojeni
            }
            if(event->connect.status == 0) {
                rc = ble_gap_conn_find(event->connect.conn_handle, &desc);
                if (rc != 0) {
                    ESP_LOGE(TAG, "Failed to find connection handle; rc=%d", rc);
                    return rc;
                }
            }
            return rc;

        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "Disconnected; reason=%d", event->disconnect.reason);
            reset_rssi_subscription(); // Resetovat stav notifikace RSSI
            start_advertising(); // Obnovit advertising po odpojeni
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
            ESP_LOGI(TAG, "Encryption change; conn_handle=%d, status=%d, encrypted=%d",
                     event->enc_change.conn_handle,
                     event->enc_change.status,
                     is_connection_encrypted(event->enc_change.conn_handle));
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

        default:
            ESP_LOGI(TAG, "Unhandled GAP event: %d", event->type);
            break;
    }
    return 0;
}