#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdio.h>

#include "sensor_types.h"

static bool is_valid(uint32_t mask, uint32_t bit);
static int appendf(char *buffer, size_t buffer_size, size_t *pos, const char *format, ...);

static bool is_valid(uint32_t mask, uint32_t bit)
{
    return (mask & bit) != 0;
}

static int appendf(char *buffer, size_t buffer_size, size_t *pos, const char *format, ...)
{
    if(*pos >= buffer_size)
    {
        return -ENOSPC;
    }

    size_t remaining = buffer_size - *pos;
    va_list args;
    va_start(args, format);
    int written = vsnprintf(buffer + *pos, remaining, format, args);
    va_end(args);

    if(written < 0)
    {
        return -EIO;
    }
    else if(written >= remaining)
    {
        return -ENOSPC;
    }

    *pos += written;
    return 0;
}

int telemetry_encode_json(const sensor_t *sample, char *json_buffer, size_t buffer_size, size_t *out_len)
{
    if((sample == NULL) || (json_buffer == NULL) || (out_len == NULL))
    {
        return -EINVAL;
    }
    else if(buffer_size == 0)
    {
        return -ENOSPC;
    }

    size_t pos = 0;
    /* Ensure buffer is null-terminated */
    json_buffer[0] = '\0';
    int rc = 0;

    rc = appendf(json_buffer, buffer_size, &pos, "{");
    if(rc)
    {
        return rc;
    }

    rc = appendf(json_buffer, buffer_size, &pos, "\"seq\":%u", sample->seq);
    if(rc)
    {
        return rc;
    }

    rc = appendf(json_buffer, buffer_size, &pos, ",\"uptime_ms\":%u", sample->uptime_ms);
    if(rc)
    {
        return rc;
    }

    rc = appendf(json_buffer, buffer_size, &pos, ",\"valid_mask\":%u", sample->valid_mask);
    if(rc)
    {
        return rc;
    }

    if(is_valid(sample->valid_mask, SENSOR_TEMP_VALID))
    {
        rc = appendf(json_buffer, buffer_size, &pos, ",\"temp\":%.2f", sample->temperature_c);
        if(rc)
        {
            return rc;
        }
    }

    if(is_valid(sample->valid_mask, SENSOR_HUMIDITY_VALID))
    {
        rc = appendf(json_buffer, buffer_size, &pos, ",\"humidity\":%.2f", sample->humidity_pct);
        if(rc)
        {
            return rc;
        }
    }

    if(is_valid(sample->valid_mask, SENSOR_PRESSURE_VALID))
    {
        rc = appendf(json_buffer, buffer_size, &pos, ",\"pressure\":%.2f", sample->pressure_hpa);
        if(rc)
        {
            return rc;
        }
    }

    rc = appendf(json_buffer, buffer_size, &pos, "}");
    if (rc)
    {
        return rc;
    }
    *out_len = pos;

    return 0;
}
