# SafeDose test plan

How to check that a SafeDose box and server work, part by part and end to end. Each row gives the steps and what you should see. The last column records what evidence we have.

## Before you start

- The server stack is running (`docker compose -f server/docker-compose.yml ps` shows four containers up) and the box is flashed and connected, as in the root [README](../README.md#quick-start).
- Keep the serial monitor open: `pio device monitor -b 115200`.
- Database checks run with:

  ```bash
  docker compose -f server/docker-compose.yml exec postgres psql -U safedose -d safedose
  ```

- Commands that need secrets read them from `server/.env`. Load it into your shell first:

  ```bash
  set -a; . server/.env; set +a
  export SAFEDOSE_KEY=${DEVICE_KEYS#*:}
  ```

- The demo schedule in `src/config.h` (`TEST_MODE 1`, `TEST_WINDOW_EVERY_MIN 5`, `WINDOW_LENGTH_MIN 2`) opens a window every 5 minutes, which makes the dose-cycle tests quick.

**Status values:** *Pass* means we have evidence, named in the row. *Not recorded* means the test is defined but we kept no record of running it: run it and record the result.

## 1. Bring-up (one part at a time)

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| B1 | I2C bus and all addresses | Power the box and read the boot lines. | `[parts] MPU-6050 ok \| BMP280 ok \| DS3231 ok \| EEPROM ok \| ATECC608A ok`. | Pass: this exact line in `docs/reliability/device-monitor-261202-205610.log` (Dec 2, 20:56:25). |
| B2 | 16×2 LCD | Power the box. | `SafeDose` / `starting...`, then `LOCKED     HH:MM` on line 1. Clear characters, no black blocks (V0 to GND through 2 × 1.2 kΩ). | Not recorded |
| B3 | 4×4 keypad | On the LOCKED screen press `*`, then `1`, `2`, `D`. | Each key chirps. `*` shows `PIN: ` / `#=OK  D=CANCEL`, each digit adds a `*`, and `D` returns to LOCKED. No keys appear by themselves. | Not recorded |
| B4 | Servo latch | Watch the latch at boot, then when a window opens. | Moves to `SERVO_LOCKED_DEG` (0°) at boot and to `SERVO_UNLOCKED_DEG` (90°) when the window opens. Quiet when not moving (it is detached after 0.7 s). | Not recorded |
| B5 | Buzzer | Press any key, then wait for a window. | A short click on each key, and a three-note reminder when the window opens. | Not recorded |
| B6 | LED | Watch the red LED (GPIO 2) through a lock and unlock. | On while locked, off while unlocked. | Not recorded |
| B7 | Lid switch | During an open window, release the lid switch, then press it again. | Serial shows `[event] #N lid_open` then `[event] #N lid_close`. | Pass: `lid_open` / `lid_close` pairs in the `events` table, for example #185 and #186 on Dec 2. |
| B8 | MPU-6050 lid angle | Watch the **Lid angle** panel on the dashboard, then tilt the lid more than 25° (`LID_OPEN_DEG`). | Near 0° at rest. Past 25° the box treats the lid as open, even with the switch pressed. | Not recorded |
| B9 | EEPROM read and write | Stop the broker (`docker compose -f server/docker-compose.yml stop mosquitto`), open the lid while locked to log an event, then press the ESP32's EN (reset) button. | After the reset: `[log] 1 event(s) waiting from before the restart`. When the broker starts again, the event arrives. | Pass: events #1 to #73, timestamped on the box on Nov 14, were held across reboots and delivered on Nov 30 (`events` table, `device_ts` vs `received_at`). |
| B10 | DS3231 time | Turn off Wi-Fi (or set a wrong `WIFI_SSID`), then reset the box. | `[time] set from DS3231`, and the LCD shows the correct time, not `Waiting for time`. | Pass: `[time] set from DS3231` and later `[time] NTP synced, DS3231 updated` in the 72-hour serial log. |

## 2. Dose cycle

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| D1 | A window opens | Wait for the next window (every 5 min in the demo schedule). | Serial `[event] #N window_open`, latch unlocks, LED off, reminder sounds and repeats every `REMIND_EVERY_S` (60 s in the demo), LCD `DOSE DUE`. Dashboard **Box state** DOSE DUE. | Pass: 36 `window_open` events in the 72-hour run, all on schedule. |
| D2 | Dose taken | During the window, open the lid, then close it and leave it closed. | `lid_open`, LCD `Take your dose`, `lid_close`, then 2 s later `dose_taken`, a confirm beep, and the latch relocks. | Pass: #185 `lid_open`, #186 `lid_close`, #187 `dose_taken` on Dec 2 (`events` table). |
| D3 | Tamper after a dose | Straight after D2, in the same window, open the lid again. | The latch is already locked, so the box logs `tamper`, sounds the alarm and shows `TAMPER ALERT` while the lid is open. No second `dose_taken`. | Pass: #188 `tamper` 27 s after #187 `dose_taken` on Dec 2. |
| D4 | Dose missed | Let a window close without opening the lid. | When `WINDOW_LENGTH_MIN` ends: `dose_missed` and the latch relocks. Dashboard **Doses missed** goes up by one. | Pass: 36 `dose_missed` events in the 72-hour run, each 30 min after its window opened. |

## 3. Caregiver

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| C1 | Correct PIN gives a refill | On the LOCKED screen press `*`, type `CAREGIVER_PIN`, press `#`. | `refill` event, latch unlocks, LCD `REFILL     1:59` counting down from 2:00. After the countdown, closing the lid for 2 s relocks it. | Not recorded: no `refill` event in the database. |
| C2 | Wrong PIN | Press `*`, type a wrong PIN, press `#`. | Alarm sounds, LCD returns to LOCKED, latch stays locked. No event is logged. | Not recorded |
| C3 | PIN lockout | Enter a wrong PIN 5 times in a row. | On the fifth: `pin_lockout` event, alarm, LCD `PIN LOCKED` / `Wait 4:59`. Keys only chirp until 5 min pass, then the box returns to LOCKED. | Not recorded: no `pin_lockout` event in the database. |
| C4 | Remote unlock | With the box LOCKED: `python3 tools/make_command.py unlock 2 \| docker compose -f server/docker-compose.yml exec -T mosquitto mosquitto_pub -h localhost -u ingest -P "$MQTT_INGEST_PASSWORD" -t safedose/sd01/cmd -s` | Serial `[cmd] unlock 2`, `remote_unlock` event, LCD `REFILL     1:59`. | Not recorded: no `remote_unlock` event in the database. |

## 4. Temperature

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| T1 | High temperature alert | Warm the BMP280 with a finger until the dashboard **Temperature** passes 30 °C. Wait up to a minute (`TEMP_CHECK_S` 60). | `temp_high` event. While it stays above 30 °C, at most one more per hour. | Not recorded: no `temp_high` event in the database. |

## 5. Security

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| S1 | Tampered message is rejected | `python3 tools/fake_device.py --password "$MQTT_DEVICE_PASSWORD" --key "$SAFEDOSE_KEY" --tamper --count 3` | The script prints `sent one tampered heartbeat (temp_c changed to 99.9 after signing)`. The dashboard **Rejected** panel shows one `bad signature` on `safedose/sd01/hb`. The honest messages are stored. | Pass: `rejected` row on Nov 30, 20:18:44 UTC, `safedose/sd01/hb`, `bad signature`. |
| S2 | Wrong key is rejected | `python3 tools/fake_device.py --password "$MQTT_DEVICE_PASSWORD" --key 0000000000000000000000000000000000000000000000000000000000000000 --count 3`, then `SELECT received_at, topic, reason FROM rejected ORDER BY received_at DESC LIMIT 5;` and `SELECT count(*) FROM telemetry WHERE firmware = 'sim' AND received_at > now() - interval '5 minutes';` | Every heartbeat and event from the script is in `rejected` with reason `bad signature`. The `telemetry` count is 0. | Not recorded |
| S3 | Replayed command is ignored | `python3 tools/make_command.py ping > cmd.json`, then publish the same file twice: `docker compose -f server/docker-compose.yml exec -T mosquitto mosquitto_pub -h localhost -u ingest -P "$MQTT_INGEST_PASSWORD" -t safedose/sd01/cmd -s < cmd.json`. Delete `cmd.json` afterwards. | First time: serial `[cmd] ping 2` and a heartbeat right away. Second time: `[cmd] replayed nonce, ignored`. | Not recorded |
| S4 | Anonymous login is refused | `docker compose -f server/docker-compose.yml exec -T mosquitto mosquitto_pub -h localhost -t safedose/sd01/hb -m x` | `Connection error: Connection Refused: not authorised.` | Pass: run on 2026-12-06 with this exact command. |
| S5 | A box cannot publish to another box's topic | `docker compose -f server/docker-compose.yml exec -T mosquitto mosquitto_pub -h localhost -u sd01 -P "$MQTT_DEVICE_PASSWORD" -t safedose/sd02/hb -m '{"x":1}'`, then `SELECT * FROM rejected WHERE topic = 'safedose/sd02/hb';` | The publish appears to succeed (MQTT 3.1.1 does not report ACL denials), but the broker drops it: no row for `safedose/sd02/hb`. If it had got through, ingest would have stored it in `rejected` as `unknown device`. | Pass: run on 2026-12-06, no row. |

**Side effects of S1 and S2.** Run them on a test setup, not on a box whose data you need.

- `fake_device.py` logs in as `sd01` and publishes a retained `offline` on `safedose/sd01/status` when it exits. The dashboard then shows the real box as OFFLINE until the box reconnects. Press the box's EN button to make it reconnect.
- In S1 the simulator's correctly signed events are stored as real `sd01` events, with sequence numbers taken from the clock (0 to 99,999). If the real box later reaches one of those numbers, its event is treated as a duplicate and dropped.

## 6. Offline buffering

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| O1 | Events survive a broker outage and keep their box time | 1. `docker compose -f server/docker-compose.yml stop mosquitto`. 2. Wait for `[mqtt] can't reach broker ...`. 3. Trigger an event (open the lid while locked). Serial shows `[event] #N tamper (..., 1 queued)`. 4. Wait a few minutes. 5. `docker compose -f server/docker-compose.yml start mosquitto`. 6. `SELECT seq, event_type, device_ts, received_at FROM events ORDER BY id DESC LIMIT 3;` | `[mqtt] connected` within about 5 s of the broker starting. The event arrives with `device_ts` at the time you triggered it and `received_at` after the restart. | Pass: in the 72-hour run the server was down from 19:47 to 20:03 on Dec 3. Event #216 (`window_open`, box time 20:00:00) arrived at 20:02:44, 2 min 44 s late. |

## 7. 72-hour reliability

| ID | What it checks | Steps | Expected result | Status / evidence |
|---|---|---|---|---|
| R1 | The box and server run unattended for 72 hours | See the method below. | At least 99.5% of expected heartbeats received, every event received, no reboots after setup. | **Pass.** Heartbeats: 4,357 of 4,371 (99.68%). Events: 74 of 74, sequence numbers 192 to 265 with no holes. No reboot after the 20:56 setup restart. Details: [reliability/README.md](reliability/README.md). |

**Method.**

1. Set `src/config.h` to the 72-hour values: `FIRMWARE_VERSION "0.2.0-72h"`, `TEST_MODE 1`, `TEST_WINDOW_EVERY_MIN 120`, `WINDOW_LENGTH_MIN 30`, `REMIND_EVERY_S 600`, `HEARTBEAT_S 60`, `MQTT_REQUIRE_ACK 1`. Upload.
2. Start the serial logger before powering the box, so the USB reconnect does not restart it mid-run. We used the PlatformIO monitor with its timestamp filter, which writes `device-monitor-<date>-<time>.log`.
3. Keep the server host awake (`caffeinate` on macOS) and leave the box alone. Nobody opens the lid, so every window should end in `dose_missed`: 36 windows over 72 hours give a predictable event stream to count.
4. After 72 hours, run [reliability/queries.sql](reliability/queries.sql):

   ```bash
   docker compose -f server/docker-compose.yml exec -T postgres psql -U safedose -d safedose < docs/reliability/queries.sql
   ```

   The five queries report uptime and expected vs received heartbeats, gaps over 3 minutes or skipped heartbeat numbers, reboots, missing or late events, and event totals. All of them filter on `firmware = '0.2.0-72h'` and `device_id = 'sd01'`.
5. Export the heartbeats for the figure, then plot them:

   ```bash
   docker compose -f server/docker-compose.yml exec -T postgres psql -U safedose -d safedose -c "\copy (SELECT received_at, hb_seq, state, temp_c, rssi, queued, uptime_s FROM telemetry WHERE firmware = '0.2.0-72h' AND device_id = 'sd01' ORDER BY received_at) TO STDOUT WITH CSV HEADER" > telemetry-72h.csv
   ```

6. Explain every gap with the serial log and the broker log (`docker compose -f server/docker-compose.yml logs --timestamps mosquitto`).
