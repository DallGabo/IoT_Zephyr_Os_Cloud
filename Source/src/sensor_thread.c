#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "sensor_thread.h"
#include "sensor_types.h"

LOG_MODULE_REGISTER(sensor, LOG_LEVEL_INF);
K_MSGQ_DEFINE(telemetry_msgq, sizeof(sensor_t), SENSOR_QUEUE_SIZE, 4);

#define SENSOR_THREAD_STACK_SIZE    1024
#define SENSOR_THREAD_PRIORITY      5
#define SENSOR_THREAD_PERIOD_MS     2000
#define SENSOR_QUEUE_TIMOUT         K_NO_WAIT


static K_THREAD_STACK_DEFINE(sensor_thread_stack, SENSOR_THREAD_STACK_SIZE);
static struct k_thread sensor_thread_data;
static k_tid_t sensor_thread_id;
static bool sensor_thread_started = false;

static void build_sample(sensor_t *sensor_data);
static void sensor_thread_entry(void *p1, void *p2, void *p3);
int sensor_thread_start(void);

static void build_sample(sensor_t *sensor_data)
{
    sensor_data->seq++;
    sensor_data->uptime_ms = k_uptime_get_32();
    sensor_data->temperature_c = 25.0f + (sensor_data->seq % 10) * 0.5f; // Simulate temperature changes
    sensor_data->humidity_pct = 50.0f + (sensor_data->seq % 20) * 0.5f ; // Simulate humidity changes
    sensor_data->pressure_hpa = 1013.25f + (sensor_data->seq  % 5) * 0.1f; // Simulate pressure changes
    sensor_data->valid_mask = SENSOR_TEMP_VALID | SENSOR_HUMIDITY_VALID | SENSOR_PRESSURE_VALID;
    sensor_data->retry_count = 0u; // Reset retry count for this example
}

sensor_t sample = { .seq = 0u,
                    .uptime_ms = 0u,
                    .temperature_c = 0.0f,
                    .humidity_pct = 0.0f,
                    .pressure_hpa = 0.0f,
                    .valid_mask = 0u,
                    .retry_count = 0u };

static void sensor_thread_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    int8_t return_code = 0;
    
    LOG_INF("Sensor thread started (period = %d ms)", SENSOR_THREAD_PERIOD_MS);
    while(1)
    {
        build_sample(&sample);

        return_code = k_msgq_put(&telemetry_msgq, &sample, K_NO_WAIT);
        if(return_code == 0)
        {
            LOG_INF("Enqueued seq=%u", sample.seq);
        }
        else if((return_code == -EAGAIN) || (return_code == -ENOMSG))
        {
            LOG_WRN("Failed to enqueue sample seq=%u, queue is full", sample.seq);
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
