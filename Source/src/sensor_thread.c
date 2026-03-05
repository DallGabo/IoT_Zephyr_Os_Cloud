#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdio.h>

#include "sensor_thread.h"
#include "sensor_types.h"
#include "sensor_driver.h"
/* for devugging during development */
#include "telemetry_codec.h"
#include "mqtt_client_if.h"

LOG_MODULE_REGISTER(sensor_thread, LOG_LEVEL_INF);
K_MSGQ_DEFINE(telemetry_msgq, sizeof(sensor_t), SENSOR_QUEUE_SIZE, 4);

#define SENSOR_THREAD_STACK_SIZE    2048
#define SENSOR_THREAD_PRIORITY      5
#define SENSOR_THREAD_PERIOD_MS     2000
#define SENSOR_QUEUE_TIMOUT         K_NO_WAIT

static uint32_t seq = 0u; // Global sequence number for sensor samples


static K_THREAD_STACK_DEFINE(sensor_thread_stack, SENSOR_THREAD_STACK_SIZE);
static struct k_thread sensor_thread_data;
static k_tid_t sensor_thread_id;
static bool sensor_thread_started = false;

static void sensor_thread_entry(void *p1, void *p2, void *p3);
int sensor_thread_start(void);

static void sensor_thread_entry(void *p1, void *p2, void *p3)
{
    sensor_driver_init();

    /* Test IP resolution */
    mqtt_client_if_ctx_t ctx = {
    .host = "test.mosquitto.org",
    .port = 1883
    };

    /*
    LOG_INF("Wait 5 seconds before testing DNS resolution...");
    k_sleep(K_SECONDS(5));

    int rc = mqtt_if_resolve_broker(&ctx);

    if(rc == 0)
    {
        LOG_INF("DNS OK");
    }
    else
    {
        LOG_ERR("DNS FAIL: %d", rc);
    }
    */
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    int return_code = 0;
    int rc = 0;
    
    LOG_INF("Sensor thread started (period = %d ms)", SENSOR_THREAD_PERIOD_MS);

    while(1)
    {
        sensor_t sample = {
                    .seq = 0u,
                    .uptime_ms = 0u,
                    .temperature_c = 0.0f,
                    .humidity_pct = 0.0f,
                    .pressure_hpa = 0.0f,
                    .valid_mask = 0u,
                    .retry_count = 0u };

        sample.seq = ++seq; // Increment sequence number for each sample
        sample.uptime_ms = k_uptime_get_32(); // Capture uptime in milliseconds

        /* JSON encoding test */
        char json_buffer[TELEMETRY_JSON_MAX_SIZE];
        size_t json_len = 0;
        
        return_code = sensor_driver_read(&sample);
        if((return_code == SENSOR_OK) && (sample.valid_mask != 0))
        {
            rc = telemetry_encode_json(&sample, json_buffer, sizeof(json_buffer), &json_len);
            if(rc == 0)            {
                LOG_INF("Encoded JSON: %s", json_buffer);
            }
            else
            {
                LOG_ERR("Failed to encode JSON for sample seq=%u, error code: %d", sample.seq, rc);
            }
            rc = k_msgq_put(&telemetry_msgq, &sample, K_NO_WAIT);
        }
        if(rc == 0)
        {
            LOG_INF("Enqueued seq=%u", sample.seq);
        }
        else if(rc == -EAGAIN)
        {
            LOG_WRN("Failed to enqueue sample seq=%u, queue is full, dropping oldest sample", sample.seq);
            
            /* Remove oldest sample from queue */
            sensor_t old_sample;
            if(k_msgq_get(&telemetry_msgq, &old_sample, K_NO_WAIT) == 0)
            {
                LOG_INF("Dropped oldest sample seq=%u", old_sample.seq);

                rc = k_msgq_put(&telemetry_msgq, &sample, K_NO_WAIT);
                if(rc == 0)
                {
                    LOG_INF("Enqueued seq=%u after dropping oldest sample", sample.seq);
                }
                else
                {
                    LOG_ERR("Failed to enqueue sample seq=%u after dropping oldest sample, error code: %d", sample.seq, rc);
                }
            }
        }
        else
        {
            LOG_ERR("Failed to enqueue sample seq=%u, unknown error code: %d", sample.seq, return_code);
        }

        k_sleep(K_MSEC(SENSOR_THREAD_PERIOD_MS));
    }
}

int sensor_thread_start(void)
{    
    if(sensor_thread_started)
    {
        LOG_WRN("Sensor thread is already running.");
        return 0;
    }

    sensor_thread_id = k_thread_create(&sensor_thread_data,
                                        sensor_thread_stack,
                                        K_THREAD_STACK_SIZEOF(sensor_thread_stack),
                                        sensor_thread_entry,
                                        NULL, NULL, NULL,
                                        SENSOR_THREAD_PRIORITY,
                                        0,
                                        K_NO_WAIT);
    
    k_thread_name_set(sensor_thread_id, "sensor");
    sensor_thread_started = true;
    return 0;
}                            
