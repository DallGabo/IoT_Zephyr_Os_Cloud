# Cloud Infrastruktúra

## Áttekintés

Ez a könyvtár tartalmazza az IoT telemetriai rendszer cloud-oldali infrastruktúráját. A rendszer az STM32L475 mikrovezérlőről érkező szenzor adatokat (hőmérséklet, páratartalom, légnyomás) fogadja, tárolja és vizualizálja.

---

## Architekturális döntések

### Miért Azure IoT Hub?

Az eszköz és a cloud közötti kommunikáció belépési pontjaként az **Azure IoT Hub** managed service-t választottuk a self-hosted Mosquitto MQTT broker helyett. Az indokok:

- **Device-szintű autentikáció:** Minden eszköz egyedi identitással rendelkezik az IoT Hub-ban (SAS token vagy X.509 tanúsítvány). Self-hosted broker esetén ezt manuálisan kellene megoldani.
- **TLS titkosítás alapértelmezetten:** Az IoT Hub kizárólag TLS-en (port 8883) fogad kapcsolatot, ellentétben a nyílt `test.mosquitto.org` megoldással.
- **Managed service:** Microsoft felügyeli az elérhetőséget, skálázhatóságot és a biztonságot — ezeket nem kell saját magunk üzemeltetni.
- **Ipari standard:** Az Azure IoT Hub széles körben használt megoldás ipari IoT rendszerekben.

A firmware oldalán ez a váltás módosítást igényel: MQTT broker cím, port (1883 → 8883), TLS konfiguráció és SAS token alapú autentikáció bevezetése a `mqtt_client_if.c` fájlban.

### Miért Docker Compose?

Az adatfeldolgozási és vizualizációs réteg (Telegraf, InfluxDB, Grafana) Docker Compose alapú konténerizált környezetben fut egy Azure VM-en. Az indokok:

- **Reprodukálhatóság:** Az infrastruktúra kódként van definiálva (`docker-compose.yml`). Bármely VM-en egyetlen paranccsal (`docker compose up -d`) elindítható, konfigurációs különbségek nélkül.
- **Hordozhatóság:** A stack Azure VM-ről bármely más cloud providerre vagy lokális szerverre áthelyezhető változtatás nélkül.
- **Verziókövetés:** Az egész infrastruktúra definíciója a Git repóban van, visszaállítható és dokumentált.
- **Izoláció:** A szolgáltatások egymástól és a host rendszertől izoláltan futnak.

### Miért nem Kubernetes/AKS?

Single-device IoT rendszer esetén a Kubernetes overhead (cluster management, pod scheduling, service mesh) nem indokolt. Docker Compose elegendő komplexitást biztosít a célhoz, miközben átláthatóbb és könnyebben dokumentálható.

---

## A stack komponensei

```
STM32L475
    │
    │ MQTT over TLS (port 8883)
    ▼
Azure IoT Hub                    ← Managed Azure service
    │
    │ Event Hub-compatible endpoint
    ▼
Telegraf                         ┐
    │                            │
    │ HTTP (InfluxDB Line Proto)  │ Docker Compose
    ▼                            │ (Azure VM B1s)
InfluxDB 2.x                     │
    │                            │
    │ Flux query                 │
    ▼                            │
Grafana                          ┘
```

| Komponens | Szerepe |
|-----------|---------|
| **Azure IoT Hub** | MQTT belépési pont, device autentikáció, TLS |
| **Telegraf** | IoT Hub Event Hub endpoint → InfluxDB bridge |
| **InfluxDB 2.x** | Time-series adattárolás |
| **Grafana** | Vizualizáció, dashboard, alerting |

---

## Könyvtárstruktúra

```
Cloud/
├── docker-compose.yml       # Szolgáltatások definíciója
├── .env.example             # Szükséges környezeti változók (sablon)
├── telegraf/
│   └── telegraf.conf        # Telegraf konfiguráció
└── grafana/
    └── provisioning/        # Dashboard és datasource konfiguráció (opcionális)
```

---

## Telepítési lépések

> Részletes leírás az egyes lépéseknél.

1. [Azure IoT Hub létrehozása és device regisztráció](docs/01_iothub_setup.md)
2. [Azure VM provisioning és Docker telepítés](docs/02_vm_setup.md)
3. [Docker Compose stack elindítása](docs/03_stack_setup.md)
4. [Grafana dashboard konfigurálása](docs/04_grafana_setup.md)
5. [Firmware módosítások (TLS + SAS auth)](docs/05_firmware_changes.md)
