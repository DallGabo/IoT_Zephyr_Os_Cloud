#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <errno.h>

#include "sensor_types.h"
#include "telemetry_codec.h"
#include "mqtt_client_if.h"
#include "wifi_mgr.h"
#include "mqtt_thread.h"

LOG_MODULE_REGISTER(mqtt_thread, LOG_LEVEL_INF);

#define MQTT_THREAD_STACK_SIZE    2048
#define MQTT_THREAD_PRIORITY      5
#define MQTT_BACKOFF_MS           1000

atomic_t g_mqtt_ready = ATOMIC_INIT(0);
K_SEM_DEFINE(mqtt_ready_sem, 0, 1);

static K_THREAD_STACK_DEFINE(mqtt_thread_stack, MQTT_THREAD_STACK_SIZE);
static struct k_thread mqtt_thread;
static k_tid_t mqtt_thread_id;
static bool mqtt_thread_started = false;
mqtt_client_if_ctx_t ctx = {
    .host = "test.mosquitto.org",
    .port = 1883
};
uint32_t g_mqtt_backoff_ms = MQTT_BACKOFF_MS;
static const char *g_topic = "devices/stm32l475/telemetry";
char g_json_buffer[256];

extern struct k_msgq telemetry_msgq;

static void process_sensor_data(struct mqtt_client *client);
static void mqtt_thread_entry(void *p1, void *p2, void *p3);
static bool mqtt_ctx_connected(const mqtt_client_if_ctx_t *ctx);

mqtt_thread_state_t mqtt_thread_state = MQTT_THREAD_WAIT_WIFI;

static bool mqtt_ctx_connected(const mqtt_client_if_ctx_t *ctx)
{
    if((ctx == NULL) || (!ctx->is_connected) || (ctx->is_disconnected) || ctx->client.transport.tcp.sock < 0)
    {
        return false;
    }

    return true;
}

static void process_sensor_data(struct mqtt_client *client)
{
    /* No need to have sensor readout if mqtt is not connected*/
    if (!ctx.is_connected || ctx.is_disconnected || ctx.client.transport.tcp.sock < 0)
    {
        return;
    }

    sensor_t sample;
    int rc;

    // Try to get a sample from the message queue (non-blocking)
    rc = k_msgq_get(&telemetry_msgq, &sample, K_NO_WAIT);
    if (rc == 0)
    {
        // We have a sample, encode it to JSON
        size_t json_len = 0;
        rc = telemetry_encode_json(&sample, g_json_buffer, sizeof(g_json_buffer), &json_len);
        if (rc == 0)
        {
            // Publish the JSON data
            rc = mqtt_if_publish(&ctx, g_topic, g_json_buffer, json_len);
            if (rc == 0)
            {
                LOG_INF("Successfully published sample seq=%u", sample.seq);
            }
            else
            {
                LOG_ERR("Failed to publish sample seq=%u, error=%d", sample.seq, rc);
                // On publish failure, move to backoff state
                mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
            }
        }
        else
        {
            LOG_ERR("Failed to encode JSON for sample seq=%u, error=%d", sample.seq, rc);
        }
    }
    else if (rc == -ENOMSG)
    {
        // No message in queue, that's OK - just do keep-alive
        // For now, we just log that we're alive
        LOG_DBG("No sensor data to publish, keeping connection alive");
    }
    else
    {
        LOG_ERR("Failed to get message from queue: %d", rc);
    }
}

static void mqtt_thread_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    int rc;

    while (1)
    {
        switch (mqtt_thread_state)
        {
            case MQTT_THREAD_WAIT_WIFI:
                if (wifi_mgr_is_ready())
                {
                    LOG_INF("Wi-Fi connected, moving to RESOLVE state");
                    mqtt_thread_state = MQTT_THREAD_RESOLVE;
                }
                else
                {
                    LOG_INF("Waiting for Wi-Fi connection...");
                    wifi_mgr_wait_ready(K_FOREVER);
                }
                break;

            case MQTT_THREAD_RESOLVE:
                LOG_INF("Resolving MQTT broker address...");
                rc = mqtt_if_resolve_broker(&ctx);
                if (rc == 0)
                {
                    LOG_INF("DNS OK");
                    mqtt_thread_state = MQTT_THREAD_CONNECT;
                }
                else
                {
                    LOG_ERR("DNS FAIL: %d", rc);
                    mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                }
                break;


            case MQTT_THREAD_CONNECT:
                if (!wifi_mgr_is_ready())
                {
                    mqtt_thread_state = MQTT_THREAD_WAIT_WIFI;
                    break;
                }

                k_sleep(K_SECONDS(5));

                char client_id[32];
                snprintf(client_id, sizeof(client_id), "stm32_%u", (uint32_t)k_uptime_get_32());
                LOG_INF("Initializing MQTT client with client_id: %s", client_id);

                rc = mqtt_if_init(&ctx, client_id);
                if (rc != 0)
                {
                    LOG_ERR("MQTT init failed: %d", rc);
                    mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                    break;
                }

                LOG_INF("Connecting to MQTT broker...");
                ctx.is_connected = false;
                ctx.is_disconnected = false;
                ctx.client.transport.tcp.sock = -1;
                
                rc = mqtt_if_connect(&ctx);
                if (rc == 0)
                {
                    LOG_INF("MQTT connect request sent, waiting for CONNACK...");

                    struct zsock_pollfd fds[1];
                    fds[0].fd = ctx.client.transport.tcp.sock;
                    fds[0].events = ZSOCK_POLLIN;
                    fds[0].revents = 0;

                    int poll_rc = zsock_poll(fds, 1, 5000);

                    if (poll_rc < 0) {
                        LOG_ERR("poll failed: %d", errno);
                        mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                    } else if (poll_rc == 0) {
                        LOG_ERR("MQTT connect timed out waiting for CONNACK");
                        mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                    } else {
                        if (fds[0].revents & ZSOCK_POLLIN) {
                            rc = mqtt_input(&ctx.client);
                            if (rc != 0 && rc != -EAGAIN) {
                                LOG_ERR("mqtt_input failed while waiting for CONNACK: %d", rc);
                                mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                            } else if (ctx.is_connected) {
                                LOG_INF("MQTT connect request accepted (CONNACK)");
                                k_sleep(K_SECONDS(1));
                                mqtt_thread_state = MQTT_THREAD_STATE_ONLINE;
                            } else if (ctx.is_disconnected) {
                                LOG_ERR("MQTT broker closed connection before CONNACK");
                                mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                            } else {
                                LOG_ERR("No CONNACK after poll/mqtt_input");
                                mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                            }
                        } else {
                            LOG_ERR("Unexpected poll revents: 0x%x", fds[0].revents);
                            mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                        }
                    }
                }
                else
                {
                    LOG_ERR("MQTT connect failed: %d", rc);
                    mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                }
                break;

            case MQTT_THREAD_STATE_ONLINE:
                atomic_set(&g_mqtt_ready, 1);

                struct zsock_pollfd fds[1];
                fds[0].fd = ctx.client.transport.tcp.sock;
                fds[0].events = ZSOCK_POLLIN;
                fds[0].revents = 0;

                int poll_rc = zsock_poll(fds, 1, 100);

                if (poll_rc < 0) {
                    if (errno == ETIMEDOUT || errno == EAGAIN) {
                        poll_rc = 0;
                    } else {
                        LOG_WRN("poll failed in ONLINE: errno=%d sock=%d",
                                errno, ctx.client.transport.tcp.sock);
                        mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                        break;
                    }
                }

                if (poll_rc > 0) {
                    LOG_INF("ONLINE poll revents=0x%x", fds[0].revents);

                    if (fds[0].revents & (ZSOCK_POLLHUP | ZSOCK_POLLERR | ZSOCK_POLLNVAL)) {
                        LOG_WRN("socket closed/error in ONLINE: revents=0x%x", fds[0].revents);
                        mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                        break;
                    }

                    if (fds[0].revents & ZSOCK_POLLIN) {
                        int in_rc = mqtt_input(&ctx.client);
                        if (in_rc != 0 && in_rc != -EAGAIN) {
                            LOG_WRN("mqtt_input failed in ONLINE: %d", in_rc);
                            mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                            break;
                        }
                    }
                }

                if (ctx.is_disconnected || !ctx.is_connected) {
                    LOG_WRN("MQTT no longer connected in ONLINE");
                    mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                    break;
                }

                int live_rc = mqtt_live(&ctx.client);
                if (live_rc != 0 && live_rc != -EAGAIN) {
                    LOG_WRN("mqtt_live failed: %d", live_rc);
                    mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF;
                    break;
                }

                process_sensor_data(&ctx.client);
                k_sleep(K_MSEC(200));
                break;

            case MQTT_THREAD_STATE_BACKOFF:
                atomic_set(&g_mqtt_ready, 0);

                if (mqtt_ctx_connected(&ctx)) {
                    int disc_rc = mqtt_if_disconnect(&ctx);
                    if (disc_rc != 0) {
                        LOG_WRN("mqtt_if_disconnect failed in BACKOFF: %d", disc_rc);
                    }
                } else {
                    LOG_DBG("Skipping mqtt_if_disconnect in BACKOFF: no active MQTT connection");
                }

                ctx.is_connected = false;
                ctx.is_disconnected = true;
                ctx.client.transport.tcp.sock = -1;

                LOG_WRN("MQTT thread in backoff state, retrying...");
                k_sleep(K_MSEC(MQTT_BACKOFF_MS));
                mqtt_thread_state = MQTT_THREAD_WAIT_WIFI;
                break;

            default:
                LOG_ERR("Unknown MQTT thread state: %d", mqtt_thread_state);
                mqtt_thread_state = MQTT_THREAD_STATE_BACKOFF; // Move to backoff on error
                break;
        }
    }
}
int mqtt_thread_start(void)
{
    if(mqtt_thread_started)
    {
        LOG_WRN("MQTT thread is already running.");
        return 0;
    }

    mqtt_thread_id = k_thread_create(&mqtt_thread,
                                    mqtt_thread_stack,
                                    K_THREAD_STACK_SIZEOF(mqtt_thread_stack),
                                    mqtt_thread_entry,
                                    NULL, NULL, NULL,
                                    MQTT_THREAD_PRIORITY,
                                    0,
                                    K_NO_WAIT);
    
    k_thread_name_set(mqtt_thread_id, "mqtt");
    mqtt_thread_started = true;
    return 0;
}