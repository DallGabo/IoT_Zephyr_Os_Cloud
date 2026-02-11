#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

#include "sensor_driver.h"
#include "sensor_types.h"

LOG_MODULE_REGISTER(sensor_driver, LOG_LEVEL_INF);

const struct device *hts_dev;
const struct device *lps_dev;

int sensor_driver_init(void)
{
    hts_dev = DEVICE_DT_GET(DT_INST(0, st_hts221));
    lps_dev = DEVICE_DT_GET(DT_INST(0, st_lps22hb_press));
    if (!device_is_ready(hts_dev) && !device_is_ready(lps_dev)) {
        LOG_ERR("Failed to get any sensor device bindings");
        return -ENODEV;
    }
    else if (!(device_is_ready(hts_dev)) && (device_is_ready(lps_dev))) {
        LOG_WRN("Failed to get HTS221 device binding");
        return SENSOR_DEGRADED;
    }
    else if (!(device_is_ready(lps_dev)) && (device_is_ready(hts_dev))) {
        LOG_WRN("Failed to get LPS22HB device binding");
        return SENSOR_DEGRADED;
    }

    LOG_INF("Sensor driver initialized successfully");
    return SENSOR_OK;
}

int sensor_driver_read(sensor_t *data)
{
    if(data == NULL)
    {
        LOG_ERR("Invalid argument: data pointer is NULL");
        return -EINVAL;
    }

    /* Clear data before reading */
    data->valid_mask    = 0u; 
    data->temperature_c = 0.0f; 
    data->humidity_pct  = 0.0f; 
    data->pressure_hpa  = 0.0f; 

    struct sensor_value temp_val     = {0};
    struct sensor_value humidity_val = {0};
    struct sensor_value pressure_val = {0};

    /* HTS221 reading */
    if(!device_is_ready(hts_dev))
    {
        LOG_WRN("HTS221 device is not ready");
    }
    else
    {
        LOG_INF("Reading from HTS221 sensor");
        int ret_hts = sensor_sample_fetch(hts_dev);
        int ret_hts_temp = 0;
        int ret_hts_hum  = 0;
        if (ret_hts)
        {
            LOG_WRN("Failed to fetch HTS221 sample: %d", ret_hts);
        }
        else
        {
            /* Read temperature*/
            ret_hts_temp = sensor_channel_get(hts_dev, SENSOR_CHAN_AMBIENT_TEMP, &temp_val);
            if (ret_hts_temp)
            {
                LOG_WRN("Failed to get temperature from HTS221: %d", ret_hts_temp);
            }
            else
            {
                data->temperature_c = (float)temp_val.val1 + (float)temp_val.val2 / 1000000.0f;
                data->valid_mask |= SENSOR_TEMP_VALID;
            }

            /* Read humidity */
            ret_hts_hum = sensor_channel_get(hts_dev, SENSOR_CHAN_HUMIDITY, &humidity_val);
            if (ret_hts_hum)
            {
                LOG_WRN("Failed to get humidity from HTS221: %d", ret_hts_hum);
            }
            else
            {
                data->humidity_pct = (float)humidity_val.val1 + (float)humidity_val.val2 / 1000000.0f;
                data->valid_mask |= SENSOR_HUMIDITY_VALID;
            }
        }
    }
    

    /* LPS22HB reading */
    if(!device_is_ready(lps_dev))
    {
        LOG_WRN("LPS22HB device is not ready");
    }
    else
    {
        LOG_INF("Reading from LPS22HB sensor");
        int ret_lps = sensor_sample_fetch(lps_dev);
        if (ret_lps)
        {
            LOG_WRN("Failed to fetch LPS22HB sample: %d", ret_lps);
        }
        else
        {
            /* Read pressure */
            ret_lps = sensor_channel_get(lps_dev, SENSOR_CHAN_PRESS, &pressure_val);
            if (ret_lps)
            {
                LOG_WRN("Failed to get pressure from LPS22HB: %d", ret_lps);
            }
            else
            {
                data->pressure_hpa = (float)pressure_val.val1 + (float)pressure_val.val2 / 1000000.0f;
                data->valid_mask |= SENSOR_PRESSURE_VALID;
            }
        }
        if(data->valid_mask == 0)
        {
            LOG_ERR("Failed to read any valid sensor data");
            return -EIO;
        }
    }
    return 0;
}