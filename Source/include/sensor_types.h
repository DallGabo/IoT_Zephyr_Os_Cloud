#ifndef SENSOR_TYPES_H
#define SENSOR_TYPES_H

#define SENSOR_QUEUE_SIZE (10u)
#define SENSOR_TEMP_VALID (1u << 0)
#define SENSOR_HUMIDITY_VALID (1u << 1)
#define SENSOR_PRESSURE_VALID (1u << 2)

typedef struct sensor_struct {
    uint32_t seq;
    uint32_t uptime_ms;
    float temperature_c;
    float humidity_pct;
    float pressure_hpa;
    uint32_t valid_mask;
    uint8_t retry_count;
} sensor_t;

extern struct k_msgq telemetry_msgq;

#endif /* SENSOR_TYPES_H */