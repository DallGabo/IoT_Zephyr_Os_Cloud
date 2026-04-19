# Docker Compose Stack Indítás

## Előfeltételek

- Azure VM fut, Docker telepítve ([02_vm_setup.md](02_vm_setup.md))
- IoT Hub létrehozva, Event Hub connection string begyűjtve ([01_iothub_setup.md](01_iothub_setup.md))

---

## 1. lépés — Fájlok feltöltése a VM-re

A lokális gépről az `scp` paranccsal töltsd fel a Cloud könyvtár tartalmát a VM-re:

```bash
scp -i ~/vm-iot-thesis_key.pem -r Cloud/* azureuser@<VM_IP>:~/iot-stack/
```

Vagy SSH-n belépve klónozd a repót:

```bash
git clone <repo_url> ~/repo
cp -r ~/repo/Cloud/* ~/iot-stack/
```

A VM-en a következő struktúrának kell lennie:

```
~/iot-stack/
├── docker-compose.yml
├── .env
├── telegraf/
│   └── telegraf.conf
└── Makefile
```

---

## 2. lépés — `.env` fájl létrehozása

A `.env.example` sablon alapján hozd létre a tényleges `.env` fájlt:

```bash
cd ~/iot-stack
cp .env.example .env
nano .env
```

Töltsd ki a három értéket:

| Változó | Honnan | Példa |
|---------|--------|-------|
| `EVENTHUB_CONNECTION_STRING` | IoT Hub → Built-in endpoints → Event Hub-compatible endpoint | `Endpoint=sb://...;EntityPath=...` |
| `INFLUXDB_TOKEN` | Szabadon választható | `my-secret-token-123` |
| `INFLUXDB_PASSWORD` | Szabadon választható | `my-influx-pass` |
| `GRAFANA_PASSWORD` | Szabadon választható | `my-grafana-pass` |

> **Fontos:** Az `EVENTHUB_CONNECTION_STRING` végén az `EntityPath=...` rész kötelező. Enélkül a Telegraf nem tud csatlakozni.

---

## 3. lépés — Stack indítás

```bash
cd ~/iot-stack
docker compose up -d
```

Első indításkor a Docker letölti az image-eket (telegraf, influxdb, grafana). Ez 2-5 percet vehet igénybe.

Ellenőrzés:

```bash
docker compose ps
```

Elvárt kimenet — mindhárom service `Up` státuszban:

```
NAME         SERVICE     STATUS
telegraf-1   telegraf    Up
influxdb-1   influxdb   Up
grafana-1    grafana    Up
```

---

## 4. lépés — Ellenőrzés

### Telegraf logok

```bash
docker compose logs telegraf --tail 20
```

Ha a Telegraf csatlakozik az Event Hub-hoz, a logban nincs hibaüzenet. A beérkező üzeneteket nem loggolja — ez normális.

### InfluxDB

Böngészőben: `http://<VM_IP>:8086`

Belépés: `admin` / az `.env`-ben beállított `INFLUXDB_PASSWORD`

**Data Explorer** → **telemetry** bucket → ha a board publishol, a `temp`, `humidity`, `pressure` mezőkben kell adatot látnod.

### Grafana

Böngészőben: `http://<VM_IP>:3000`

Belépés: `admin` / az `.env`-ben beállított `GRAFANA_PASSWORD`

→ Folytatás: [Grafana dashboard konfigurálása](04_grafana_setup.md)

---

## Hasznos parancsok

A `Makefile` gyors parancsokat biztosít:

| Parancs | Hatás |
|---------|-------|
| `make start` | `docker compose up -d` |
| `make stop` | `docker compose down` |
| `make restart` | Stop + start |
| `make logs` | Élő log stream |
| `make status` | Service-ek állapota |
| `make clean` | Stop + volume-ok törlése (adatvesztés!) |

---

## Hibaelhárítás

### Telegraf nem kap adatot

1. Ellenőrizd az `.env`-ben az `EVENTHUB_CONNECTION_STRING`-et — az `EntityPath` kötelező
2. Ellenőrizd, hogy a board tényleg publishol-e (soros log)
3. Azure Portal → IoT Hub → Overview → **Device to cloud messages** számláló nő-e
4. `docker compose restart telegraf` — újraindítás segíthet ha a consumer group offset elcsúszott

### InfluxDB üres

1. Telegraf logok: `docker compose logs telegraf --tail 30`
2. A `telegraf.conf`-ban a JSON mezőnevek (`temp`, `humidity`, `pressure`) meg kell egyezzenek a firmware által küldött mezőnevekkel

### Port nem elérhető

Az Azure VM Network settings-ben nyisd meg a szükséges portokat:
- 3000 (Grafana)
- 8086 (InfluxDB — opcionális, fejlesztéshez)
