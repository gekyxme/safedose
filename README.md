# SafeDose

A locking smart pill box that keeps reminding offline and gives caregivers a signed, trustworthy dose log.
CS244P Internet of Things, Fall 2026, Group 4: Julie Cao, Amritsai Sivasubramanian, Prateek Ganigi.

```
ESP32 box --Wi-Fi/MQTT--> Mosquitto --> ingest (checks signatures) --> PostgreSQL --> Grafana
```

## What's in this repository

| Path | What it is |
|---|---|
| `src/` | ESP32 firmware (PlatformIO, Arduino core 2.0.17): dose schedule, servo latch, reminders, caregiver PIN, tamper detection, EEPROM event log, Wi-Fi + MQTT, message signing |
| `src/secrets.example.h` | Template for `src/secrets.h` (Wi-Fi, MQTT login, device key, PIN). The real file is git-ignored |
| `server/` | Docker Compose stack: Mosquitto broker, Python ingest service, PostgreSQL, Grafana dashboard |
| `server/.env.example` | Template for `server/.env` (passwords and keys). The real file is git-ignored. `server/setup.sh` creates it |
| `tools/` | `fake_device.py` (simulated box), `make_command.py` (signed remote commands), `verify.py` (signature checker) |

## Hardware

ESP32 DevKit V1, DS3231 RTC, 24LC32A EEPROM, MPU-6050 (lid angle), BMP280 (temperature), SG90 servo latch,
4x4 keypad, 16x2 LCD, lid switch, buzzer, LED. ATECC608A present but not yet used (see below). Pin map: `src/pins.h`.

## Run it

1. **Server** (needs Docker): `cd server && sh setup.sh && docker compose up -d --build`. Dashboard at http://localhost:3000.
2. **Firmware**: copy `src/secrets.example.h` to `src/secrets.h`, paste the values `setup.sh` printed, then
   `pio run -t upload && pio device monitor`.

## Security design

| Area | What we did |
|---|---|
| Message integrity | Every event and heartbeat carries an HMAC-SHA256 signature over its JSON body. The ingest service recomputes it; anything that fails goes to a separate `rejected` table, never into the data tables |
| Remote commands | Commands (`unlock`, `ping`) must be signed with the device key and carry a nonce larger than the last one seen (stored in NVS), so replayed commands are ignored |
| Broker access | No anonymous logins. Separate users for the box and the ingest service. The ACL limits each box to its own `safedose/<id>/...` topics |
| Database | Grafana logs in with a read-only role |
| Secrets | Wi-Fi password, MQTT passwords and keys live only in `src/secrets.h` and `server/.env`, both git-ignored. `setup.sh` generates random passwords |
| Offline / tamper | Events are written to the EEPROM first and removed only once sent (or, with `MQTT_REQUIRE_ACK 1`, once the server acknowledges them). Opening the lid while locked logs `tamper` and shows TAMPER ALERT. 5 wrong PINs lock the keypad for 5 minutes |

## Known limitations (planned work)

- **Shared-key signing.** HMAC uses one key shared by the box and the server. The plan is ECDSA keys inside the ATECC608A, but
  creating a key requires permanently locking the chip, which we may not do on the loaned kit.
- **Plaintext MQTT.** Port 1883 without TLS, so readings and the MQTT password can be sniffed on the local network. TLS is
  supported in the firmware (`MQTT_USE_TLS`) but not yet set up on the broker.
- **Unsigned online/offline status.** `safedose/<id>/status` comes from the broker's last-will message and is not signed.
- **No firmware updates over the air.** Updates are by USB only, so there is no update path to attack but also no way to patch remotely.
- **Physical access.** The PIN is stored in the firmware image, and the EEPROM log and the USB serial port are unprotected.
