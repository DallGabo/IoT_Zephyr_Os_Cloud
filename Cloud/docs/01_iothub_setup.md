# Azure IoT Hub létrehozása és konfigurálása

## Mi az Azure IoT Hub?

Az Azure IoT Hub egy **managed cloud service**, amelynek feladata az IoT eszközök és a cloud között kommunikáció kezelése. Nem csupán egy MQTT broker — annál jóval több:

- **Device registry:** nyilvántartja az eszközöket, mindegyiknek egyedi identitása van
- **Üzenetfogadás:** az eszközök által küldött telemetria adatokat fogadja (device-to-cloud)
- **Biztonság:** minden eszköz külön hitelesített, nem lehet "névtelenül" csatlakozni
- **Üzenettovábbítás:** a beérkező üzeneteket Event Hub-kompatibilis endpointon keresztül lehet olvasni (ezt használja majd a Telegraf)

A mi esetünkben az IoT Hub váltja ki a korábban használt nyílt `test.mosquitto.org` MQTT brokert. A különbség:

| | test.mosquitto.org | Azure IoT Hub |
|---|---|---|
| Autentikáció | Nincs | SAS token / X.509 |
| TLS | Opcionális | Kötelező (port 8883) |
| Üzemeltetés | Harmadik fél, nem garantált | Microsoft SLA |
| Üzenetek olvasása | MQTT subscribe | Event Hub endpoint |

---

## 1. lépés — Resource Group létrehozása

A Resource Group egy logikai konténer Azure-ban, amely összefolja az összetartozó erőforrásokat. Érdemes minden projekthez külön Resource Group-ot létrehozni, mert így könnyen törölhető az összes erőforrás egyszerre.

1. Nyisd meg: [portal.azure.com](https://portal.azure.com)
2. Keresőbe: **Resource groups** → **Create**
3. Töltsd ki:
   - **Subscription:** a saját Azure subscriptionöd
   - **Resource group name:** `rg-iot-thesis`
   - **Region:** `Germany West Central` — az Azure for Students subscription policy ezen a régión engedélyezi az IoT Hub létrehozását
4. **Review + create** → **Create**

> **Megjegyzés:** Az Azure for Students subscription policy korlátozza az elérhető régiókat. West Europe és több más régió tiltott — `Germany West Central` működik.

---

## 2. lépés — IoT Hub létrehozása

1. Keresőbe: **IoT Hub** → **Create**
2. **Basics** fül:
   - **Subscription:** ugyanaz mint a Resource Group-nál
   - **Resource group:** `rg-iot-thesis`
   - **IoT hub name:** `iothub-thesis` *(egyedi névnek kell lennie globálisan)*
   - **Region:** ugyanaz mint a Resource Group

3. **Tier and scale** fül — itt fontos döntés van:

### IoT Hub szintek (Tier)

| Tier | Ár | Üzenet/nap | Mire jó |
|---|---|---|---|
| **Free (F1)** | $0 | 8 000 | Fejlesztés, thesis — **ezt válaszd** |
| Basic (B1) | ~$10/hó | 400 000 | Egyszerű production |
| Standard (S1) | ~$25/hó | 400 000 | Teljes funkció, cloud-to-device üzenet is |

> **Thesis-hez a Free tier tökéletes.** 8000 üzenet/nap, 2 másodpercenként 1 mérés esetén ez ~4000 üzenet/nap, bőven elég. Fontos: Free tierből **csak 1 db** lehet per Azure subscription.

4. **Tier:** `Free (F1)`, **Units:** `1`
5. **Review + create** → **Create**

A létrehozás 1-2 percet vesz igénybe.

---

## 3. lépés — Device regisztráció

Az IoT Hub-ban minden fizikai eszköznek regisztrálva kell lennie, mielőtt csatlakozhat. Ez a **device identity** — az IoT Hub tudja, hogy ki csatlakozik, és el tudja utasítani az ismeretlen eszközöket.

1. Nyisd meg a létrehozott IoT Hub-ot
2. Bal oldali menü: **Device management** → **Devices** → **Add Device**
3. Töltsd ki:
   - **Device ID:** `stm32l475` *(ez lesz az eszköz neve, szabadon választható)*
   - **Authentication type:** `Symmetric key` — ezt választjuk most
   - **Auto-generate keys:** ✅ bekapcsolva
   - **Connect this device to an IoT hub:** `Enable`
4. **Save**

### Autentikációs módszerek magyarázata

**Symmetric key (SAS token)** — ezt használjuk:
- Az IoT Hub generál egy **Primary Key**-t az eszközhöz
- Ebből a kulcsból a firmware egy időkorlátozott **SAS tokent** generál
- A token az MQTT `password` mezőjébe kerül
- Egyszerűbb implementáció, fejlesztéshez megfelelő

**X.509 tanúsítvány** — production-ban jobb:
- PKI-alapú, tanúsítványt kell generálni és feltölteni
- Nem jár le automatikusan (a SAS token igen)
- Komplikáltabb firmware oldali implementáció

> A SAS token **lejárati ideje** egy fontos szempont — a firmware-ben ezt kezelni kell majd. Thesishez elegendő egy hosszú lejáratú tokent (pl. 1 év) hardcode-olni.

---

## 4. lépés — Connection string-ek begyűjtése

Két különböző connection stringre lesz szükségünk. Érdemes ezeket most egy biztonságos helyre (pl. egy lokális, nem commitolt szövegfájlba) kimásolni.

---

### A) Device connection string (firmware-hez)

Ez az adat azonosítja az eszközt az IoT Hub felé — tartalmazza a broker címét, az eszköz nevét és a titkos kulcsot.

**Navigáció:**
1. IoT Hub oldalán bal menü: **Device management** → **Devices**
2. Kattints a listában a `stm32l475` nevű eszközre
3. Megnyílik az eszköz részletes oldala
4. Keresd a **Primary connection string** mezőt
5. A mező végén lévő **másolás ikonra** kattints

A kimásolt string így néz ki:
```
HostName=iothub-thesis.azure-devices.net;DeviceId=stm32l475;SharedAccessKey=abc123...==
```

Három részből áll:
- `HostName` → ez lesz a firmware MQTT broker címe (`iothub-thesis.azure-devices.net`)
- `DeviceId` → az MQTT client ID (`stm32l475`)
- `SharedAccessKey` → titkos kulcs, amiből SAS token generálódik autentikációhoz

> **Fontos:** Ez egy titkos adat — ne commitold a repóba, ugyanúgy mint a Wi-Fi jelszót.

---

### B) Event Hub-compatible endpoint connection string (Telegraf-hoz)

Az IoT Hub-ba beérkező üzeneteket nem lehet egyszerű MQTT subscribe-bal olvasni — ez szándékos biztonsági design. Ehelyett az IoT Hub egy **Event Hub-kompatibilis endpointot** biztosít, amelyen keresztül más szolgáltatások (pl. Telegraf) olvashatják a beérkező üzeneteket.

Képzeld el úgy, mint egy postafiókot: az eszköz bedobja az üzenetet az IoT Hub-ba (MQTT), a Telegraf pedig a postafiók másik oldalán kiveszi (Event Hub).

**Navigáció:**
1. IoT Hub oldalán bal menü: **Hub settings** → **Built-in endpoints**
2. Az oldalon az **Event Hub compatible endpoint** szekciót keresd
3. Itt két adatot kell feljegyezni:
   - **Event Hub-compatible name** — egy automatikusan generált név (pl. `iothub-thesis`), ezt a Telegraf konfigban használjuk
   - **Event Hub-compatible endpoint** mező alatt kattints a **connection string** linkre vagy a másolás ikonra

A kimásolt string így néz ki:
```
Endpoint=sb://ihsuprodbyres123.servicebus.windows.net/;SharedAccessKeyName=iothubowner;SharedAccessKey=xyz...=;EntityPath=iothub-thesis
```

> Ez a connection string a Telegraf `telegraf.conf` fájlba kerül majd — ez alapján fog csatlakozni az IoT Hub-hoz és olvasni a beérkező üzeneteket.

---

## 5. lépés — Ellenőrzés

Mielőtt továbblépünk, ellenőrizzük, hogy az IoT Hub helyesen van beállítva.

### MQTT Explorer-rel tesztelés (opcionális, de ajánlott)

Az [MQTT Explorer](http://mqtt-explorer.com/) ingyenes eszközzel szimulálhatod az eszközt:

**Kapcsolat beállításai:**
- Protocol: `mqtt://`
- Host: `iothub-thesis.azure-devices.net`
- Port: `8883`
- TLS: ✅
- Username: `iothub-thesis.azure-devices.net/stm32l475/?api-version=2021-04-12`
- Password: SAS token (generálható az Azure Portal **"Generate SAS token"** funkciójával a device oldalán)
- Client ID: `stm32l475`

**Publish topic:** `devices/stm32l475/messages/events/`

Ha az üzenet megjelenik az IoT Hub **Overview** oldalán a **Messages received** számlálóban, minden rendben van.

---

## Összefoglalás — mit szereztünk

| Adat | Hol kell | Hol találod |
|---|---|---|
| IoT Hub hostname | Firmware, Telegraf | `iothub-thesis.azure-devices.net` |
| Device connection string | Firmware | Device → Primary connection string |
| Event Hub endpoint | Telegraf | Built-in endpoints → Connection string |
| Device ID | Firmware, MQTT topic | `stm32l475` |

---

## Következő lépés

→ [Azure VM provisioning és Docker telepítés](02_vm_setup.md)
