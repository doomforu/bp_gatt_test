#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "ctrl.h"
#include "gap.h"

#define TAG "CTRL"
#define CTRL_QUEUE_LEN 8
#define PAIR_WINDOW_MS 60000

static QueueHandle_t ctrl_queue;
static TimerHandle_t pair_timer;

bool ctrl_post(ctrl_msg_type_t type)
{
    ctrl_msg_t m = { .type = type};
    if (ctrl_queue == NULL) {
        ESP_LOGE(TAG, "queue not initialized, msg %d dropped", type);
        return false;
    }
    if (xQueueSend(ctrl_queue, &m, 0) != pdTRUE) {
        ESP_LOGW(TAG, "queue full, msg %d dropped", type);
        return false;
    }
    return true;
}

static void pair_timer_cb(TimerHandle_t t) // bezi v timer service tasku
{//parametr nepouzity u jedineho timeru, ale FreeRTOS jej vyzaduje
    ctrl_post(CTRL_EVT_PAIR_TIMEOUT); // zadna logika, jen zprava
}

static void ctrl_task(void *arg)
{
    ctrl_msg_t m;
    for (;;) {
        if (xQueueReceive(ctrl_queue, &m, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        switch (m.type) {
        case CTRL_EVT_PAIR_REQUEST:
            xTimerStart(pair_timer, 0); // znovu stisk = prodlouzeni okna
            gap_set_pairing(true);
            ESP_LOGI(TAG, "Pairing enabled for %d s", PAIR_WINDOW_MS / 1000);
            break;

        case CTRL_EVT_PAIR_TIMEOUT:
        case CTRL_EVT_PAIRING_DONE:
            xTimerStop(pair_timer, 0);
            gap_set_pairing(false);
            ESP_LOGI(TAG, "Pairing disabled (%s)",
                     m.type == CTRL_EVT_PAIR_TIMEOUT ? "timeout" : "paired");
            break;

        case CTRL_EVT_ADV_UPDATE:
            adv_status_update();
            break;
        }
    }
}

void ctrl_init(void)
{
    ctrl_queue = xQueueCreate(CTRL_QUEUE_LEN, sizeof(ctrl_msg_t));
    pair_timer = xTimerCreate("pair", pdMS_TO_TICKS(PAIR_WINDOW_MS),
                              pdFALSE, NULL, pair_timer_cb);
    if (ctrl_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create ctrl queue");
        return;
    }
    if (pair_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create pair timer");
        return;
    }
    int rc = xTaskCreate(ctrl_task, "ctrl", 4096, NULL, 5, NULL);
    if (rc != pdPASS) {
        ESP_LOGE(TAG, "Failed to create ctrl task; rc=%d", rc);
    }
    else {
        ESP_LOGI(TAG, "Control task and queue initialized");
    }
}