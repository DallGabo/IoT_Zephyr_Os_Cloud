#ifndef WIFI_MGR_H
#define WIFI_MGR_H
#include <zephyr/kernel.h>

/* Public event bits (k_event) */
#define WIFI_MGR_EVT_READY          BIT(0)  /* Wi-Fi connected + IPv4 address present */
#define WIFI_MGR_EVT_WIFI_CONNECTED BIT(1)  /* L2 connected (optional debug) */
#define WIFI_MGR_EVT_IPV4_READY     BIT(2)  /* IPv4 address present (optional debug) */
#define WIFI_MGR_EVT_ERROR          BIT(3)  /* Internal error flag (optional debug) */

typedef struct
{
    const char *ssid;
    const char *psk;
    uint8_t security;
    uint16_t connect_timeout_ms; /* wait for Wi-Fi connect result */
    uint16_t dhcp_timeout_ms;    /* wait for IPv4 address */
} wifi_mgr_config_t;

typedef enum
{
    WIFI_MGR_STATE_IDLE = 0,
    WIFI_MGR_STATE_CONNECTING,
    WIFI_MGR_STATE_WAIT_DHCP,
    WIFI_MGR_STATE_READY,
    WIFI_MGR_STATE_BACKOFF
} wifi_mgr_state_t;

/* Start Wi-Fi manager (non-blocking). Safe to call once at boot. */
int wifi_mgr_start(const wifi_mgr_config_t *cfg);

/* Wait until network is READY (Wi-Fi + IPv4). */
int wifi_mgr_wait_ready(k_timeout_t timeout);

/* Non-blocking check: true if READY. */
bool wifi_mgr_is_ready(void);

/* Optional: expose current event bits for diagnostics. */
uint32_t wifi_mgr_get_events(void);

/* Optional: expose current manager state for diagnostics. */
wifi_mgr_state_t wifi_mgr_get_state(void);

#endif /* WIFI_MGR_H */
