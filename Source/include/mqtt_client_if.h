#ifndef MQTT_CLIENT_IF_H
#define MQTT_CLIENT_IF_H
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/mqtt.h>


typedef struct {
    const char *host;
    uint16_t port;
    struct sockaddr_storage addr;
    socklen_t addr_len;
    struct mqtt_client client;
    uint8_t rx_buf[256];
    uint8_t tx_buf[256];
    bool is_connected; // Set by CONNACK event
    bool is_disconnected; // Set by DISCONNECT event
    const char *user_name;
    const char *password;
} mqtt_client_if_ctx_t;

int mqtt_if_resolve_broker(mqtt_client_if_ctx_t *ctx);
int mqtt_if_init(mqtt_client_if_ctx_t *ctx, const char *client_id);
int mqtt_if_connect(mqtt_client_if_ctx_t *ctx);
int mqtt_if_disconnect(mqtt_client_if_ctx_t *ctx);
int mqtt_if_publish(mqtt_client_if_ctx_t *ctx, const char *topic, const void *payload, size_t payload_len);
int mqtt_if_get_sock(const mqtt_client_if_ctx_t *ctx);

#endif /* MQTT_CLIENT_IF_H */