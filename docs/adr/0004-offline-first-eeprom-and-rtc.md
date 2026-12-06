# 0004. Offline first: DS3231 clock and an EEPROM event buffer

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

The box's main job is to open at the right time and remind the user. That must not depend on the home Wi-Fi or on our server, both of which will sometimes be down. The dose log must also survive outages and power cuts: an event lost during an outage is a hole in the caregiver's record.

## Decision

**Time comes from a DS3231 real-time clock first.** At boot the firmware reads the DS3231, which keeps UTC on its CR2032 cell, and sets the system clock from it (`[time] set from DS3231`). It then starts NTP (`pool.ntp.org`, `time.nist.gov`). Whenever NTP syncs, the firmware writes the corrected time back to the DS3231 (`[time] NTP synced, DS3231 updated`). The schedule runs from the system clock, so windows open on time with no network. Until some valid time is known, the LCD shows `Waiting for time` and no window opens.

**Events go to a ring buffer in a 24LC32A EEPROM before they are sent** (`src/event_log.cpp`):

- The 4 KB EEPROM holds a 32-byte header (magic `SD`, head, tail) and 16-byte records, two per 32-byte page, so a record never crosses a page boundary.
- That gives (4096 - 32) / 16 = 254 slots. One slot always stays empty to tell a full buffer from an empty one, so the buffer holds **253 unsent events**. When it is full, the oldest unsent event is dropped.
- Each record holds the sequence number, the box's UTC timestamp, the event type, the latch state, the lid angle and the temperature.
- The next sequence number is kept in the ESP32's flash (NVS), so numbering continues across reboots.
- An event is removed only after it is sent (or, with `MQTT_REQUIRE_ACK 1`, after the server acknowledges it; see ADR 0005).
- If the EEPROM is missing, the firmware falls back to a 32-slot buffer in RAM and prints `[log] no EEPROM: using a 32-event RAM buffer`.

## Alternatives considered

- **NTP only.** Simpler, but after a power cut with no Wi-Fi the box would not know the time, and no dose window would open.
- **Store events in the ESP32's flash.** No extra chip, but flash wears faster under frequent small writes and is shared with the firmware and NVS. A separate EEPROM is cheap ($0.25 at volume) and rated for about a million write cycles.
- **Keep events in RAM.** Lost on every reboot or power cut.

## Consequences

### Good

- The schedule and the log survive Wi-Fi loss, server outages and reboots. During the 72-hour run's 16-minute server outage the box opened its 20:00 window on time, held the event and delivered it 2 min 44 s late with its original box timestamp.
- Each event carries the box's own time, so the dashboard shows when it happened, not just when it arrived.
- Sequence numbers make lost events visible on the server.

### Bad

- Two more parts on the I2C bus, and a coin cell to replace eventually.
- The buffer only fills while the box is offline. A taken dose logs about four events (`window_open`, `lid_open`, `lid_close`, `dose_taken`), so on a twice-a-day schedule 253 events last about a month offline. After that, the oldest unsent events are overwritten.
- The EEPROM is not encrypted or authenticated. Someone with physical access can read or change the buffer. Events are signed only when they are sent.
- The header is rewritten on every add and remove, which is the EEPROM's busiest page.
