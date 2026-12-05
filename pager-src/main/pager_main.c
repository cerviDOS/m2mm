#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "conncomm.h"

#define MAIN_LOG_TAG "MAIN"

void app_main(void)
{
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);

    coco_init();

    struct Message inbound_msg;
    while(1) {

        EventBits_t status = coco_status();

        ESP_LOGI(MAIN_LOG_TAG, "Status: %d", status);

        while (coco_pop_msg(&inbound_msg)) {
            ESP_LOGI(MAIN_LOG_TAG, "%.*s", inbound_msg.data_len, inbound_msg.data);
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
