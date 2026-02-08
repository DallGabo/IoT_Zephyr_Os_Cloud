#ifndef MAIN_H
#define MAIN_H

#define HEARTBEAT_PERIOD_MS ((uint32_t)1000u)
#define HEARTBEAT_ERROR_PERIOD_MS ((uint32_t)250u)

/** Device states */
typedef enum {
    DEVICE_STATE_BOOT,
    DEVICE_STATE_INIT,
    DEVICE_STATE_IDLE,
    DEVICE_STATE_ERROR,
} device_state_t;

/** Operation status */
typedef enum {
    STATUS_OK,
    STATUS_ERROR,
    STATUS_TIMEOUT,
    STATUS_INVALID_PARAM
} status_t;

#endif /* MAIN_H */