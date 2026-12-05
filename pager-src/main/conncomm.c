#include "string.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "sdkconfig.h"

#include "conncomm.h"

#define MAX_RETRY_ATTEMPTS 3

#define WIFI_LOG_TAG "WIFI"
#define MQTT_LOG_TAG "MQTT"

#define SERVER_TOPIC "meowserver"

static EventGroupHandle_t coco_status_event_group;

static esp_mqtt_client_handle_t mqtt_client;
static QueueHandle_t inbox;

void wifi_event_handler(void* args, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    static uint8_t retry_count = 0;
    if (event_base == WIFI_EVENT) {
        switch (event_id) {
            case WIFI_EVENT_STA_START:
                ESP_LOGI(WIFI_LOG_TAG, "Attempting to connect...");
                esp_wifi_connect();
                break;
            case WIFI_EVENT_STA_CONNECTED:
                ESP_LOGI(WIFI_LOG_TAG, "Connection successful");
                retry_count = 0;
                break;
            case WIFI_EVENT_STA_DISCONNECTED:
                if (retry_count++ < MAX_RETRY_ATTEMPTS) {
                    ESP_LOGW(WIFI_LOG_TAG, "Failed to connect, trying again (attempt %d of %d)", retry_count, MAX_RETRY_ATTEMPTS);
                    esp_wifi_connect();
                } else {
                    ESP_LOGE(WIFI_LOG_TAG, "Unable to connect after %d attempts.", MAX_RETRY_ATTEMPTS);
                    xEventGroupSetBits(coco_status_event_group, COCO_WIFI_ERROR_BIT);
                }
                break;
        }
    } else if (event_base == IP_EVENT) {
        switch (event_id) {
            case IP_EVENT_STA_GOT_IP:
                ESP_LOGI(WIFI_LOG_TAG, "IP retrieval successful");
                xEventGroupSetBits(coco_status_event_group, COCO_WIFI_CONNECTED_BIT);
                break;
        }
    }
}

void wifi_init(void)
{
    esp_netif_init();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&init_config);

    esp_event_handler_instance_t wifi_event_instance;
    esp_event_handler_instance_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        &wifi_event_handler,
        NULL,
        &wifi_event_instance
    );

    esp_event_handler_instance_t ip_event_instance;
    esp_event_handler_instance_register(
        IP_EVENT,
        ESP_EVENT_ANY_ID,
        &wifi_event_handler,
        NULL,
        &ip_event_instance
    );

    // Use details from Kconfig
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = CONFIG_WIFI_SSID,
            .password = CONFIG_WIFI_PASSWORD
            // Anything else?
        }
    };
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);

    ESP_LOGI(WIFI_LOG_TAG, "Wi-Fi initialization complete");

    esp_wifi_start();

    EventBits_t wifi_result_bits = xEventGroupWaitBits(
        coco_status_event_group,
        COCO_WIFI_CONNECTED_BIT | COCO_WIFI_ERROR_BIT,
        pdFALSE,
        pdFALSE,
        portMAX_DELAY
    );

    if (wifi_result_bits & COCO_WIFI_CONNECTED_BIT) {
        ESP_LOGI(WIFI_LOG_TAG, "Wi-Fi Ready");
    }
}

char* allocate_str(const char* non_nullterm_str, size_t len)
{
    char* str = malloc(len+1);
    memcpy(str, non_nullterm_str, len);
    str[len] = 0;
    return str;
}

void mqtt_event_handler(void* args, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    switch (event_id) {
        case MQTT_EVENT_CONNECTED:
            esp_mqtt_client_subscribe(mqtt_client, SERVER_TOPIC, 0);
            esp_mqtt_client_subscribe(mqtt_client, "#", 0);
            ESP_LOGI(MQTT_LOG_TAG, "Connected to MQTT Broker @ %s", CONFIG_MQTT_BROKER_URI);
            break;
        case MQTT_EVENT_DISCONNECTED:
            xEventGroupSetBits(coco_status_event_group, COCO_MQTT_ERROR_BIT);
            break;
        case MQTT_EVENT_DATA:
            ESP_LOGI(MQTT_LOG_TAG, "Recieved message: %.*s (topic \"%.*s\")",
                     event->data_len, event->data, event->topic_len, event->topic);

            char* topic = allocate_str(event->topic, event->topic_len);
            char* data = allocate_str(event->data, event->data_len);

            if (strcmp(event->topic, SERVER_TOPIC) == 0) {
                // TODO: Handler for server messages
                //  - Register new users,
                ESP_LOGI(MQTT_LOG_TAG, "Message originated from server.");
            } else {
                struct Message msg = {
                    topic,
                    event->topic_len,
                    data,
                    event->data_len
                };

                if(xQueueSend(inbox, &msg, 0)) {
                    ESP_LOGI(MQTT_LOG_TAG, "Added message to inbox");
                } else {
                    ESP_LOGI(MQTT_LOG_TAG, "Failed to add message to inbox.");
                }
            }

            break;
    }
}

void mqtt_init(void)
{
    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker = {
            .address.uri = CONFIG_MQTT_BROKER_URI
        }
    };

    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(mqtt_client, ESP_EVENT_ANY_ID, &mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
}

void coco_task_start(void* args)
{
    wifi_init();
    mqtt_init();

    while (1) { vTaskDelay(1); }
}

void coco_init()
{
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);
 
    nvs_flash_init();
    esp_event_loop_create_default();

    coco_status_event_group = xEventGroupCreate();
    inbox = xQueueCreate(32, sizeof(struct Message));

    // Run wifi + mqtt init inside a task as it involves blocking.
    xTaskCreate(
        &coco_task_start,
        "ConnComm",
        4096,
        NULL,
        0,
        NULL
    );
}

EventBits_t coco_status()
{
    return xEventGroupGetBits(coco_status_event_group);
}

bool coco_send(char* to, char* msg)
{
    return esp_mqtt_client_publish(mqtt_client, to, msg, 0, 0, 0);
}

bool coco_pop_msg(struct Message* msg)
{
    return xQueueReceive(inbox, msg, 0);

}
