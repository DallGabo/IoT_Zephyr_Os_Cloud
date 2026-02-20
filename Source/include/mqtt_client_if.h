#ifndef MQTT_CLIENT_IF_H
#define MQTT_CLIENT_IF_H
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>

typedef struct {
    const char *host;
    uint16_t port;
    struct sockaddr_storage addr;
    socklen_t addr_len;
} mqtt_client_if_ctx_t;

int mqtt_if_resolve_broker(mqtt_client_if_ctx_t *ctx);

#endif /* MQTT_CLIENT_IF_H */