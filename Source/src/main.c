#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/wifi_mgmt.h>

#include "main.h"
#include "sensor_thread.h"
#include "wifi_mgr.h"
#include "mqtt_thread.h"
#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
#error "Missing wifi_secrets.h. Copy Source/include/wifi_secrets.h.example to Source/include/wifi_secrets.h and set credentials."
#endif

//#include "tcp_probe.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

device_state_t device_state = DEVICE_STATE_BOOT;
uint32_t heartbeat_timer = 0;

static const wifi_mgr_config_t wifi_config = {
    .ssid = WIFI_SECRET_SSID,
    .psk = WIFI_SECRET_PSK,
    .security = WIFI_SECRET_SECURITY,
    .connect_timeout_ms = 10000,
    .dhcp_timeout_ms = 10000
};

int main(void)
{
    if(device_state == DEVICE_STATE_BOOT)
    {
        /* Simulate boot */
        LOG_INF("Device is booting up... %d", device_state);
        device_state = DEVICE_STATE_INIT;
        /* Simulate initialization delay */
        k_sleep(K_SECONDS(2));
        LOG_INF("Device initialization complete. %d", device_state);

        /* Start Wi-Fi manager */
        (void)wifi_mgr_start(&wifi_config);
        int rc = wifi_mgr_wait_ready(K_SECONDS(60));
        if (rc == 0)
        {
            LOG_INF("WiFi READY");
        }
        else
        {
            LOG_ERR("WiFi NOT READY rc=%d", rc);
        }

        /* Start MQTT thread with 2 sec delay*/
        k_sleep(K_SECONDS(2));
        mqtt_thread_start();

        //tcp_probe_start();
        
        /* Start sensor thread */

        sensor_thread_start(); 
        device_state = DEVICE_STATE_IDLE;
    }
    else
    {
        LOG_ERR("Device is in an unexpected state: %d", device_state);
        device_state = DEVICE_STATE_ERROR;
    }
    
    if(device_state == DEVICE_STATE_IDLE)
    {
        LOG_INF("Device is now idle. Starting heartbeat...");
        while(1)
        {
            //LOG_INF("Heartbeat: Device is alive.");
            heartbeat_timer += HEARTBEAT_PERIOD_MS;
            k_sleep(K_SECONDS(5)); // Simulate heartbeat interval
        }
    }
    return 0;
}
