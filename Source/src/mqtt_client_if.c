#include <zephyr/kernel.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/posix/netdb.h>
#include <zephyr/net/socket.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/net/tls_credentials.h>

#include "mqtt_client_if.h"
#include "iothub_config.h"
#include "iothub_ca_cert_DER.h"

LOG_MODULE_REGISTER(mqtt_client_if, LOG_LEVEL_INF);

static void mqtt_if_evt_handler(struct mqtt_client *client, const struct mqtt_evt *evt);
static int mqtt_encode_remaining_length(uint8_t *buf, size_t buf_size, size_t length);
static int mqtt_send_all(int sock, const uint8_t *buf, size_t len);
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

static int mqtt_encode_remaining_length(uint8_t *buf, size_t buf_size, size_t len)
{
    size_t i = 0;

    do {
        if (i >= buf_size) {
            return -ENOMEM;
        }

        uint8_t byte = len % 128U;
        len /= 128U;

        if (len > 0U) {
            byte |= 0x80U;
        }

        buf[i++] = byte;
    } while (len > 0U);

    return (int)i;
}

static int mqtt_send_all(int sock, const uint8_t *buf, size_t len)
{
    size_t sent_total = 0;

    while (sent_total < len) {
        int rc = zsock_send(sock, buf + sent_total, len - sent_total, 0);
        if (rc < 0) {
            return -errno;
        }

        if (rc == 0) {
            return -ECONNRESET;
        }

        sent_total += (size_t)rc;
    }

    return 0;
}

int mqtt_if_get_sock(const mqtt_client_if_ctx_t *ctx)
{
    if (ctx == NULL) {
        return -EINVAL;
    }

#if defined(CONFIG_MQTT_LIB_TLS)
    if(ctx->client.transport.type == MQTT_TRANSPORT_SECURE)
    {
        return ctx->client.transport.tls.sock;
    }
#endif
    
    return ctx->client.transport.tcp.sock;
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
    ctx->client.rx_buf = ctx->rx_buf;
    ctx->client.rx_buf_size = sizeof(ctx->rx_buf);
    ctx->client.tx_buf = ctx->tx_buf;
    ctx->client.tx_buf_size = sizeof(ctx->tx_buf);
    ctx->client.keepalive = 30;
    ctx->client.clean_session = 1;
    ctx->client.broker = NULL;
#if defined(CONFIG_MQTT_LIB_TLS)
    int cred_rc = tls_credential_add(IOTHUB_TLS_SEC_TAG,
                                     TLS_CREDENTIAL_CA_CERTIFICATE,
                                     iothub_ca_cert,
                                     sizeof(iothub_ca_cert));
    if(cred_rc != 0 && cred_rc != -EEXIST)
    {
        LOG_ERR("Failed to add CA cert: %d", cred_rc);
        return cred_rc;
    }
    static sec_tag_t sec_tags[] = { IOTHUB_TLS_SEC_TAG };
    ctx->client.transport.type = MQTT_TRANSPORT_SECURE;
    ctx->client.transport.tls.config.peer_verify = TLS_PEER_VERIFY_REQUIRED;
    ctx->client.transport.tls.config.sec_tag_list = sec_tags;
    ctx->client.transport.tls.config.sec_tag_count = ARRAY_SIZE(sec_tags);
    ctx->client.transport.tls.config.hostname = ctx->host;
#else
    ctx->client.transport.type = MQTT_TRANSPORT_NON_SECURE;
#endif
    LOG_DBG("client_id.utf8='%s' size=%d", client_id, (int)ctx->client.client_id.size);

    static struct mqtt_utf8 username_utf8;
    static struct mqtt_utf8 password_utf8;

    if (ctx->user_name != NULL) {
        username_utf8.utf8 = (const uint8_t *)ctx->user_name;
        username_utf8.size = strlen(ctx->user_name);
        ctx->client.user_name = &username_utf8;
    } else {
        ctx->client.user_name = NULL;
    }

    if (ctx->password != NULL) {
        password_utf8.utf8 = (const uint8_t *)ctx->password;
        password_utf8.size = strlen(ctx->password);
        ctx->client.password = &password_utf8;
    } else {
        ctx->client.password = NULL;
    }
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
        LOG_ERR("mqtt_connect failed: %d (errno=%d)", rc, errno);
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
/*
 * Workaround:
 * Zephyr mqtt_publish() path caused transport write failure (-95/EOPNOTSUPP)
 * on this board/socket backend. Therefore QoS0 PUBLISH is built manually
 * and sent with a single zsock_send().
 */
int mqtt_if_publish(mqtt_client_if_ctx_t *ctx, const char *topic, const void *payload, size_t payload_len)
{
    if (ctx == NULL || topic == NULL || payload == NULL) {
        LOG_ERR("mqtt_if_publish: invalid arguments");
        return -EINVAL;
    }

    if (!ctx->is_connected || ctx->is_disconnected) {
        LOG_ERR("mqtt_if_publish: MQTT not connected");
        return -ENOTCONN;
    }

    if (mqtt_if_get_sock(ctx) < 0) {
        LOG_ERR("mqtt_if_publish: invalid socket");
        return -ENOTCONN;
    }

    const size_t topic_len = strlen(topic);
    if (topic_len > UINT16_MAX) {
        LOG_ERR("mqtt_if_publish: topic too long");
        return -EINVAL;
    }

    /*
     * MQTT 3.1.1 QoS0 PUBLISH packet:
     *  byte1: 0x30
     *  rem_len: variable length
     *  topic length: 2 bytes
     *  topic bytes
     *  payload bytes
     */
    const size_t variable_header_len = 2U + topic_len;
    const size_t remaining_len = variable_header_len + payload_len;

    uint8_t rem_len_buf[4];
    int rem_len_bytes = mqtt_encode_remaining_length(rem_len_buf, sizeof(rem_len_buf), remaining_len);
    if (rem_len_bytes < 0) {
        LOG_ERR("mqtt_if_publish: failed to encode remaining length");
        return rem_len_bytes;
    }

    const size_t total_len = 1U + (size_t)rem_len_bytes + remaining_len;

    if (total_len > sizeof(ctx->tx_buf)) {
        LOG_ERR("mqtt_if_publish: packet too large (%u bytes, tx_buf=%u)",
                (unsigned int)total_len,
                (unsigned int)sizeof(ctx->tx_buf));
        return -ENOMEM;
    }

    uint8_t *p = ctx->tx_buf;

    /* Fixed header */
    *p++ = 0x30U;

    /* Remaining length */
    memcpy(p, rem_len_buf, (size_t)rem_len_bytes);
    p += rem_len_bytes;

    /* Topic length (big endian) */
    sys_put_be16((uint16_t)topic_len, p);
    p += 2;

    /* Topic */
    memcpy(p, topic, topic_len);
    p += topic_len;

    /* Payload */
    memcpy(p, payload, payload_len);
    p += payload_len;

    int rc = mqtt_send_all(mqtt_if_get_sock(ctx), ctx->tx_buf, total_len);
    if (rc != 0) {
        LOG_ERR("mqtt_if_publish raw send failed: %d", rc);
        return rc;
    }

    LOG_INF("Published seq payload to topic '%s'", topic);

    return 0;
}