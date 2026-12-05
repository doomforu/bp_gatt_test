#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "ctrl.h"
#include "button.h"

#define TAG            "BTN"
#define BTN_GPIO       GPIO_NUM_0 // tlacitko BOOT, aktivni v nule
#define DEBOUNCE_MS    30
#define LONG_PRESS_MS  3000

static QueueHandle_t btn_queue;

static void IRAM_ATTR btn_isr_handler(void *arg)
{//dle generic_gpio example
    int level = gpio_get_level(BTN_GPIO);
    xQueueSendFromISR(btn_queue, &level, NULL);
}

static bool btn_pressed(void)
{
    return gpio_get_level(BTN_GPIO) == 0;
}

//task zvlast pro zpracovani stisku tlacitka, aby se neblokoval hlavni task
static void button_task(void *arg) 
{
    int level;
    for (;;) {
        // 1) cekat na hranu stisku 
        xQueueReceive(btn_queue, &level, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));
        if (!btn_pressed()) {
            continue;    
        }
        xQueueReset(btn_queue);

        // 2) cekat na uvolneni nejvyse LONG_PRESS_MS (timeout fronty = casovac stisku)
        TickType_t start = xTaskGetTickCount();
        bool long_press = true;
        for (;;) {
            TickType_t elapsed = xTaskGetTickCount() - start;
            if (elapsed >= pdMS_TO_TICKS(LONG_PRESS_MS)) {
                break; // drzeno dost dlouho
            }
            if (xQueueReceive(btn_queue, &level,
                              pdMS_TO_TICKS(LONG_PRESS_MS) - elapsed) == pdTRUE) {
                vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));
                if (!btn_pressed()) {
                    long_press = false; // pusteno driv
                    break;
                }
            }
        }

        // 3) vyhodnoceni
        if (long_press) {
            ESP_LOGI(TAG, "Long press -> pairing request");
            ctrl_post(CTRL_EVT_PAIR_REQUEST);
            while (btn_pressed()) {  // neopakovat, dokud se nepusti
                vTaskDelay(pdMS_TO_TICKS(50));
            }
        }
        xQueueReset(btn_queue);
    }
}

void button_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BTN_GPIO,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .intr_type    = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    btn_queue = xQueueCreate(10, sizeof(int));
    if (btn_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create button queue");
        return;
    }
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BTN_GPIO, btn_isr_handler, NULL));
    int rc = xTaskCreate(button_task, "button", 2048, NULL, 5, NULL);
    if (rc != pdPASS) {
        ESP_LOGE(TAG, "Failed to create button task; rc=%d", rc);
    } 
    else {
        ESP_LOGI(TAG, "Button task and queue initialized");
    }
}