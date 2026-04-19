#!/bin/bash
# deploy.sh - IoT stack telepítése friss Ubuntu VM-re
# Használat: bash deploy.sh

set -e

echo "=== IoT Stack Deploy ==="

# Docker telepítés
echo "[1/4] Docker telepítése..."
curl -fsSL https://get.docker.com | sudo sh
sudo usermod -aG docker "$USER"

# Könyvtárstruktúra
echo "[2/4] Könyvtárstruktúra létrehozása..."
mkdir -p ~/iot-stack/telegraf

# Fájlok másolása
echo "[3/4] Konfigurációs fájlok másolása..."
cp docker-compose.yml ~/iot-stack/docker-compose.yml
cp telegraf/telegraf.conf ~/iot-stack/telegraf/telegraf.conf

echo ""
echo ">>> Hozd létre a .env fájlt a .env.example alapján:"
echo "    cp .env.example ~/iot-stack/.env"
echo "    nano ~/iot-stack/.env"
echo ""
read -p "Megvan a .env fájl? (y/n): " confirm
if [ "$confirm" != "y" ]; then
  echo "Megszakítva. Töltsd ki a .env fájlt, majd futtasd újra."
  exit 1
fi

# Stack indítása
echo "[4/4] Stack indítása..."
cd ~/iot-stack
docker compose up -d

echo ""
echo "=== Deploy kész ==="
docker compose ps
