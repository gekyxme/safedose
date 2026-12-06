# 0003. Self-host the server with Docker Compose, not a managed cloud

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

We need an MQTT broker, a service that verifies signatures and stores data, a database and a caregiver dashboard. The project has no budget. A stranger cloning the repository must be able to run the whole system on one computer, and the graders must be able to inspect every piece of it.

## Decision

Run four containers with Docker Compose on a laptop or home server (`server/docker-compose.yml`):

| Service | Image | Role |
|---|---|---|
| `mosquitto` | `eclipse-mosquitto:2.0.20` | MQTT broker on port 1883, password file and ACL built from `.env` at each start. |
| `ingest` | built from `server/ingest/` (Python 3.12) | Verifies signatures, writes to PostgreSQL, acks events. |
| `postgres` | `postgres:16-alpine` | Tables `devices`, `events`, `telemetry`, `rejected`, plus the read-only role `grafana_reader`. |
| `grafana` | `grafana/grafana-oss:11.3.0` | Provisioned data source and dashboard, on `127.0.0.1:3000` only. |

`server/setup.sh` creates the secrets, and data lives in named Docker volumes, so `docker compose down` keeps it.

## Alternatives considered

- **Managed cloud** (a hosted MQTT broker, a managed database and Grafana Cloud). Less to operate, but it costs money every month and needs accounts and keys that a stranger would have to recreate. Our Progress Report estimated about $75 to $100 a month at 10× our scale, driven mostly by Grafana Cloud seats and data retention.
- **One script on a Raspberry Pi without containers.** Cheap hardware, but setup would depend on the host's packages and be harder to reproduce.

## Consequences

### Good

- Costs $0 and runs on any machine with Docker.
- One command starts everything, with pinned image versions, so a clone behaves the same on another machine.
- Every component, config file and the database schema are in the repository.

### Bad

- The server host is a single point of failure. In the 72-hour run the host laptop's disk filled, Docker Desktop stopped, and the broker, database and dashboard were down for 15 min 56 s. The box buffered its event and delivered it when the stack came back (see `docs/reliability/README.md`).
- We are the operators: updates, backups and disk space are on us (see `docs/runbook.md`).
- A laptop's IP address changes between networks, and the box has the broker address compiled in.
- Reaching the dashboard from outside the home needs extra work (a VPN such as Tailscale, or a reverse proxy with TLS).
