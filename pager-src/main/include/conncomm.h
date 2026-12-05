#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define COCO_WIFI_CONNECTED_BIT 0x1
#define COCO_WIFI_ERROR_BIT 0x2
#define COCO_MQTT_ERROR_BIT 0x3

// TODO: Change to fixed sized arrays if heap allocation causes trouble
struct Message {
    char* sender;
    int sender_len;
    char* data;
    int data_len;
};

void coco_init();

EventBits_t coco_status();

bool coco_send(char* to, char* msg);
bool coco_pop_msg(struct Message*);

