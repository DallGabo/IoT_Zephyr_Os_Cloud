#include <zephyr/kernel.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/posix/netdb.h>
#include <zephyr/net/socket.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/logging/log.h>

#include "mqtt_client_if.h"

LOG_MODULE_REGISTER(mqtt_client_if, LOG_LEVEL_INF);

int mqtt_if_resolve_broker(mqtt_client_if_ctx_t *ctx)
{
    if(ctx == NULL || ctx->host == NULL || ctx->port == 0)
    {
        LOG_ERR("Invalid argument: ctx or host is NULL");
        return -EINVAL;
    }

    /* Port string */
    char port_str[6]; // Max 5 digits + null terminator
    snprintf(port_str, sizeof(port_str), "%u", ctx->port);

    /* Prepare getaddrinfo hints (IPv4, TCP) */
    struct zsock_addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;        /* only IPv4 */
    hints.ai_socktype = SOCK_STREAM;  /* TCP */
    hints.ai_protocol = IPPROTO_TCP;

    struct zsock_addrinfo *result_list = NULL;
    int rc = zsock_getaddrinfo(ctx->host, port_str, &hints, &result_list);
    if (rc != 0)
    {
        LOG_ERR("getaddrinfo failed (%d): %s", rc, zsock_gai_strerror(rc));
        return -EAI_FAIL;
    }

    if (result_list == NULL)
    {
        return -ENOENT;
    }

    /* Copy first result sockaddr into ctx */
    if (result_list->ai_addrlen <= sizeof(ctx->addr))
    {
        memcpy(&ctx->addr, result_list->ai_addr, result_list->ai_addrlen);
        ctx->addr_len = result_list->ai_addrlen;
    }
    else
    {
        zsock_freeaddrinfo(result_list);
        LOG_ERR("Resolved address too large for storage");
        return -EOVERFLOW;
    }

    zsock_freeaddrinfo(result_list);

    /* Optional debug log: print resolved IP:port */
    struct sockaddr_in *sin = (struct sockaddr_in *)&ctx->addr;
    char ipstr[INET_ADDRSTRLEN] = {0};
    if (zsock_inet_ntop(AF_INET, &sin->sin_addr, ipstr, sizeof(ipstr)) != NULL) {
        LOG_INF("Resolved %s to %s:%u", ctx->host, ipstr, ctx->port);
    }

    return 0;
}