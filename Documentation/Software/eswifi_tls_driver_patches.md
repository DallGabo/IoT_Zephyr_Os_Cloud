# eswifi Driver Patches for Mbed TLS Socket Offload

## Overview

The B-L475E-IOT01A board uses the Inventek ISM43362 Wi-Fi module, managed by Zephyr's
`eswifi` driver. Connecting to Azure IoT Hub requires MQTT over TLS 1.2
(`ECDHE-RSA-AES128-GCM-SHA256` cipher suite, port 8883).

Zephyr's Mbed TLS socket layer performs the TLS handshake in software over a plain TCP
socket offloaded to the ISM43362. Several bugs in the eswifi socket offload driver
prevented this from working. This document describes each bug, its symptoms, and the
applied fix.

All patches are against the eswifi driver in the Zephyr workspace at
`zephyr/drivers/wifi/eswifi/`.

---

## Bug 1 — `read_work` Disconnects TCP During TLS Handshake

**File:** `eswifi_socket.c`, function `eswifi_off_read_work()`

**Symptom:** `tls_rx` returns `ENOTCONN` (errno 128) — the TCP socket is disconnected
before the server's TLS response arrives.

**Root cause:** The background `read_work` polls the ISM43362 for incoming data via the
`R0` AT command with a 30 ms timeout. When there is no data yet (normal during a TLS
handshake — the server is still processing the ClientHello), `__read_data()` returns a
negative error code. The original driver unconditionally called `__stop_socket()` on any
read error, which sends `P6=0` to the module and drops the TCP connection.

**Fix:** Differentiate between the `net_context` path (which has a `recv_cb` callback)
and the socket offload path (where `recv_cb` is NULL). For the offload path, a read
timeout is not treated as a connection error — the work is simply rescheduled:

```c
len = __read_data(eswifi, 1460, &data);
if (len < 0) {
    if (socket->recv_cb) {
        /* net_context path: stop socket and send EOF */
        __stop_socket(eswifi, socket);
        ...
    }
    /* Socket offload path: just reschedule */
    net_pkt_unref(pkt);
    goto done;
}
```

---

## Bug 2 — `read_work` Discards Received Data for Offload Sockets

**File:** `eswifi_socket.c`, function `eswifi_off_read_work()`

**Symptom:** `tls_rx` always returns 0 (EOF / `MBEDTLS_ERR_SSL_CONN_EOF`, -0x7280) —
Mbed TLS never receives the server's response.

**Root cause:** When the ISM43362 module delivers data (len > 0), the original code only
passed it to the `recv_cb` callback. For socket offload sockets, `recv_cb` is NULL, so
the condition `!socket->recv_cb` was always true and the code jumped to `done:`,
discarding the data:

```c
/* Original — data discarded when recv_cb is NULL */
if (!len || !socket->recv_cb) {
    net_pkt_unref(pkt);
    goto done;
}
```

**Fix:** Separate the zero-length check from the callback check. For offload sockets,
put received data directly into the socket's FIFO so that `recv()` can read it:

```c
if (!len) {
    net_pkt_unref(pkt);
    goto done;
}
...
if (socket->recv_cb) {
    socket->recv_cb(socket->context, pkt, ...);
} else {
    /* Socket offload path: queue for recv() */
    k_fifo_put(&socket->fifo, pkt);
}
```

---

## Bug 3 — `recv()` Returns 0 Instead of -1/EAGAIN

**File:** `eswifi_socket_offload.c`, function `eswifi_socket_recv()`

**Symptom:** Non-blocking `recv()` returns 0 (EOF) when the FIFO is empty, instead of
-1 with `errno = EAGAIN`. Mbed TLS interprets 0 as connection closed.

**Root cause:** The `ret` variable is reused: first it stores the return value of
`k_work_reschedule_for_queue()` (which returns 1 on success), then the `done:` label
checks `if (ret) { len = 0; }`. When the EAGAIN path sets `len = -1` and jumps to
`done:`, the stale `ret = 1` overwrites `len` to 0:

```c
/* Original — ret=1 from reschedule overwrites len */
done:
    eswifi_unlock(eswifi);
    if (ret) {
        len = 0;  /* ← overwrites EAGAIN's len=-1 */
    }
    return len;
```

**Fix:** Remove the `ret`-based override. Handle `net_pkt_read` errors inline instead:

```c
if (net_pkt_read(pkt, buf, len)) {
    len = 0; /* read error */
}
...
done:
    eswifi_unlock(eswifi);
    return len;
```

---

## Bug 4 — Missing `F_GETFL` / `F_SETFL` ioctl Support

**File:** `eswifi_socket_offload.c`, function `eswifi_socket_ioctl()`

**Symptom:** `mqtt_connect()` fails with -22 (`EINVAL`) before the TLS handshake even
starts.

**Root cause:** Zephyr's TLS connect (`ztls_connect_ctx`) calls
`zsock_fcntl(sock, F_GETFL)` on the underlying TCP socket to check its blocking mode.
The eswifi ioctl handler has no case for `ZVFS_F_GETFL` or `ZVFS_F_SETFL`, so it falls
through to the default case which sets `errno = EINVAL`.

**Fix:** Handle both fcntl operations. The eswifi driver only supports blocking mode, so
`F_GETFL` returns 0 (no flags) and `F_SETFL` is a no-op:

```c
case ZVFS_F_GETFL:
    return 0; /* always blocking */
case ZVFS_F_SETFL:
    return 0; /* flags ignored */
```

Requires `#include <zephyr/sys/fdtable.h>` for the `ZVFS_F_*` constants.

---

## Bug 5 — `prev_pkt_rem` Not Cleared on Socket Open

**File:** `eswifi_socket_offload.c`, function `eswifi_socket_open()`

**Symptom:** After a connection retry (backoff → reconnect), `recv()` uses a stale
partial-packet pointer from the previous connection, returning garbage or 0.

**Root cause:** The socket slot is reused across connections, but `prev_pkt_rem` (which
tracks a partially consumed `net_pkt`) was not reset during socket initialization.

**Fix:** Clear `prev_pkt_rem` in `eswifi_socket_open()`:

```c
socket = &eswifi->socket[idx];
socket->prev_pkt_rem = NULL;
k_fifo_init(&socket->fifo);
...
```

---

## Configuration: Socket Dispatch Priority

**File:** `Source/prj.conf`

**Symptom:** `recv()` returns `ENOTCONN` (errno 128) because the TCP socket is created
by Zephyr's native socket handler instead of the eswifi offload driver.

**Root cause:** Zephyr's socket dispatch iterates handlers from the lowest priority
number to the highest (lower = checked first). Three handlers are relevant:

| Handler          | Priority | Accepts                      |
|------------------|----------|------------------------------|
| TLS (Mbed TLS)   | 45       | `IPPROTO_TLS_1_x`           |
| eswifi offload   | 50 (default) | `IPPROTO_TCP`, `IPPROTO_UDP` |
| Native sockets   | 50 (default) | `IPPROTO_TCP`, `IPPROTO_UDP` |

With both eswifi and native at priority 50, linker ordering determines which is checked
first. If the native handler wins, it creates a TCP socket using Zephyr's internal
TCP/IP stack — which has no connectivity (the network is offloaded to the ISM43362).

**Fix:** Set `CONFIG_NET_SOCKETS_OFFLOAD_PRIORITY=48`, placing eswifi between TLS (45)
and native (50):

```
TLS (45)  →  eswifi (48)  →  native (50)
```

- `IPPROTO_TLS_1_2`: TLS handler claims → Mbed TLS handles in software
- `IPPROTO_TCP`: TLS rejects → eswifi claims → ISM43362 handles TCP
- Native handler is never reached for TCP/UDP

---

## Configuration: Mbed TLS ECDHE Dependency Chain

**File:** `Source/prj.conf`

**Symptom:** TLS handshake fails with `-0x7280` (`MBEDTLS_ERR_SSL_CONN_EOF`) — the
server closes the connection because no common cipher suite exists.

**Root cause:** `CONFIG_MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED=y` has a Kconfig
dependency chain that is not automatically resolved:

```
ECDHE_RSA_ENABLED  depends on  ECDH_C  depends on  ECP_C
```

Without explicitly enabling `ECP_C` and `ECDH_C`, the Kconfig system silently ignores
the ECDHE setting. The build falls back to RSA-only key exchange, which Azure IoT Hub
does not accept.

**Fix:** Explicitly enable the full chain, plus the P-256 curve and NIST optimization:

```
CONFIG_MBEDTLS_ECP_C=y
CONFIG_MBEDTLS_ECDH_C=y
CONFIG_MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED=y
CONFIG_MBEDTLS_ECP_DP_SECP256R1_ENABLED=y
CONFIG_MBEDTLS_ECP_NIST_OPTIM=y
```

---

## Known Limitations

### Transient rx packet allocation failures

During the TLS handshake, the `read_work` may fail to allocate rx packets
(`"Cannot allocate rx packet"`). This is caused by peak memory usage during ECDHE key
exchange. The retry mechanism (100 ms reschedule) recovers automatically — the handshake
completes successfully after a few retries.

### RAM budget

The STM32L475 has 128 KB SRAM. The TLS stack (Mbed TLS heap: 22 KB, SSL buffers:
2 × 4 KB, thread stacks, ECC code) leaves minimal headroom. Key trade-offs:

| Resource                    | Size    | Notes                                |
|-----------------------------|---------|--------------------------------------|
| Mbed TLS heap               | 22 KB   | Minimum for ECDHE-P256 handshake     |
| TLS record buffers (in+out) | 8 KB    | 4096 each, Azure cert chain fits     |
| MQTT thread stack            | 6144 B  | ECDHE call stack depth               |
| System heap                  | 8192 B  | DNS alloc + net_pkt                  |

Reducing `MBEDTLS_HEAP_SIZE` below ~20 KB causes handshake allocation failures
(`-0x7F00`). Reducing `SSL_MAX_CONTENT_LEN` below 4096 may cause truncated TLS records.

### ISM43362 built-in TLS not usable

The ISM43362 module has built-in TLS support, but it does not support the ECDHE cipher
suites required by Azure IoT Hub. When the eswifi offload priority is set below the TLS
priority (making the module handle TLS), the handshake fails with
`"Simple context, failed to connect"`. This is why Mbed TLS must handle TLS in software,
with the ISM43362 providing only plain TCP transport.

### Certificate

The CA certificate (`DigiCert Global Root G2`) is stored in DER format in
`Source/include/iothub_ca_cert_DER.h`. Azure IoT Hub's certificate chain is:

```
DigiCert Global Root G2 (root, in firmware)
  └── MSFT RS256 CA-1 (intermediate, sent by server)
       └── *.azure-devices.net (leaf, sent by server)
```

If Azure rotates to a different root CA, the DER file must be updated.
