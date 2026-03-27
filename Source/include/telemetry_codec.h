#ifndef TELEMETRY_CODEC_H
#define TELEMETRY_CODEC_H

#include <zephyr/kernel.h>
#include "sensor_types.h"

#define TELEMETRY_JSON_MAX_SIZE 256U

int telemetry_encode_json(const sensor_t *sample, char *json_buffer, size_t buffer_size, size_t *out_len);

#endif /* TELEMETRY_CODEC_H */