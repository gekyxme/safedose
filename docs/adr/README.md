# Architecture decision records

Each record explains one design decision: the problem, what we chose, what we rejected and what it costs us. All five were recorded on 2026-12-06, at the end of the project, and describe decisions made during the quarter.

| # | Decision | Status |
|---|---|---|
| [0001](0001-wifi-and-mqtt.md) | Use Wi-Fi and MQTT, not LoRa or BLE | Accepted |
| [0002](0002-hmac-instead-of-atecc608a-ecdsa.md) | Sign messages with HMAC-SHA256, not ECDSA on the ATECC608A | Accepted |
| [0003](0003-self-hosted-docker-stack.md) | Self-host the server with Docker Compose, not a managed cloud | Accepted |
| [0004](0004-offline-first-eeprom-and-rtc.md) | Offline first: DS3231 clock and an EEPROM event buffer | Accepted |
| [0005](0005-qos0-with-application-acks.md) | Send at QoS 0 and confirm events with application acks | Accepted |

## Template

```markdown
# NNNN. Title

- **Status:** Proposed | Accepted | Superseded by NNNN
- **Date:** YYYY-MM-DD

## Context
## Decision
## Alternatives considered
## Consequences
### Good
### Bad
```
