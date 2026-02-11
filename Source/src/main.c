#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/logging/log.h>

#include <main.h>
#include <sensor_thread.h>

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

device_state_t device_state = DEVICE_STATE_BOOT;
uint32_t heartbeat_timer = 0;

int main(void)
{
    if(device_state == DEVICE_STATE_BOOT)
    {
        // Simulate boot
        LOG_INF("Device is booting up... %d", device_state);
        device_state = DEVICE_STATE_INIT;
        // Simulate initialization delay
        k_sleep(K_SECONDS(2));
        LOG_INF("Device initialization complete. %d", device_state);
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
            LOG_INF("Heartbeat: Device is alive.");
            heartbeat_timer += HEARTBEAT_PERIOD_MS;
            k_sleep(K_SECONDS(5)); // Simulate heartbeat interval
        }
    }
    return 0;
}
