# 0005. Send at QoS 0 and confirm events with application acks

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

Events (`dose_taken`, `dose_missed`, `tamper` and so on) are the medical record and must not be lost. Heartbeats only show that the box is alive and give live readings; losing one now and then does no harm.

The firmware uses the PubSubClient library, which can only publish at QoS 0. MQTT QoS 1 would also only prove the message reached the broker, not that the ingest service verified it and stored it in the database.

## Decision

**Events: QoS 0 plus an application-level ack** (`src/cloud.cpp`, `server/ingest/ingest.py`).

1. The box publishes the oldest unsent EEPROM event on `safedose/<id>/event` at QoS 0.
2. The ingest service verifies the signature and inserts the event. The `events` table has `UNIQUE (device_id, seq)` and the insert uses `ON CONFLICT (device_id, seq) DO NOTHING`, so a resent event is stored once.
3. Ingest then publishes the event's sequence number on `safedose/<id>/ack`. It does this for duplicates too, so a lost ack is repaired by the next resend.
4. With `MQTT_REQUIRE_ACK 1` in `src/config.h`, the box keeps one event in flight. When an ack arrives, it removes every buffered event with a sequence number up to the acked one. If no ack arrives within `ACK_TIMEOUT_S` (15 s), it sends the same event again.

With `MQTT_REQUIRE_ACK 0`, the box removes an event as soon as the publish call succeeds. That is simpler but can lose events if the broker or ingest is down at that moment.

**Heartbeats: QoS 0, not stored on the box.** A heartbeat is sent every `HEARTBEAT_S` seconds and on every reconnect, but only while the box is connected. The heartbeat counter (`hb`) lets the server spot one that was sent but never stored.

## Alternatives considered

- **QoS 1 for events.** Needs a different MQTT library on the ESP32, and only confirms delivery to the broker. If ingest is down, the broker would hold the message only for a persistent session, and the box would still not know whether the database has it.
- **QoS 1 or a buffer for heartbeats.** Doubles the traffic and EEPROM writes for data that is out of date a minute later.

## Consequences

### Good

- An event leaves the box only once it is in the database. This was tested by accident in the 72-hour run: after the server outage, the box reconnected at 20:02:29, two seconds before ingest subscribed at 20:02:31. The first send of event #216 reached no one. Fifteen seconds later the box resent it and it was stored (20:02:44). All 74 events of the run arrived.
- Duplicates are harmless because of the UNIQUE constraint.
- No extra library or broker features are needed.

### Bad

- Only one event is in flight at a time, so draining a full buffer takes a round trip per event.
- Heartbeats can be lost. In the 72-hour run two were sent and never stored: #1373, sent at the same 20:02:29 reconnect before ingest subscribed, and #2147 on Dec 4, sent after the broker had already closed the box's connection. Both were accepted losses.
- The ack topic is not signed. Only the broker ACL stops another client from acking events that were never stored.
