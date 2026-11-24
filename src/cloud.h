// Wi-Fi, time sync, MQTT, and message signing.
#pragma once
#include <Arduino.h>

namespace cloud {

// Called for each verified command from the server: "unlock" (with minutes) or "ping".
using CommandHandler = void (*)(const char* cmd, int minutes);

void begin(CommandHandler onCommand);

// Keeps Wi-Fi and MQTT up, sends queued events, sends heartbeats. Call every loop.
// state, lidDeg and tempC are included in heartbeats.
void service(const char* state, float lidDeg, float tempC);

bool online();         // MQTT connected
bool timeValid();      // wall-clock time known (RTC or NTP)
void heartbeatSoon();  // send a heartbeat on the next service()

}  // namespace cloud
