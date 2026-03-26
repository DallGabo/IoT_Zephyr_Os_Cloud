#include <zephyr/kernel.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/posix/netdb.h>
#include <zephyr/net/socket.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/logging/log.h>

#include "mqtt_client_if.h"

LOG_MODULE_REGISTER(mqtt_client_if, LOG_LEVEL_INF);

static void mqtt_if_evt_handler(struct mqtt_client *client, const struct mqtt_evt *evt)
{
    mqtt_client_if_ctx_t *ctx = CONTAINER_OF(client, mqtt_client_if_ctx_t, client);
    switch (evt->type)
    {
        case MQTT_EVT_CONNACK:
            if (evt->result == 0 && evt->param.connack.return_code == MQTT_CONNECTION_ACCEPTED)
            {
                ctx->is_connected = true;
                ctx->is_disconnected = false;
                LOG_INF("MQTT connected (CONNACK accepted)");
            }
            else
            {
                ctx->is_connected = false;
                ctx->is_disconnected = true;
                LOG_ERR("MQTT connection rejected: result=%d return_code=%u", evt->result, evt->param.connack.return_code);
            }
            break;
        case MQTT_EVT_DISCONNECT:
            ctx->is_connected = false;
            ctx->is_disconnected = true;
            LOG_INF("MQTT disconnected: result=%d", evt->result);
            break;
        case MQTT_EVT_PUBLISH:
            LOG_INF("MQTT publish event; payload length=%u", evt->param.publish.message.payload.len);
            break;
        default:
            LOG_DBG("MQTT event: type=%d result=%d", evt->type, evt->result);
            break;
    }
}

int mqtt_if_init(mqtt_client_if_ctx_t *ctx, const char *client_id)
{
    if (ctx == NULL || client_id == NULL || ctx->host == NULL || ctx->port == 0)
    {
        LOG_ERR("mqtt_if_init invalid argument");
        return -EINVAL;
    }

    mqtt_client_init(&ctx->client);
    ctx->client.evt_cb = mqtt_if_evt_handler;
    ctx->client.client_id.utf8 = (const uint8_t *)client_id;
    ctx->client.client_id.size = strlen(client_id);
    ctx->client.protocol_version = MQTT_VERSION_3_1_1;
    ctx->client.transport.type = MQTT_TRANSPORT_NON_SECURE;
    ctx->client.rx_buf = ctx->rx_buf;
    ctx->client.rx_buf_size = sizeof(ctx->rx_buf);
    ctx->client.tx_buf = ctx->tx_buf;
    ctx->client.tx_buf_size = sizeof(ctx->tx_buf);
    ctx->client.keepalive = 30;
    ctx->client.clean_session = 1;
    ctx->client.user_name = NULL;
    ctx->client.password = NULL;
    ctx->client.broker = NULL;
    LOG_DBG("client_id.utf8='%s' size=%d", client_id, (int)ctx->client.client_id.size);
    return 0;
}

int mqtt_if_connect(mqtt_client_if_ctx_t *ctx)
{
    if (ctx == NULL)
    {
        return -EINVAL;
    }

    if (ctx->addr_len == 0)
    {
        LOG_ERR("mqtt_if_connect: broker address not resolved");
        return -EINVAL;
    }

    ctx->client.transport.type = MQTT_TRANSPORT_NON_SECURE;
    ctx->client.broker = (struct sockaddr *)&ctx->addr;

    struct sockaddr_in *sin = (struct sockaddr_in *)&ctx->addr;
    LOG_INF("MQTT connect debug: ip=%u.%u.%u.%u port=%u",
            ((uint8_t *)&sin->sin_addr.s_addr)[0],
            ((uint8_t *)&sin->sin_addr.s_addr)[1],
            ((uint8_t *)&sin->sin_addr.s_addr)[2],
            ((uint8_t *)&sin->sin_addr.s_addr)[3],
            ntohs(sin->sin_port));

    int rc = mqtt_connect(&ctx->client);
    if (rc != 0)
    {
        LOG_ERR("mqtt_connect failed: %d", rc);
        return rc;
    }

    return 0;
}

int mqtt_if_disconnect(mqtt_client_if_ctx_t *ctx)
{
    if (ctx == NULL)
    {
        return -EINVAL;
    }

    int rc = mqtt_disconnect(&ctx->client, NULL);
    return rc;
}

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
        /*
        memcpy(&ctx->addr, result_list->ai_addr, result_list->ai_addrlen);
        ctx->addr_len = result_list->ai_addrlen;
        */
        if (result_list->ai_addr == NULL)
        {
            zsock_freeaddrinfo(result_list);
            LOG_ERR("Resolved address is NULL");
            return -ENOENT;
        }

        if (result_list->ai_family != AF_INET ||
            result_list->ai_addrlen < sizeof(struct sockaddr_in))
        {
            zsock_freeaddrinfo(result_list);
            LOG_ERR("Resolved address is not valid IPv4");
            return -EINVAL;
        }

        memset(&ctx->addr, 0, sizeof(ctx->addr));

        struct sockaddr_in *src = (struct sockaddr_in *)result_list->ai_addr;
        struct sockaddr_in *dst = (struct sockaddr_in *)&ctx->addr;

        dst->sin_family = AF_INET;
        dst->sin_port = src->sin_port;
        dst->sin_addr = src->sin_addr;

        ctx->addr_len = sizeof(struct sockaddr_in);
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

int mqtt_if_publish(mqtt_client_if_ctx_t *ctx, const char *topic, const void *payload, size_t payload_len)
{
    if (ctx == NULL || topic == NULL || payload == NULL)
    {
        LOG_ERR("mqtt_if_publish: invalid arguments");
        return -EINVAL;
    }

    struct mqtt_publish_param param = {
        .message.topic.qos = MQTT_QOS_0_AT_MOST_ONCE,  // Vissza QoS 0-ra
        .message.topic.topic.utf8 = (uint8_t *)topic,
        .message.topic.topic.size = strlen(topic),
        .message.payload.data = (uint8_t *)payload,
        .message.payload.len = payload_len,
        .message_id = 0, // QoS 0 esetén nem szükséges
        .dup_flag = 0,
        .retain_flag = 0,
    };

    int rc = mqtt_publish(&ctx->client, &param);
    if (rc != 0)
    {
        LOG_ERR("mqtt_publish failed: %d", rc);
        return rc;
    }

    LOG_INF("Published %u bytes to topic '%s'", payload_len, topic);
    return 0;
}