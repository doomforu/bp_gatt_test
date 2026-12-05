#include <stdio.h>
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nvs_flash.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port_freertos.h"
#include "gatt.h"
#include "gap.h"
#include "ctrl.h"
#include "button.h"


#define TAG "BP_GATT_Server"

static void on_stack_sync(void);
static void ble_hs_cfg_init(void);
static void on_stack_reset(int reason);
void ble_store_config_init(void);

void ble_host_task(void *param)
{
    ESP_LOGI(TAG, "BLE Host Task Started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}
static void on_stack_sync(void) {
    list_saved_bonds(); // Vypis ulozenych bondu pri startu
    ctrl_post(CTRL_EVT_ADV_UPDATE); // Odeslat zpravu do fronty pro aktualizaci advertisingu
}
static void on_stack_reset(int reason) {
    ESP_LOGI(TAG, "NimBLE stack reset, reset reason: %d", reason);
}

static void rssi_notify_task(void *arg) {
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000)); // Odeslat notifikaci kazdou sekundu
        send_rssi_notification(); // Odeslat notifikaci pro pripojene spojeni
    }
}

static void ble_hs_cfg_init(void) {
    ble_hs_cfg.reset_cb = on_stack_reset;
    ble_hs_cfg.sync_cb = on_stack_sync;

    // Nastaveni BLE Security Manager konfigurace
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;  
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1; 
    ble_hs_cfg.sm_sc = 1;   
    ble_hs_cfg.sm_our_key_dist   = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_hs_cfg.store_status_cb = ble_store_util_status_rr; //Zakladni rotace bondu pro testovani a demonstraci

    ble_store_config_init();
}

void app_main(void)
{
    int rc = 0;
    esp_err_t ret = nvs_flash_init();
    //Zakladni kroky inicializace NVS a NimBLE stacku
    if(ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    //inicializace front
    ctrl_init(); 
    button_init();

    ret= nimble_port_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize NimBLE stack: %d", ret);
        return;
    }
    rc = gap_init();
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to initialize GAP: %d", rc);
        return;
    }

    rc = gatt_svr_init();
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to initialize GATT server: %d", rc);
        return;
    }

    ble_hs_cfg_init();

    nimble_port_freertos_init(ble_host_task);
    rc = xTaskCreate(rssi_notify_task, "rssi_notify", 2048, NULL, 10, NULL); // Spustit task pro odesilani RSSI notifikaci
    if (rc != pdPASS) {
        ESP_LOGE(TAG, "Failed to create RSSI notify task");
        return;
    }

    return;
}
