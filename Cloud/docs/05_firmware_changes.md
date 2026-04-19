# Firmware Módosítások — TLS és Azure IoT Hub

## Áttekintés

A firmware-t a nyílt `test.mosquitto.org` MQTT brokerről Azure IoT Hub-ra kellett átállítani. Ez a következő változásokat igényelte:

1. TLS 1.2 bevezetése (port 1883 → 8883)
2. SAS token alapú autentikáció
3. Azure-specifikus MQTT topic és username formátum
4. CA tanúsítvány beégetése a firmware-be
5. Zephyr eswifi driver patchek a TLS socket offload működéséhez

---

## Konfiguráció fájlok

### `Source/include/iothub_config.h`

Az Azure IoT Hub kapcsolati paramétereit tartalmazza:

```c
#define IOTHUB_HOSTNAME      "iothub-thesis.azure-devices.net"
#define IOTHUB_DEVICE_ID     "stm32l475"
#define IOTHUB_PORT          8883
#define IOTHUB_MQTT_USERNAME "iothub-thesis.azure-devices.net/stm32l475/?api-version=2021-04-12"
#define IOTHUB_SAS_TOKEN     "SharedAccessSignature sr=...&sig=...&se=..."
#define IOTHUB_TELEMETRY_TOPIC "devices/stm32l475/messages/events/"
#define IOTHUB_TLS_SEC_TAG   1
```

| Mező | Leírás |
|------|--------|
| `HOSTNAME` | Az IoT Hub FQDN-je |
| `DEVICE_ID` | Az IoT Hub-ban regisztrált eszköz neve |
| `PORT` | 8883 — MQTT over TLS |
| `MQTT_USERNAME` | Azure IoT Hub MQTT username formátum: `{hostname}/{device_id}/?api-version=2021-04-12` |
| `SAS_TOKEN` | Időkorlátozott hitelesítő token (az MQTT password mezőbe kerül) |
| `TELEMETRY_TOPIC` | Azure IoT Hub device-to-cloud üzenet topic |
| `TLS_SEC_TAG` | Zephyr TLS credential tag (a CA cert azonosítója) |

### `Source/include/iothub_ca_cert_DER.h`

A DigiCert Global Root G2 CA tanúsítvány DER (bináris) formátumban. Ez a root CA, amellyel az Azure IoT Hub TLS tanúsítványlánca ellenőrizhető:

```
DigiCert Global Root G2 (root, firmware-ben)
  └── MSFT RS256 CA-1 (intermediate, szerver küldi)
       └── *.azure-devices.net (leaf, szerver küldi)
```

DER formátumot használunk PEM helyett, mert:
- Nem kell PEM parser (kevesebb kód és RAM)
- `tls_credential_add()` közvetlenül DER-t fogad

---

## `prj.conf` — TLS és Mbed TLS konfiguráció

### TLS alap

```
CONFIG_NET_SOCKETS_SOCKOPT_TLS=y
CONFIG_TLS_CREDENTIALS=y
CONFIG_MQTT_LIB_TLS=y
```

### Mbed TLS

```
CONFIG_MBEDTLS=y
CONFIG_MBEDTLS_ENABLE_HEAP=y
CONFIG_MBEDTLS_HEAP_SIZE=22000
CONFIG_MBEDTLS_TLS_VERSION_1_2=y
CONFIG_MBEDTLS_SERVER_NAME_INDICATION=y
CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN=4096
CONFIG_MBEDTLS_HAVE_TIME_DATE=n
```

| Beállítás | Érték | Indoklás |
|-----------|-------|----------|
| Heap size | 22 KB | Minimum az ECDHE P-256 handshake-hez |
| SSL content length | 4096 | Azure cert chain belefér |
| Time/date | kikapcsolva | RAM spórolás, cert lejárat nem ellenőrizzük |
| SNI | bekapcsolva | Azure IoT Hub megköveteli |

### Cipher suite — ECDHE-RSA-AES128-GCM-SHA256

Azure IoT Hub ezt a cipher suite-ot igényli. A Kconfig dependency chain **explicit** engedélyezést követel:

```
CONFIG_MBEDTLS_ECP_C=y                              # Elliptic Curve alapmodul
CONFIG_MBEDTLS_ECDH_C=y                              # ECDH key exchange
CONFIG_MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED=y       # ECDHE-RSA cipher suite
CONFIG_MBEDTLS_CIPHER_GCM_ENABLED=y                   # AES-GCM mód
CONFIG_MBEDTLS_ECP_DP_SECP256R1_ENABLED=y             # P-256 görbe
CONFIG_MBEDTLS_ECP_NIST_OPTIM=y                       # NIST görbe optimalizáció
CONFIG_MBEDTLS_RSA_C=y                                # RSA (cert verification)
```

> **Fontos:** Az `ECP_C` és `ECDH_C` nélkül a Kconfig csendben ignorálja az `ECDHE_RSA_ENABLED` beállítást — a build RSA-only cipher suite-tal készül el, amit Azure nem fogad el.

### Socket dispatch priority

```
CONFIG_NET_SOCKETS_OFFLOAD_PRIORITY=48
```

A Zephyr socket dispatch alacsonyabb számot ellenőriz először:
- **45** — TLS (Mbed TLS): IPPROTO_TLS_1_2 socketeket kezeli
- **48** — eswifi offload: IPPROTO_TCP/UDP socketeket kezeli
- **50** — natív Zephyr sockets: soha nem éri el a TCP-t

Enélkül a natív socket handler (50) és az eswifi offload (50) azonos prioritáson van — a linker sorrend dönti el melyik kap TCP socketeket. Ha a natív handler kap, a socket nem tud a Wi-Fi modulon keresztül kommunikálni.

---

## Firmware kódváltozások

### `mqtt_client_if.c`

A TLS inicializáció a `mqtt_if_init()` függvényben:

```c
#if defined(CONFIG_MQTT_LIB_TLS)
    tls_credential_add(IOTHUB_TLS_SEC_TAG,
                       TLS_CREDENTIAL_CA_CERTIFICATE,
                       iothub_ca_cert,
                       sizeof(iothub_ca_cert));

    ctx->client.transport.type = MQTT_TRANSPORT_SECURE;
    ctx->client.transport.tls.config.peer_verify = TLS_PEER_VERIFY_REQUIRED;
    ctx->client.transport.tls.config.sec_tag_list = sec_tags;
    ctx->client.transport.tls.config.sec_tag_count = ARRAY_SIZE(sec_tags);
    ctx->client.transport.tls.config.hostname = ctx->host;
#endif
```

### `mqtt_thread.c`

Az MQTT context az `iothub_config.h` értékeivel:

```c
mqtt_client_if_ctx_t ctx = {
    .host = IOTHUB_HOSTNAME,
    .port = IOTHUB_PORT,
    .user_name = IOTHUB_MQTT_USERNAME,
    .password = IOTHUB_SAS_TOKEN
};
```

---

## JSON telemetria formátum

A `telemetry_codec.c` az alábbi JSON-t állítja elő:

```json
{
  "seq": 42,
  "uptime_ms": 84000,
  "valid_mask": 7,
  "temp": 24.50,
  "humidity": 45.20,
  "pressure": 1013.25
}
```

| Mező | Típus | Leírás |
|------|-------|--------|
| `seq` | uint | Sorszám |
| `uptime_ms` | uint | Rendszeridő ms-ben |
| `valid_mask` | uint | Bitmask: bit0=temp, bit1=humidity, bit2=pressure |
| `temp` | float | Hőmérséklet (°C) — csak ha valid_mask bit0 |
| `humidity` | float | Páratartalom (%) — csak ha valid_mask bit1 |
| `pressure` | float | Légnyomás (hPa) — csak ha valid_mask bit2 |

> A Telegraf `telegraf.conf`-ban a mezőneveknek meg kell egyezniük: `temp` (nem `temperature`).

---

## Eswifi Driver Patchek

A Zephyr eswifi driver több hibát tartalmaz, amelyek megakadályozzák a Mbed TLS socket offload működését. A patchek részletes leírása:

→ [eswifi_tls_driver_patches.md](../../Documentation/Software/eswifi_tls_driver_patches.md)
