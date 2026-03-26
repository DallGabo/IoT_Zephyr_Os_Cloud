#ifndef MQTT_THREAD_H
#define MQTT_THREAD_H

int mqtt_thread_start(void);
typedef enum
{
    MQTT_THREAD_STATE_INIT,
    MQTT_THREAD_WAIT_WIFI,
    MQTT_THREAD_RESOLVE,
    MQTT_THREAD_CONNECT,
    MQTT_THREAD_STATE_ONLINE,
    MQTT_THREAD_STATE_BACKOFF
} mqtt_thread_state_t;

#endif /* MQTT_THREAD_H */