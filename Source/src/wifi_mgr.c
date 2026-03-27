#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>

#include <errno.h>
#include <string.h>

#include "wifi_mgr.h"

LOG_MODULE_REGISTER(wifi_mgr, LOG_LEVEL_INF);

#define WIFI_MGR_BACKOFF_START_MS 1000U
#define WIFI_MGR_BACKOFF_MAX_MS   30000U
#define WIFI_MGR_DEF_CONNECT_TO_MS 20000U
#define WIFI_MGR_DEF_DHCP_TO_MS    20000U

#define WIFI_MGR_EVT_ALL (WIFI_MGR_EVT_READY | WIFI_MGR_EVT_WIFI_CONNECTED | \
			  WIFI_MGR_EVT_IPV4_READY | WIFI_MGR_EVT_ERROR)

static struct k_event g_evt;
K_MUTEX_DEFINE(g_lock);

static struct k_work_delayable g_connect_work;
static struct k_work_delayable g_connect_timeout_work;
static struct k_work_delayable g_dhcp_timeout_work;

static struct net_mgmt_event_callback g_wifi_cb;
static struct net_mgmt_event_callback g_ipv4_cb;

static wifi_mgr_config_t g_cfg;
static wifi_mgr_state_t g_state = WIFI_MGR_STATE_IDLE;
static uint32_t g_backoff_ms = WIFI_MGR_BACKOFF_START_MS;
static uint32_t g_connect_timeout_ms = WIFI_MGR_DEF_CONNECT_TO_MS;
static uint32_t g_dhcp_timeout_ms = WIFI_MGR_DEF_DHCP_TO_MS;
static bool g_started;
static bool g_ignore_next_disconnect;

static inline void evt_set(uint32_t bits)
{
	k_event_post(&g_evt, bits);
}

static inline void evt_clr(uint32_t bits)
{
	k_event_clear(&g_evt, bits);
}

static inline uint32_t evt_test(uint32_t mask)
{
	return k_event_test(&g_evt, mask);
}

static void schedule_retry_locked(const char *reason)
{
	uint32_t delay_ms = g_backoff_ms;

	g_state = WIFI_MGR_STATE_BACKOFF;
	evt_clr(WIFI_MGR_EVT_READY | WIFI_MGR_EVT_WIFI_CONNECTED | WIFI_MGR_EVT_IPV4_READY);
	evt_set(WIFI_MGR_EVT_ERROR);

	k_work_cancel_delayable(&g_connect_timeout_work);
	k_work_cancel_delayable(&g_dhcp_timeout_work);
	k_work_reschedule(&g_connect_work, K_MSEC(delay_ms));

	LOG_WRN("Wi-Fi retry in %u ms (%s)", delay_ms, reason);

	if (g_backoff_ms < WIFI_MGR_BACKOFF_MAX_MS) {
		g_backoff_ms *= 2U;
		if (g_backoff_ms > WIFI_MGR_BACKOFF_MAX_MS) {
			g_backoff_ms = WIFI_MGR_BACKOFF_MAX_MS;
		}
	}
}

static void set_ready_locked(void)
{
	if ((evt_test(WIFI_MGR_EVT_WIFI_CONNECTED) != 0U) &&
	    (evt_test(WIFI_MGR_EVT_IPV4_READY) != 0U)) {
		evt_set(WIFI_MGR_EVT_READY);
		evt_clr(WIFI_MGR_EVT_ERROR);
		g_state = WIFI_MGR_STATE_READY;
		g_backoff_ms = WIFI_MGR_BACKOFF_START_MS;
		k_work_cancel_delayable(&g_connect_timeout_work);
		k_work_cancel_delayable(&g_dhcp_timeout_work);
		LOG_INF("Wi-Fi READY");
	}
}

static int request_connect(void)
{
	struct net_if *iface = net_if_get_default();
	struct wifi_connect_req_params cnx = { 0 };
	int rc;

	if (!iface) {
		return -ENODEV;
	}

	if (!g_cfg.ssid || g_cfg.ssid[0] == '\0') {
		return -EINVAL;
	}

	evt_clr(WIFI_MGR_EVT_ALL);

	g_ignore_next_disconnect = true;
	(void)net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);

	cnx.ssid = g_cfg.ssid;
	cnx.ssid_length = strlen(g_cfg.ssid);
	cnx.security = (enum wifi_security_type)g_cfg.security;

	if (g_cfg.psk && g_cfg.psk[0] != '\0') {
		cnx.psk = g_cfg.psk;
		cnx.psk_length = strlen(g_cfg.psk);
	}

	rc = net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &cnx, sizeof(cnx));
	if (rc == 0) {
		LOG_INF("Wi-Fi connect requested (ssid=%s)", g_cfg.ssid);
	}

	return rc;
}

static void connect_work_fn(struct k_work *work)
{
	int rc;

	ARG_UNUSED(work);

	k_mutex_lock(&g_lock, K_FOREVER);
	if (!g_started) {
		k_mutex_unlock(&g_lock);
		return;
	}

	g_state = WIFI_MGR_STATE_CONNECTING;
	rc = request_connect();

	if (rc != 0) {
		LOG_ERR("NET_REQUEST_WIFI_CONNECT failed: %d", rc);
		schedule_retry_locked("connect request failed");
		k_mutex_unlock(&g_lock);
		return;
	}

	evt_clr(WIFI_MGR_EVT_ERROR);
	k_work_reschedule(&g_connect_timeout_work, K_MSEC(g_connect_timeout_ms));
	k_mutex_unlock(&g_lock);
}

static void connect_timeout_work_fn(struct k_work *work)
{
	ARG_UNUSED(work);

	k_mutex_lock(&g_lock, K_FOREVER);
	if (g_started && g_state == WIFI_MGR_STATE_CONNECTING) {
		LOG_WRN("Wi-Fi connect timeout (%u ms)", g_connect_timeout_ms);
		schedule_retry_locked("connect timeout");
	}
	k_mutex_unlock(&g_lock);
}

static void dhcp_timeout_work_fn(struct k_work *work)
{
	ARG_UNUSED(work);

	k_mutex_lock(&g_lock, K_FOREVER);
	if (g_started && g_state == WIFI_MGR_STATE_WAIT_DHCP) {
		LOG_WRN("IPv4 wait timeout (%u ms)", g_dhcp_timeout_ms);
		schedule_retry_locked("ipv4 timeout");
	}
	k_mutex_unlock(&g_lock);
}

static void wifi_mgmt_handler(struct net_mgmt_event_callback *cb,
			      uint64_t mgmt_event,
			      struct net_if *iface)
{
	ARG_UNUSED(iface);

	k_mutex_lock(&g_lock, K_FOREVER);
	if (!g_started) {
		k_mutex_unlock(&g_lock);
		return;
	}

	switch (mgmt_event) {
	case NET_EVENT_WIFI_CONNECT_RESULT: {
		const struct wifi_status *status = (const struct wifi_status *)cb->info;
		int st = status ? status->status : -1;

		if (st == 0) {
			evt_set(WIFI_MGR_EVT_WIFI_CONNECTED);
			evt_clr(WIFI_MGR_EVT_ERROR);
			g_state = WIFI_MGR_STATE_WAIT_DHCP;
			k_work_cancel_delayable(&g_connect_timeout_work);
			k_work_reschedule(&g_dhcp_timeout_work, K_MSEC(g_dhcp_timeout_ms));
			LOG_INF("Wi-Fi connected");
			set_ready_locked();
		} else {
			LOG_WRN("Wi-Fi connect failed (status=%d)", st);
			schedule_retry_locked("connect result failed");
		}
		break;
	}

	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		if (g_ignore_next_disconnect) {
			g_ignore_next_disconnect = false;
			break;
		}

		LOG_WRN("Wi-Fi disconnected");
		schedule_retry_locked("disconnect event");
		break;

	case NET_EVENT_IPV4_ADDR_ADD:
		evt_set(WIFI_MGR_EVT_IPV4_READY);
		LOG_INF("IPv4 acquired");
		set_ready_locked();
		break;

	case NET_EVENT_IPV4_ADDR_DEL:
		evt_clr(WIFI_MGR_EVT_IPV4_READY | WIFI_MGR_EVT_READY);
		LOG_WRN("IPv4 lost");
		if (g_state == WIFI_MGR_STATE_READY) {
			schedule_retry_locked("ipv4 lost");
		}
		break;

	default:
		break;
	}

	k_mutex_unlock(&g_lock);
}

int wifi_mgr_start(const wifi_mgr_config_t *cfg)
{
	if (!cfg) {
		return -EINVAL;
	}

	k_mutex_lock(&g_lock, K_FOREVER);
	if (g_started) {
		k_mutex_unlock(&g_lock);
		return 0;
	}

	g_cfg = *cfg;
	g_connect_timeout_ms = (g_cfg.connect_timeout_ms != 0U) ?
		g_cfg.connect_timeout_ms : WIFI_MGR_DEF_CONNECT_TO_MS;
	g_dhcp_timeout_ms = (g_cfg.dhcp_timeout_ms != 0U) ?
		g_cfg.dhcp_timeout_ms : WIFI_MGR_DEF_DHCP_TO_MS;
	g_backoff_ms = WIFI_MGR_BACKOFF_START_MS;
	g_state = WIFI_MGR_STATE_IDLE;
	g_ignore_next_disconnect = false;

	k_event_init(&g_evt);
	k_work_init_delayable(&g_connect_work, connect_work_fn);
	k_work_init_delayable(&g_connect_timeout_work, connect_timeout_work_fn);
	k_work_init_delayable(&g_dhcp_timeout_work, dhcp_timeout_work_fn);

	net_mgmt_init_event_callback(&g_wifi_cb,
				     wifi_mgmt_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT |
				     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&g_wifi_cb);

	net_mgmt_init_event_callback(&g_ipv4_cb,
				     wifi_mgmt_handler,
				     NET_EVENT_IPV4_ADDR_ADD |
				     NET_EVENT_IPV4_ADDR_DEL);
	net_mgmt_add_event_callback(&g_ipv4_cb);

	g_started = true;
	k_work_schedule(&g_connect_work, K_NO_WAIT);
	k_mutex_unlock(&g_lock);

	LOG_INF("Wi-Fi manager started");
	return 0;
}

int wifi_mgr_wait_ready(k_timeout_t timeout)
{
	uint32_t got = k_event_wait(&g_evt, WIFI_MGR_EVT_READY, false, timeout);
	return (got & WIFI_MGR_EVT_READY) ? 0 : -EAGAIN;
}

bool wifi_mgr_is_ready(void)
{
	return evt_test(WIFI_MGR_EVT_READY) != 0U;
}

uint32_t wifi_mgr_get_events(void)
{
	return evt_test(WIFI_MGR_EVT_ALL);
}

wifi_mgr_state_t wifi_mgr_get_state(void)
{
	wifi_mgr_state_t st;

	k_mutex_lock(&g_lock, K_FOREVER);
	st = g_state;
	k_mutex_unlock(&g_lock);

	return st;
}
