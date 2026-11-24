#!/bin/sh
# Creates .env with random passwords, then prints what goes into the firmware's secrets.h.
# Usage: ./setup.sh [existing 64-hex device key]   (pass the key already in secrets.h to keep it)
set -eu
cd "$(dirname "$0")"

if [ ! -f .env ]; then
  device_key="${1:-$(openssl rand -hex 32)}"
  if [ "$(printf %s "$device_key" | tr -d '0-9a-fA-F' | wc -c)" -ne 0 ] || [ "${#device_key}" -ne 64 ]; then
    echo "The device key must be 64 hex characters." >&2
    exit 1
  fi
  random_password() { openssl rand -hex 16; }
  umask 077
  cat > .env <<ENV
DEVICE_ID=sd01
DEVICE_KEYS=sd01:$device_key
MQTT_DEVICE_PASSWORD=$(random_password)
MQTT_INGEST_PASSWORD=$(random_password)
POSTGRES_PASSWORD=$(random_password)
GRAFANA_DB_PASSWORD=$(random_password)
GRAFANA_ADMIN_PASSWORD=$(random_password)
ENV
  echo "Created .env"
else
  echo ".env already exists, leaving it as is"
fi

. ./.env
lan_ip=$(ipconfig getifaddr en0 2>/dev/null || hostname -I 2>/dev/null | awk '{print $1}' || true)
mqtt_host=${lan_ip:-YOUR_LAPTOP_IP}
device_key=${DEVICE_KEYS#*:}

cat <<INFO

Put these in the firmware's src/secrets.h:
  #define MQTT_HOST "$mqtt_host"
  #define MQTT_PORT 1883
  #define MQTT_USER "$DEVICE_ID"
  #define MQTT_PASSWORD "$MQTT_DEVICE_PASSWORD"
  #define DEVICE_HMAC_KEY_HEX "$device_key"

MQTT_HOST is this computer's address on its current Wi-Fi. Join the phone hotspot first, then run this again.
Grafana: http://localhost:3000  user: admin  password: $GRAFANA_ADMIN_PASSWORD
INFO