#!/bin/sh
# Builds the password file from .env on every start, copies the ACL, then runs the broker.
set -eu
: "${DEVICE_ID:?missing in .env}"
: "${MQTT_DEVICE_PASSWORD:?missing in .env}"
: "${MQTT_INGEST_PASSWORD:?missing in .env}"

PASSWD=/mosquitto/data/passwd
mosquitto_passwd -c -b "$PASSWD" ingest "$MQTT_INGEST_PASSWORD"
mosquitto_passwd -b "$PASSWD" "$DEVICE_ID" "$MQTT_DEVICE_PASSWORD"
# Mosquitto wants both files private to its own user; the mounted config folder is read-only.
cp /mosquitto/config/acl /mosquitto/data/acl
chown mosquitto:mosquitto "$PASSWD" /mosquitto/data/acl
chmod 0700 "$PASSWD" /mosquitto/data/acl

exec /docker-entrypoint.sh /usr/sbin/mosquitto -c /mosquitto/config/mosquitto.conf
