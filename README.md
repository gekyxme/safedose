# SafeDose

A locking smart pill box for people who take medication at home, with a dashboard for their caregiver.
CS244P Internet of Things, UC Irvine, Fall 2026, Group 4: Julie Cao, Amritsai Sivasubramanian, Prateek Ganigi.

The box unlocks only inside a dose window and reminds until the lid opens. It writes every event to an EEPROM buffer first, signs each message with HMAC-SHA256, and keeps its schedule and its log when Wi-Fi is down. A small self-hosted server checks every signature, stores the data and shows a caregiver dashboard in Grafana.

```
ESP32 box --Wi-Fi/MQTT--> Mosquitto --> ingest (checks signatures) --> PostgreSQL --> Grafana
```

## Contents

- [Repository layout](#repository-layout)
- [Hardware](#hardware)
- [Quick start](#quick-start)
- [Configuration](#configuration)
- [Using the box](#using-the-box)
- [Troubleshooting](#troubleshooting)
- [Security notes](#security-notes)
- [More documentation](#more-documentation)

## Repository layout

| Path | What it holds |
|---|---|
| `src/` | ESP32 firmware (PlatformIO, Arduino framework). `main.cpp` is the state machine, `cloud.cpp` does Wi-Fi, MQTT and signing, `event_log.cpp` is the EEPROM ring buffer, `hardware.cpp` drives the LCD, keypad, servo, buzzer and LED, `sensors.cpp` reads the MPU-6050, BMP280 and DS3231. Settings are in `config.h`, pins in `pins.h`. |
| `src/secrets.example.h` | Template for `src/secrets.h` (Wi-Fi, broker login, device key, caregiver PIN). The real file is git-ignored. |
| `server/` | Docker Compose stack: Mosquitto broker, Python ingest service, PostgreSQL, Grafana. `setup.sh` creates the git-ignored `server/.env`. See [server/README.md](server/README.md). |
| `tools/` | `fake_device.py` (a simulated box, also used for the forgery test), `make_command.py` (signed remote commands), `verify.py` (watch and check signatures live). |
| `docs/` | Architecture decisions, test plan, runbook, bill of materials, and the 72-hour reliability evidence. |

## Hardware

Full parts list with part numbers: [docs/bom.md](docs/bom.md).

In short: ESP32 DevKit V1, DS3231 RTC module with a CR2032 cell, Microchip 24LC32A EEPROM, MPU-6050 (lid angle), BMP280 (temperature), SG90 servo (latch), 4×4 membrane keypad, Lumex 16×2 reflective LCD, tactile switch (lid), passive buzzer, red LED. An ATECC608A sits on the I2C bus but is only detected, not used (see [ADR 0002](docs/adr/0002-hmac-instead-of-atecc608a-ecdsa.md)).

### Pin map

From `src/pins.h`:

| Part | Signal | ESP32 GPIO | Notes |
|---|---|---|---|
| I2C bus | SDA / SCL | 21 / 22 | Shared by the EEPROM, ATECC608A, DS3231, MPU-6050 and BMP280. Runs at 100 kHz. |
| SG90 servo | Signal (orange) | 13 | Powered only while it moves (about 0.7 s). |
| Passive buzzer | + | 27 | Driven with PWM tones. |
| Red LED | Anode | 2 | Through a 330 Ω resistor. GPIO 2 is also the on-board LED. On means locked. |
| Lid switch | One leg | 32 | Other leg to GND. Internal pull-up. Pressed (LOW) means the lid is closed. |
| Keypad rows R1 to R4 | | 33, 25, 26, 14 | Driven low one at a time. |
| Keypad columns C1 to C4 | | 4, 34, 15, 35 | GPIO 34 and 35 are input-only with no internal pull-up: add a 10 kΩ pull-up from each to 3V3. |
| LCD | RS | 16 | Labelled RX2 on the DevKit. |
| LCD | E | 17 | Labelled TX2 on the DevKit. |
| LCD | D4, D5, D6, D7 | 18, 19, 23, 5 | 4-bit mode. Tie RW to GND. |

Keypad layout (`KEYMAP` in `pins.h`): `1 2 3 A` / `4 5 6 B` / `7 8 9 C` / `* 0 # D`.

### I2C addresses

From `src/pins.h`. The firmware probes each part at boot and prints the result (see step 5 of the quick start).

| Address | Part | Notes |
|---|---|---|
| 0x50 | 24LC32A EEPROM | Event buffer. Tie A0, A1 and A2 to GND. |
| 0x57 | AT24C32 on the DS3231 module | Present on the ZS-042 board. Not used. |
| 0x60 | ATECC608A | Woken and detected at boot. Not used for signing. |
| 0x68 | DS3231 RTC | Keeps UTC. |
| 0x69 | MPU-6050 | AD0 must be tied to 3V3. With AD0 low it answers at 0x68 and clashes with the DS3231. |
| 0x76 | BMP280 | SDO tied to GND. A BME280 clone also works. |

### Wiring notes

- **LCD contrast:** connect the LCD's V0 pin to GND through two 1.2 kΩ resistors in series (2.4 kΩ). V0 straight to GND makes the reflective LCD show black blocks.
- **Servo and LCD:** the servo's start-up current can reset the LCD controller. The firmware re-initialises the LCD after every latch move and once a minute, so a brief flicker is normal.

## Quick start

These steps take you from a fresh clone to a box reporting on the dashboard. Run every command from the repository root.

### 1. Install the prerequisites

- [Docker Desktop](https://www.docker.com/products/docker-desktop/) (or Docker Engine with the Compose plugin on Linux).
- [PlatformIO](https://platformio.org/install): the VS Code extension or the `pio` CLI.
- Python 3 (for the tools in `tools/`).
- A 2.4 GHz Wi-Fi network that both the laptop and the box join. The ESP32 cannot use 5 GHz.

```bash
git clone https://github.com/gekyxme/safedose.git
cd safedose
```

**What you should see:** `docker --version` and `pio --version` both print a version.

### 2. Generate the server secrets

```bash
sh server/setup.sh
```

This writes `server/.env` with a new random device key and random passwords, then prints the lines for the firmware. To keep a key you already have, pass it: `sh server/setup.sh <64 hex characters>`.

**What you should see:**

```
Created .env

Put these in the firmware's src/secrets.h:
  #define MQTT_HOST "<server-ip>"
  #define MQTT_PORT 1883
  #define MQTT_USER "sd01"
  #define MQTT_PASSWORD "<32 hex characters>"
  #define DEVICE_HMAC_KEY_HEX "<64 hex characters>"

MQTT_HOST is this computer's address on its current Wi-Fi. Join the phone hotspot first, then run this again.
Grafana: http://localhost:3000  user: admin  password: <32 hex characters>
```

Keep this output open for step 4. If `MQTT_HOST` says `YOUR_LAPTOP_IP`, the script could not find your LAN address: see [Troubleshooting](#troubleshooting). Running the script again does not change `.env`; it prints `.env already exists, leaving it as is` and then the same lines.

### 3. Start the server stack

```bash
docker compose -f server/docker-compose.yml up -d
docker compose -f server/docker-compose.yml ps
```

The first run downloads the images and builds the ingest service, which takes a few minutes.

**What you should see:** four containers, `safedose-grafana-1`, `safedose-ingest-1`, `safedose-mosquitto-1` and `safedose-postgres-1`, all `Up`, with postgres also `(healthy)`.

### 4. Create `src/secrets.h`

```bash
cp src/secrets.example.h src/secrets.h
```

Open `src/secrets.h` and:

1. Replace the `MQTT_HOST`, `MQTT_PORT`, `MQTT_USER`, `MQTT_PASSWORD` and `DEVICE_HMAC_KEY_HEX` lines with the lines `setup.sh` printed.
2. Set `WIFI_SSID` and `WIFI_PASSWORD` to your 2.4 GHz network.
3. Check that `MQTT_HOST` is the laptop's address on that same network.
4. Set `CAREGIVER_PIN` (digits only, 4 to 8 long). The template uses `2468`.
5. Leave `MQTT_USE_TLS` at `0`.

**What you should see:** `git status` does not list `src/secrets.h`. It is git-ignored.

### 5. Build, upload and watch the serial log

Plug the ESP32 in over USB, then:

```bash
pio run -t upload
pio device monitor -b 115200
```

**What you should see:** after the ESP32's own boot messages, lines like these (from the 72-hour run):

```
SafeDose 0.2.0-72h (sd01)
[parts] MPU-6050 ok | BMP280 ok | DS3231 ok | EEPROM ok | ATECC608A ok
[log] 0 event(s) waiting from before the restart
[time] set from DS3231
[event] #193 boot (lid nan deg, nan C, 1 queued)
[time] NTP synced, DS3231 updated
[mqtt] connected
```

- The first line shows `FIRMWARE_VERSION` and `DEVICE_ID` from `src/config.h`.
- A required part that is not found prints `MISSING`. The DS3231 and ATECC608A print `missing` in lower case because the box can run without them.
- `[time] set from DS3231` appears only once the clock has been set. On a brand new RTC you see only the NTP line, after Wi-Fi connects.
- The LCD shows `SafeDose` / `starting...`, then `LOCKED` with the time.

### 6. Open the dashboard

Open <http://localhost:3000> on the laptop and log in as `admin` with the Grafana password from step 2. The SafeDose dashboard is the home page. Pick `sd01` in the **Box** dropdown at the top.

**What you should see:** **Connection** shows ONLINE, **Last heard** counts up from a few seconds, and **Box state** shows LOCKED. The `boot` event appears under **Signed events (verified)**. Connection shows ONLINE only when a message arrived in the last 45 seconds, so it turns OFFLINE between heartbeats if `HEARTBEAT_S` is more than 45 (see [Configuration](#configuration)).

To test the server without a board, run the simulator instead of steps 4 and 5:

```bash
pip install paho-mqtt
python3 tools/fake_device.py --password <MQTT_DEVICE_PASSWORD> --key <device key> --tamper
```

Both values are in `server/.env` (the key is the part of `DEVICE_KEYS` after `sd01:`). It sends a heartbeat every 10 s, and the one tampered message appears under **Rejected**.

## Configuration

All tunable settings are in `src/config.h`. Change them, then run `pio run -t upload` again.

| Setting | Demo | 72-hour run | Real use | What it does |
|---|---|---|---|---|
| `TEST_MODE` | `1` | `1` | `0` | `1`: a window opens every `TEST_WINDOW_EVERY_MIN` minutes. `0`: windows open at the times in `DOSE_TIMES`. |
| `TEST_WINDOW_EVERY_MIN` | `5` | `120` | not used | Test-mode period. Windows start on whole multiples of it counted from midnight UTC, so `120` gives even hours in Pacific time. |
| `DOSE_TIMES` | not used | not used | e.g. `{"08:00", "20:00"}` | Local times, in the `TIMEZONE` zone (Pacific by default). |
| `WINDOW_LENGTH_MIN` | `2` | `30` | your choice | How long the latch stays open waiting for the dose. |
| `HEARTBEAT_S` | `300` | `60` | `60` | Seconds between signed heartbeats. Use 45 or less if you want the dashboard to show ONLINE all the time. |
| `REMIND_EVERY_S` | `60` | `600` | `60` | How often the buzzer repeats during an open window. |
| `MQTT_REQUIRE_ACK` | `0` | `1` | `1` | `1`: an event leaves the EEPROM only after the server acknowledges it. See [ADR 0005](docs/adr/0005-qos0-with-application-acks.md). |
| `FIRMWARE_VERSION` | `"0.1.0"` | `"0.2.0-72h"` | any | Sent in every heartbeat. The reliability queries filter on it. |

Other settings you might change: `DEVICE_ID` (must match the broker login and `server/.env`), `TIMEZONE` (POSIX format), `SERVO_LOCKED_DEG` and `SERVO_UNLOCKED_DEG`, `LID_OPEN_DEG` (25°), `REFILL_UNLOCK_S` (120), `PIN_MAX_TRIES` (5), `PIN_LOCKOUT_S` (300), `TEMP_HIGH_C` (30.0), `ACK_TIMEOUT_S` (15).

## Using the box

### LCD screens

The last character of line 2 shows the connection: `*` means connected to the broker, `!` means offline. The box keeps working offline either way.

| Screen (line 1 / line 2) | Meaning |
|---|---|
| `SafeDose` / `starting...` | Booting. |
| `LOCKED     HH:MM` / `Waiting for time` | The box has no valid time yet (no RTC time and no NTP), so no windows open. |
| `LOCKED     HH:MM` / `Next HH:MM 23.4C*` | Normal idle state: the next window's start time and the box temperature. |
| `LOCKED     HH:MM` / `TAMPER ALERT   *` | The lid was opened while locked. Shown while the lid stays open. The alarm sounds once and a `tamper` event is logged. |
| `DOSE DUE   HH:MM` / `Open the lid   *` | A window is open and the latch is unlocked. The buzzer repeats every `REMIND_EVERY_S`. |
| `Take your dose` / `Close lid after*` | The lid is open during a window. Close it and keep it closed for 2 s to log `dose_taken` and relock. |
| `PIN: ****` / `#=OK  D=CANCEL` | Caregiver PIN entry. |
| `REFILL     1:59` / `Close lid=lock *` | Unlocked by the caregiver PIN or a remote unlock. Relocks once the countdown ends and the lid has been closed for 2 s. |
| `PIN LOCKED` / `Wait 4:59` | Too many wrong PINs. The keypad is ignored until the countdown ends. |

### Caregiver PIN (refill)

1. While the screen shows `LOCKED`, press `*`.
2. Type the PIN digits (up to 8). Each key chirps.
3. Press `#` to submit, or `D` to cancel. Entry also cancels itself after 20 s.

A correct PIN logs `refill`, unlocks the latch and starts a 2-minute countdown. A wrong PIN sounds the alarm. The fifth wrong PIN in a row logs `pin_lockout` and locks the keypad for 5 minutes.

A caregiver can also unlock the box remotely with a signed command; see [docs/runbook.md](docs/runbook.md). The box accepts a remote unlock only while it shows `LOCKED`.

### Logged events

Every event is written to the EEPROM, then sent signed to `safedose/sd01/event`.

| Event | When |
|---|---|
| `boot` | The firmware started. |
| `window_open` | A dose window opened and the latch unlocked. |
| `lid_open`, `lid_close` | The lid moved while the latch was unlocked. |
| `dose_taken` | The lid was opened during a window, then closed for 2 s. |
| `dose_missed` | A window ended without the lid opening. |
| `tamper` | The lid opened while the latch was locked. |
| `refill` | Correct caregiver PIN. |
| `pin_lockout` | Fifth wrong PIN in a row. |
| `remote_unlock` | A valid signed `unlock` command arrived. |
| `temp_high` | The BMP280 read above 30 °C (checked every minute, repeated at most once an hour). |

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| The LCD shows a row of black blocks. | Contrast too strong. Connect V0 to GND through two 1.2 kΩ resistors in series, not straight to GND. |
| `[parts] MPU-6050 MISSING`. | AD0 is not tied to 3V3, so the MPU-6050 is not at 0x69. Wire AD0 to 3V3. |
| The buzzer is silent. | Check the buzzer's GND row on the breadboard. |
| The keypad types 5 or 9 by itself. | A fault in the membrane keypad. Press `D` to cancel the PIN entry and try again. If you need to open the box now, use the remote unlock in [docs/runbook.md](docs/runbook.md). |
| `[mqtt] can't reach broker at <server-ip>:1883 (state ...), retrying every 5 s`. | The laptop's IP address changed, Docker is not running, or the box and laptop are on different networks. Run `sh server/setup.sh` again to see the current IP, check `docker compose -f server/docker-compose.yml ps`, update `MQTT_HOST` in `src/secrets.h` and upload again. |
| `setup.sh` prints `MQTT_HOST "YOUR_LAPTOP_IP"`. On macOS, `ipconfig getifaddr en0` prints nothing. | On an iPhone hotspot the Mac may get only an IPv6 address. Fix: `networksetup -setv6linklocal Wi-Fi`, then `sudo ipconfig set en0 DHCP`, then run `sh server/setup.sh` again. Undo later with `networksetup -setv6automatic Wi-Fi`. If your Wi-Fi is not `en0`, find your address in System Settings and type it into `secrets.h` yourself. |
| The dashboard says "No data". | Select `sd01` in the **Box** dropdown. The dropdown lists a box only after its first message reaches the server, so check the serial log for `[mqtt] connected`. |
| Connection flips between ONLINE and OFFLINE. | The panel wants a message in the last 45 s. Set `HEARTBEAT_S` to 45 or less in `src/config.h` and upload again. |

## Security notes

**What is protected**

- **Every event and heartbeat is signed.** The box appends an HMAC-SHA256 signature of the JSON body. The ingest service recomputes it with the key from `server/.env`. Anything that fails, or comes from an unknown box, or names a different box than its topic, goes to the `rejected` table, never into the data tables.
- **Broker logins and an ACL.** Mosquitto refuses anonymous logins. The box and the ingest service have separate random passwords. The ACL (`server/mosquitto/acl`) lets each box write only its own `safedose/<id>/event`, `hb` and `status` topics, and read only its own `ack` and `cmd` topics. Only the ingest login may publish acks and commands.
- **Signed commands with a nonce.** A remote `unlock` or `ping` must carry a valid signature and a nonce larger than the last one the box accepted. The last nonce is kept in flash (NVS), so a replayed command is ignored even after a reboot.
- **Read-only dashboard.** Grafana connects to PostgreSQL as `grafana_reader`, which can only `SELECT`. Grafana listens on `127.0.0.1` only.
- **Secrets stay out of git.** `src/secrets.h` and `server/.env` are git-ignored. `setup.sh` creates random passwords and keys, and writes `.env` readable only by you.

**Known gaps**

- **Plaintext MQTT.** Port 1883 has no TLS, so anyone on the same network can read readings and the box's broker password. The firmware supports TLS (`MQTT_USE_TLS`), but the broker is not set up for it.
- **One shared key per box, stored in flash.** The same HMAC key sits in the firmware image and on the server. Someone who dumps the flash can sign messages as the box, and the server cannot prove the box sent a message (no non-repudiation).
- **Unsigned status topic.** `safedose/<id>/status` (online/offline) comes from the broker's last-will message and is not signed. The ack topic is not signed either; only the ACL protects both.
- **The PIN lockout counter resets on reboot.** It lives in RAM, so power-cycling the box clears the wrong-PIN count.
- **Heartbeats have no replay check.** A captured heartbeat can be published again and is stored again. Events are safe from this: a repeated sequence number is stored once.
- **Physical access.** The PIN is compiled into the firmware, and the EEPROM and USB serial port are unprotected.

## More documentation

| Document | What it covers |
|---|---|
| [server/README.md](server/README.md) | The server stack in more detail. |
| [docs/adr/](docs/adr/README.md) | Architecture decision records: why Wi-Fi and MQTT, why HMAC, why self-hosted, why offline-first, why QoS 0 with acks. |
| [docs/test-plan.md](docs/test-plan.md) | Every test, its steps, expected result and evidence. |
| [docs/runbook.md](docs/runbook.md) | Operating the server: health checks, incidents, key rotation, backups. |
| [docs/bom.md](docs/bom.md) | Bill of materials and the cost estimate at 1,000 units. |
| [docs/reliability/](docs/reliability/README.md) | The 72-hour run: summary, SQL queries, serial log, telemetry export and figure script. |
