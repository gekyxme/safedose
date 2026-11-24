// Copy this file to secrets.h and fill it in. secrets.h is git-ignored: never commit it.
#pragma once

#define WIFI_SSID "your-wifi-name"
#define WIFI_PASSWORD "your-wifi-password"

// MQTT broker (Mosquitto on your home server, or its Tailscale IP)
#define MQTT_HOST "192.168.1.50"
#define MQTT_PORT 1883
#define MQTT_USER ""
#define MQTT_PASSWORD ""

// Set to 1 once the broker has TLS (port 8883) and paste its CA certificate below.
#define MQTT_USE_TLS 0
#define MQTT_CA_CERT ""

// 32-byte key shared with the server, as 64 hex characters. Generate one with:
//   python3 -c "import secrets; print(secrets.token_hex(32))"
// Temporary stand-in for ATECC608A signing (see README).
#define DEVICE_HMAC_KEY_HEX "0000000000000000000000000000000000000000000000000000000000000000"

// Caregiver PIN for refills (digits only, 4-8 long)
#define CAREGIVER_PIN "2468"
