// SafeDose settings you are expected to tune. Secrets live in secrets.h.
#pragma once


#define DEVICE_ID "sd01"
#define FIRMWARE_VERSION "0.2.0-72h"   // tags every heartbeat from this run, used by the SQL below

// Local time zone (POSIX format). Pacific with daylight saving:
#define TIMEZONE "PST8PDT,M3.2.0,M11.1.0"

// ---------- Dose schedule ----------
// TEST_MODE 1: a dose window opens every TEST_WINDOW_EVERY_MIN minutes (use for the 72-hour run).
// TEST_MODE 0: windows open at the local times in DOSE_TIMES.
#define TEST_MODE 1
#define TEST_WINDOW_EVERY_MIN 120      // a window every 2 h (36 over 72 h)
static const char* const DOSE_TIMES[] = {"08:00", "20:00"};
#define WINDOW_LENGTH_MIN 30

// ---------- Latch ----------
#define SERVO_LOCKED_DEG 0
#define SERVO_UNLOCKED_DEG 90

// ---------- Lid ----------
#define LID_OPEN_DEG 25.0f       // MPU-6050 angle that counts as "open"
#define LID_CLOSED_STABLE_MS 2000 // lid must stay closed this long before relocking

// ---------- Reminders, PIN, temperature ----------
#define REMIND_EVERY_S 600
#define REFILL_UNLOCK_S 120
#define PIN_MAX_TRIES 5
#define PIN_LOCKOUT_S 300
#define TEMP_HIGH_C 30.0f
#define TEMP_CHECK_S 60

// ---------- Network ----------
#define HEARTBEAT_S 60                 // 4,320 expected over 72 h
// 1: an event leaves the EEPROM only after the server publishes its seq on safedose/<id>/ack.
// 0: an event leaves the EEPROM as soon as the broker accepts it (fine for the first slice).
#define MQTT_REQUIRE_ACK 1             // an event leaves EEPROM only after the server confirms it
#define ACK_TIMEOUT_S 15
