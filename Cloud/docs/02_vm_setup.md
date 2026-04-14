# VM Provisioning és Docker telepítés

## Infrastruktúra döntés

A feldolgozási stack (Telegraf, InfluxDB, Grafana) **Azure VM B2s**-en fut, ugyanazon az Azure subscriptionön mint az IoT Hub.

```
Azure IoT Hub (managed)  →  Azure VM B2s
      [Azure]                  [Telegraf + InfluxDB + Grafana]
```

**Költségstratégia:** A VM **stop/deallocate** állapotban van amikor nem használjuk — leállított VM-ért csak a tárhelyért számláz az Azure (~$1-2/hó). Fejlesztéskor és bemutatókor indul el, utána leáll. A $100 Azure kredit így elegendő a thesis teljes időtartamára.

---

## 1. lépés — VM létrehozása az Azure Portalon

1. Azure Portal → keresőbe: **Virtual machines** → **Create** → **Azure virtual machine**
2. **Basics** fül:
   - **Resource group:** `rg-iot-thesis`
   - **Virtual machine name:** `vm-iot-thesis`
   - **Region:** `West Europe`
   - **Availability options:** `No infrastructure redundancy required`
   - **Security type:** `Standard`
   - **Image:** `Ubuntu Server 22.04 LTS`
   - **Size:** `B2s` (2 vCPU, 4 GB RAM)
   - **Authentication type:** `SSH public key`
   - **Username:** `azureuser`
   - **SSH public key source:** `Generate new key pair`
3. **Review + create** → **Create**
4. Létrehozáskor felugrik egy ablak: **Download private key and create resource** — töltsd le a `.pem` fájlt, biztonságos helyre mentsd

---

## 2. lépés — Hálózati portok megnyitása

A VM létrehozása után meg kell nyitni a szükséges portokat.

1. Azure Portal → nyisd meg a `vm-iot-thesis` VM-et
2. Bal menü: **Networking** → **Network settings**
3. **Add inbound port rule** — add hozzá ezeket sorban:

| Port | Protokoll | Forrás | Mire kell |
|------|-----------|--------|-----------|
| 3000 | TCP | 0.0.0.0/0 | Grafana dashboard |
| 8086 | TCP | 0.0.0.0/0 | InfluxDB API (opcionális, fejlesztéshez) |

> **Megjegyzés:** Az InfluxDB port (8086) csak fejlesztés közben szükséges. Production-ban érdemes lezárni és csak Grafana-n (3000) keresztül elérni.

---

## 3. lépés — SSH kapcsolódás a VM-hez

**VM IP cím:** Azure Portal → `vm-iot-thesis` → **Overview** → **Public IP address**

**Windows PowerShell / Terminal:**
```bash
ssh -i "C:\Users\<felhasználónév>\vm-iot-thesis_key.pem" azureuser@<VM_PUBLIC_IP>
```

### Jogosultság hiba esetén (Windows)

A `.pem` fájlt érdemes a home mappába másolni (G: meghajtón az ACL kezelése problémás):

```powershell
copy "G:\...\vm-iot-thesis_key.pem" "C:\Users\<felhasználónév>\vm-iot-thesis_key.pem"
icacls "C:\Users\<felhasználónév>\vm-iot-thesis_key.pem" /inheritance:r
icacls "C:\Users\<felhasználónév>\vm-iot-thesis_key.pem" /remove "NT AUTHORITY\Authenticated Users"
icacls "C:\Users\<felhasználónév>\vm-iot-thesis_key.pem" /grant:r "<felhasználónév>:R"
```

---

## 4. lépés — Docker telepítés

SSH-n belépve a VM-re:

```bash
# Csomagok frissítése
sudo apt update && sudo apt upgrade -y

# Docker telepítése (hivatalos script)
curl -fsSL https://get.docker.com | sudo sh

# azureuser hozzáadása a docker csoporthoz (sudo nélküli docker használathoz)
sudo usermod -aG docker azureuser

# Kilépés és visszalépés hogy a csoporttagság érvényes legyen
exit
```

Visszalépés után ellenőrzés:
```bash
docker --version
docker compose version
```

Mindkét parancsnak verziószámot kell visszaadnia.

---

## VM leállítása (stop/deallocate)

Ha nem használod a VM-et, mindig állítsd le:

**Azure Portal → `vm-iot-thesis` → Stop**

> A leállított VM-ért Azure csak a tárhelyért számláz (~$1-2/hó), a compute kapacitásért nem. Fejlesztés után mindig állítsd le.

---

## Következő lépés

→ [Docker Compose stack elindítása](03_stack_setup.md)
