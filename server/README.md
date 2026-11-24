# SafeDose server

```
ESP32 --Wi-Fi/MQTT--> Mosquitto --> ingest (checks each signature) --> PostgreSQL --> Grafana
```

| Service | What it does |
|---|---|
| `mosquitto` | MQTT broker on port 1883. No anonymous logins; each box may only use its own topics (`mosquitto/acl`). |
| `ingest` | Checks every message's HMAC signature. Verified data goes to `events` / `telemetry`; anything else goes to `rejected`. Acknowledges each stored event on `safedose/<id>/ack`. |
| `postgres` | Stores everything. Grafana gets a read-only login. |
| `grafana` | The dashboard, at http://localhost:3000 (only reachable from this computer). |

## Run it (laptop or home server, needs Docker)

```bash
cd server
./setup.sh <your DEVICE_HMAC_KEY_HEX from secrets.h>   # creates .env with random passwords
docker compose up -d --build
docker compose logs -f ingest                          # watch messages arrive
```

`setup.sh` prints the lines for the firmware's `src/secrets.h` (MQTT host, user, password, key) and the
Grafana admin password. `.env` is git-ignored: never commit it.

## Check it without the board

```bash
pip install paho-mqtt
python3 tools/fake_device.py --password <MQTT_DEVICE_PASSWORD> --key <device key> --tamper
```

Readings appear on the dashboard every 10 s, and the one tampered message shows up under **Rejected**.

## Useful commands

```bash
docker compose ps                                      # all four should be "running"
docker compose logs mosquitto                          # who connected, refused logins
docker compose exec postgres psql -U safedose -c "select * from events order by id desc limit 5"
docker compose down                                    # stop (data is kept)
docker compose down -v                                 # stop and delete all data
```

## Known limits

- MQTT is plaintext on port 1883: fine on a hotspot or home LAN, not on the internet. Next step: TLS on 8883.
- Online/offline (`safedose/<id>/status`) comes from the broker's last-will message, so it isn't signed.
