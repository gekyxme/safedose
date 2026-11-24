#!/bin/bash
# Runs once, when the database is first created.
set -euo pipefail
psql -v ON_ERROR_STOP=1 -U "$POSTGRES_USER" -d "$POSTGRES_DB" -v reader_password="$GRAFANA_DB_PASSWORD" <<'SQL'
-- One row per box: online/offline from the broker, and when it was last heard from.
CREATE TABLE devices (
  device_id   text PRIMARY KEY,
  status      text NOT NULL DEFAULT 'unknown',
  status_at   timestamptz,
  last_seen   timestamptz
);

-- Signed events from the box's EEPROM log. Only messages with a valid signature land here.
CREATE TABLE events (
  id           bigserial PRIMARY KEY,
  device_id    text NOT NULL,
  seq          bigint NOT NULL,
  event_type   text NOT NULL,
  device_ts    timestamptz,                -- the box's clock (null if it had no time yet)
  received_at  timestamptz NOT NULL DEFAULT now(),
  lid_deg      real,
  temp_c       real,
  locked       boolean,
  queued       integer,
  payload      text NOT NULL,
  UNIQUE (device_id, seq)                  -- a resent event is stored once
);
CREATE INDEX events_device_time ON events (device_id, received_at DESC);

-- Signed heartbeats: live readings every few seconds.
CREATE TABLE telemetry (
  id           bigserial PRIMARY KEY,
  device_id    text NOT NULL,
  hb_seq       bigint,
  device_ts    timestamptz,
  received_at  timestamptz NOT NULL DEFAULT now(),
  state        text,
  lid_deg      real,
  temp_c       real,
  rssi         integer,
  queued       integer,
  uptime_s     bigint,
  firmware     text,
  payload      text NOT NULL
);
CREATE INDEX telemetry_device_time ON telemetry (device_id, received_at DESC);

-- Anything that failed the signature check or could not be read. Kept for the security log.
CREATE TABLE rejected (
  id           bigserial PRIMARY KEY,
  received_at  timestamptz NOT NULL DEFAULT now(),
  topic        text NOT NULL,
  reason       text NOT NULL,
  payload      text NOT NULL
);

-- Grafana gets a read-only login.
CREATE ROLE grafana_reader LOGIN PASSWORD :'reader_password';
GRANT USAGE ON SCHEMA public TO grafana_reader;
GRANT SELECT ON ALL TABLES IN SCHEMA public TO grafana_reader;
SQL
