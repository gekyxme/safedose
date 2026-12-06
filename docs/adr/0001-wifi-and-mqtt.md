# 0001. Use Wi-Fi and MQTT, not LoRa or BLE

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

The box must tell a caregiver, within seconds, that a dose was taken or missed, that someone tampered with the lid, or that the box went offline. The server must also be able to reach the box, for example to unlock it remotely. Our users are elderly people living at home. The box sits on a table and is plugged into the wall, so battery life is not a constraint. Most homes already have Wi-Fi. Many of our users do not carry a smartphone or keep one nearby.

## Decision

The ESP32 joins the home's 2.4 GHz Wi-Fi and talks MQTT to a Mosquitto broker on the server.

- The box publishes events to `safedose/<id>/event` and heartbeats to `safedose/<id>/hb`.
- It subscribes to `safedose/<id>/ack` (event confirmations) and `safedose/<id>/cmd` (signed commands), so the server can push to the box without polling.
- When it connects, it registers a retained last-will message `offline` on `safedose/<id>/status`, then publishes `online`. If the box disappears without disconnecting, the broker publishes `offline` for it after the keep-alive (30 s) runs out.

## Alternatives considered

- **LoRa / LoRaWAN.** Long range and very low power, but it needs a gateway in or near the home, offers only a few kbps, and duty-cycle limits restrict how often the box may send and how quickly the server can reach it. A home device that is already plugged in gains little from it.
- **Bluetooth Low Energy.** Cheap and built into the ESP32, but it needs a phone or hub within range to relay data to the internet. Our users often lack one, and a phone that leaves the house takes the connection with it.
- **HTTP polling over Wi-Fi.** Works through any firewall, but the server could only reach the box when the box asks, and offline detection would need our own timers.

## Consequences

### Good

- No extra hardware: the home router is the gateway.
- Push in both directions: events arrive in under a second, and commands reach the box right away.
- Offline detection for free through the last-will message.
- MQTT topics map cleanly onto per-box ACL rules (see `server/mosquitto/acl`).

### Bad

- Wi-Fi draws far more power than LoRa or BLE. Acceptable because the box is mains powered, but it rules out a battery-only version.
- The ESP32 supports only 2.4 GHz networks, and each box needs the Wi-Fi password at build time (`src/secrets.h`).
- The box depends on the home network and the broker host. Brief drops do happen: in the 72-hour run the broker timed out the box's connection once and one heartbeat was lost (see `docs/reliability/README.md`).
- MQTT runs without TLS for now (see the security notes in the root README).
