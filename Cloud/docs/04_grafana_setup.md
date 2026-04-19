# Grafana Dashboard Konfigurálása

## Előfeltételek

- Docker Compose stack fut ([03_stack_setup.md](03_stack_setup.md))
- InfluxDB-ben van adat (a board publishol, Telegraf feldolgozza)

---

## 1. lépés — Belépés

Böngészőben: `http://<VM_IP>:3000`

- **Username:** `admin`
- **Password:** az `.env`-ben beállított `GRAFANA_PASSWORD`

---

## 2. lépés — InfluxDB Data Source hozzáadása

1. Bal menü → **Connections** → **Data sources** → **Add data source**
2. Válaszd: **InfluxDB**
3. Beállítások:

| Mező | Érték |
|------|-------|
| Query language | **Flux** |
| URL | `http://influxdb:8086` |
| Organization | `thesis` |
| Token | az `.env`-beli `INFLUXDB_TOKEN` |
| Default bucket | `telemetry` |

4. **Save & Test** → "datasource is working" üzenetet kell látnod

> **Megjegyzés:** A URL `influxdb` (nem `localhost`), mert a Grafana a Docker hálózaton keresztül éri el az InfluxDB-t a service nevén.

---

## 3. lépés — Dashboard létrehozása

1. Bal menü → **Dashboards** → **New** → **New dashboard**
2. **Add visualization** → válaszd az **influxdb** data source-t

### Hőmérséklet panel

Query (Flux):

```flux
from(bucket: "telemetry")
  |> range(start: v.timeRangeStart, stop: v.timeRangeStop)
  |> filter(fn: (r) => r._measurement == "telemetry" and r._field == "temp")
```

Panel beállítások:
- **Title:** `Temperature`
- **Unit:** Celsius (°C) — jobb oldali Panel options → Standard options → Unit → Temperature → Celsius
- **Visualization:** Time series (alapértelmezett)

### Páratartalom panel

**Add visualization** → új panel:

```flux
from(bucket: "telemetry")
  |> range(start: v.timeRangeStart, stop: v.timeRangeStop)
  |> filter(fn: (r) => r._measurement == "telemetry" and r._field == "humidity")
```

- **Title:** `Humidity`
- **Unit:** Percent (0-100) → Misc → Percent (0-100)

### Légnyomás panel

**Add visualization** → új panel:

```flux
from(bucket: "telemetry")
  |> range(start: v.timeRangeStart, stop: v.timeRangeStop)
  |> filter(fn: (r) => r._measurement == "telemetry" and r._field == "pressure")
```

- **Title:** `Pressure`
- **Unit:** Pressure → Hectopascal (hPa)

---

## 4. lépés — Dashboard mentés

1. Jobb felső sarok → **Save dashboard** (floppy ikon)
2. **Dashboard name:** `IoT Telemetry`
3. **Save**

---

## 5. lépés — Időtartomány és frissítés

- Jobb felső sarokban állítsd az időtartományt: **Last 30 minutes** vagy **Last 1 hour**
- Auto-refresh: a refresh ikon melletti dropdown → **10s** vagy **30s**

Ezzel a dashboard élőben mutatja a board-ról érkező szenzor adatokat.

---

## Opcionális — Stat panelek (aktuális értékek)

A grafikonok mellé hozzáadhatsz **Stat** típusú paneleket, amelyek az utolsó mért értéket mutatják nagy számként:

1. **Add visualization** → Visualization type: **Stat**
2. Ugyanaz a query mint a Time series panelnél
3. **Value options → Calculation:** `Last`

Ez hasznos egy gyors áttekintéshez: pl. "most 24.5 °C, 42% páratartalom, 1013 hPa".

---

## Eredmény

A kész dashboard 3 (vagy 6, stat panelekkel) panelből áll:

```
┌──────────────────┬──────────────────┬──────────────────┐
│  Temperature     │  Humidity        │  Pressure        │
│  [time series]   │  [time series]   │  [time series]   │
├──────────────────┼──────────────────┼──────────────────┤
│  24.5 °C         │  42.1 %          │  1013.2 hPa      │
│  [stat]          │  [stat]          │  [stat]          │
└──────────────────┴──────────────────┴──────────────────┘
```
