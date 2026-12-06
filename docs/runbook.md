# SafeDose on-call runbook

For whoever runs the SafeDose server. Run every command from the repository root, on the server host.

Most commands need the passwords and key from `server/.env`. Load them into your shell first:

```bash
set -a; . server/.env; set +a
export SAFEDOSE_KEY=${DEVICE_KEYS#*:}   # the sd01 key; with several boxes, copy the right one from DEVICE_KEYS
```

Shortcut used below:

```bash
alias dc='docker compose -f server/docker-compose.yml'
```

## Start and stop the stack

| Task | Command | What you should see |
|---|---|---|
| Start (or apply changes to `.env` or the compose file) | `dc up -d` | Each container reported `Started` or `Running`. |
| Rebuild after changing `server/ingest/` | `dc up -d --build` | The ingest image rebuilds and its container is recreated. |
| Stop, keep the data | `dc down` | Containers removed. Volumes stay. |
| Stop and delete all data | `dc down -v` | Containers and the three volumes removed. Cannot be undone. Take a backup first. |
| Restart one service | `dc restart ingest` | `Container safedose-ingest-1 Started`. |

The boxes need no action when the server stops: they keep their schedule, buffer events and reconnect by themselves every 5 s.

## Health checks

| Check | Command or place | Healthy |
|---|---|---|
| Containers | `dc ps` | Four containers `Up`; postgres also `(healthy)`. |
| Dashboard | <http://localhost:3000> (host only) | **Connection** ONLINE and **Last heard** under 45 s for each box, if `HEARTBEAT_S` is 45 or less. With 60 s heartbeats, Last heard up to about 60 s is normal and Connection shows OFFLINE for part of each minute. |
| Broker log | `dc logs --timestamps --tail 50 mosquitto` | `New client connected ... as safedose-sd01` and `... as safedose-ingest`, and no repeated `exceeded timeout` or `not authorised`. |
| Ingest log | `dc logs --tail 20 ingest` | `MQTT connected, subscribing ...` and periodic `heartbeat sd01: ...` lines. No `REJECTED`. |
| Disk | `df -h` | The disk Docker uses is under 80% full. |

## Incidents

### 1. Dashboard unreachable, or every box offline

Usually Docker stopped or the host disk is full. This is what happened in the 72-hour run.

- **Check:** `dc ps` and `df -h`.
- **Fix:**
  1. If the disk is full, free space, or prune old telemetry (incident 5).
  2. Start Docker Desktop if it is not running, then `dc up -d`.
  3. `dc logs postgres --tail 20` should end with `database system is ready to accept connections`. After an unclean stop you also see `automatic recovery in progress` first: that is normal.
  4. Confirm the boxes delivered their buffered events: `SELECT seq, event_type, device_ts, received_at FROM events ORDER BY id DESC LIMIT 10;`. Events from the outage have `received_at` later than `device_ts`.

### 2. One box offline for more than 10 minutes

- **Check:** **Last heard** for that box on the dashboard, then `dc logs --timestamps --tail 50 mosquitto` for its client ID (`safedose-<id>`). `exceeded timeout` means the box stopped talking. `not authorised` means its password is wrong.
- **Fix:**
  1. Check the server's LAN address has not changed (`ipconfig getifaddr en0` on macOS, `hostname -I` on Linux). It must match `MQTT_HOST` in the box's `secrets.h`. If it changed, either give the server a fixed address on the router or re-flash the box.
  2. Ask the caregiver to check that the box has power and that the home Wi-Fi works.
  3. The box keeps its schedule and buffers up to 253 events offline, so this is a warning, not an emergency.

### 3. Missed dose or tamper event

- **Check:** the **Signed events (verified)** table on the dashboard: which event, and its box time.
- **Fix:** contact the caregiver. If the box must be opened now and it shows LOCKED, send a signed remote unlock for 2 minutes. The command, from the usage in `tools/make_command.py`:

  ```bash
  SAFEDOSE_KEY=<64 hex> python3 tools/make_command.py unlock 2 | mosquitto_pub -h <broker> -u ingest -P <MQTT_INGEST_PASSWORD> -t safedose/sd01/cmd -s
  ```

  On the server host, without installing the Mosquitto clients, use the broker container's copy:

  ```bash
  python3 tools/make_command.py unlock 2 | dc exec -T mosquitto mosquitto_pub -h localhost -u ingest -P "$MQTT_INGEST_PASSWORD" -t safedose/sd01/cmd -s
  ```

  **What you should see:** a `remote_unlock` event on the dashboard, and the box's LCD shows `REFILL` with a countdown. Minutes are limited to 1 to 10. The box ignores the command unless it is in the LOCKED state: not during a dose window, a refill or a PIN lockout.

### 4. Rejected messages appear

- **Check:**

  ```sql
  SELECT received_at, topic, reason FROM rejected ORDER BY received_at DESC LIMIT 20;
  ```

- **Fix:**
  - `bad signature` from a known box, right after a re-flash or key change: the key in its `secrets.h` does not match `DEVICE_KEYS` in `server/.env`. Fix the key and re-flash.
  - `unknown device`: a box ID that is not in `DEVICE_KEYS`. If it is not yours, someone with a broker login is probing: rotate the passwords and keys (below).
  - `device ID in the message does not match the topic` or `not JSON`: a broken or forged message. Look at the `payload` column.

### 5. Server disk above 80%

- **Check:** `df -h`, then the table sizes: `SELECT relname, pg_size_pretty(pg_total_relation_size(relid)) FROM pg_catalog.pg_statio_user_tables ORDER BY pg_total_relation_size(relid) DESC;`
- **Fix:** take a backup (below), then delete heartbeats older than 30 days and reclaim the space:

  ```sql
  DELETE FROM telemetry WHERE received_at < now() - interval '30 days';
  VACUUM telemetry;
  ```

  `VACUUM` makes the space reusable by PostgreSQL. To give it back to the operating system, use `VACUUM FULL telemetry;`, which locks the table while it runs. Never delete from `events`: it is the dose record.

### 6. Caregiver locked out (`pin_lockout`)

- **Check:** a `pin_lockout` event on the dashboard. The box shows `PIN LOCKED` / `Wait m:ss`.
- **Fix:** the keypad unlocks itself 5 minutes after the lockout. A remote unlock does **not** work during the lockout, because the box accepts it only in the LOCKED state. Once the countdown ends, the caregiver can retry the PIN, or you can send the remote unlock from incident 3. Ask whether someone else was trying PINs.

## Rotating the device key and passwords

Do this if `server/.env` or a box's `secrets.h` may have leaked. The box will be offline until it is re-flashed.

1. Keep a copy of the old settings: `cp server/.env server/.env.old`
2. Create new ones: `rm server/.env && sh server/setup.sh`. Note the printed lines.
3. Update the database passwords to match. They were set when the database was first created, so a new `.env` does not change them on its own:

   ```bash
   set -a; . server/.env; set +a
   dc exec -T postgres psql -U safedose -d safedose -c "ALTER ROLE safedose PASSWORD '$POSTGRES_PASSWORD'; ALTER ROLE grafana_reader PASSWORD '$GRAFANA_DB_PASSWORD';"
   ```

4. Apply the new settings: `dc up -d`. The broker rebuilds its password file on every start, and Grafana reloads its data source password.
5. Grafana keeps its admin password in its own database, so set the new one by hand: `dc exec grafana grafana cli admin reset-admin-password "$GRAFANA_ADMIN_PASSWORD"`
6. Put the new `MQTT_PASSWORD` and `DEVICE_HMAC_KEY_HEX` in the box's `src/secrets.h`, then `pio run -t upload`.
7. Check: the serial log shows `[mqtt] connected`, the dashboard shows the box ONLINE, and `rejected` gets no new `bad signature` rows.
8. Delete the old copy: `rm server/.env.old`

Events still in the box's EEPROM are signed when they are sent, so they go out with the new key and are not lost.

## Backups

Back up the database to a file on the host:

```bash
dc exec -T postgres pg_dump -U safedose -d safedose --clean --if-exists > safedose-backup-$(date +%F).sql
```

**What you should see:** a file of a few MB (about 1.9 MB after the 72-hour run). Copy it off the host. It contains the dose record, so store it like medical data.

Restore into a running stack:

```bash
dc exec -T postgres psql -U safedose -d safedose < safedose-backup-YYYY-MM-DD.sql
```

`--clean --if-exists` makes the restore drop and recreate each table, so it works on a fresh or an existing database. The `grafana_reader` role is created by `server/postgres/init.sh` on a fresh database, and the dump restores its read access.
