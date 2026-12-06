# 72-hour reliability run

One SafeDose box (`sd01`) and the server stack ran unattended for 72.8 hours, from Wednesday Dec 2 to Saturday Dec 5, 2026. All times below are Pacific (PST, UTC-8) unless marked UTC.

## Result

| Measure | Result |
|---|---|
| Run window | Dec 2, 20:52:53 to Dec 5, 21:43:49 (first to last heartbeat), 72.8 h |
| Device reboots | None after setup. The only restart was at 20:56:25, 3.5 minutes after the first heartbeat, when the USB cable was reconnected to start serial logging (`POWERON_RESET` in the log). |
| Heartbeats | **4,357 of 4,371 expected (99.68%)** |
| Events | **74 of 74**, sequence numbers 192 to 265, no holes: 36 `window_open`, 36 `dose_missed`, 2 `boot` |
| Late events | 1: #216, delivered 2 min 44 s late after gap 1 |
| Rejected messages | 0 |
| Most events held on the box at once | 2 (capacity 253) |

## Settings

Firmware `0.2.0-72h` with these values in `src/config.h`: `TEST_MODE 1`, `TEST_WINDOW_EVERY_MIN 120`, `WINDOW_LENGTH_MIN 30`, `REMIND_EVERY_S 600`, `HEARTBEAT_S 60`, `MQTT_REQUIRE_ACK 1`. A 30-minute window opened every 2 hours. Nobody opened the lid, so every window ended in `dose_missed`. The box was powered over USB and joined the home 2.4 GHz Wi-Fi. The server ran in Docker on a laptop on the same network.

## Gaps

| # | When | Length | Cause | Effect |
|---|---|---|---|---|
| 1 | Dec 3, 19:47:33 to 20:03:29 | 15 min 56 s | The host laptop's disk filled and Docker Desktop stopped, taking the broker, database and dashboard down. From 19:48:44 the box logged `Connection reset by peer` every 5 s. Docker came back at 20:02:26 and the box reconnected at 20:02:29. | The box sends heartbeats only while connected, so about 15 were never generated. The 20:00 `window_open` (#216) was held in the EEPROM. Its first send at 20:02:29 came 2 s before ingest subscribed (20:02:31) and reached no one, so the box resent it after the 15 s ack timeout. It was stored at 20:02:44, 2 min 44 s late, with its original box time. Heartbeat #1373, sent at the same 20:02:29 reconnect, was lost the same way. |
| 2 | Dec 4, 08:55:31 to 08:56:46 | 75 s | A short network stall between the box and the laptop. The broker log shows Mosquitto disconnecting `safedose-sd01` at 08:56:26 (16:56:26 UTC) for exceeding its keep-alive (no packet from the box within 1.5 × 30 s). | Heartbeat #2147, due at about 08:56:31, went into the connection the broker had already closed and was lost. The box logged one failed reconnect at 08:56:38 and reconnected at 08:56:46. No events were affected. |

By sequence number, only two heartbeats were sent and lost: #1373 and #2147. The rest of the 14-heartbeat shortfall is time when the box was disconnected and sent none, almost all of it in gap 1.

## Files

| File | What it is |
|---|---|
| `queries.sql` | The five SQL queries behind every number above: uptime and expected vs received, gaps, reboots, missing or late events, event totals. All filter on `firmware = '0.2.0-72h'` and `device_id = 'sd01'`. |
| `device-monitor-261202-205610.log` | The full serial log, with a timestamp on every line. The server's IP address is replaced with `<server-ip>`. The first line is noise from before the ESP32 booted. Lines carry the time of day only, so 08:55 appears once on each of Dec 3, 4 and 5; Dec 4 is the second. |
| `telemetry-72h.csv` | Every heartbeat of the run, exported from the `telemetry` table (times in UTC). |
| `make_figure.py` | Builds the run figure from the CSV: heartbeats received per hour, and box temperature. |

## Reproduce

Run the queries against the database (the stack must still hold the run's data):

```bash
docker compose -f server/docker-compose.yml exec -T postgres psql -U safedose -d safedose < docs/reliability/queries.sql
```

**What you should see:** `4371 | 4357 | 99.68` in the first result, two rows in the gaps result, one reboot at `2026-12-03 04:56:29` UTC, one late delivery (#216), and the event totals above.

Regenerate the figure (needs matplotlib: `pip install matplotlib`):

```bash
cd docs/reliability
python3 make_figure.py telemetry-72h.csv run72h.pdf
```

**What you should see:** the script prints `48 [('12-03 19', 48), ('12-03 20', 57)]` (the lowest hourly count, and the hours with fewer than 59 heartbeats) and writes `run72h.pdf`.
