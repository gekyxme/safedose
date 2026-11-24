// LCD, keypad, latch servo, buzzer, LED and lid switch.
#pragma once
#include <Arduino.h>

namespace hw {
void begin();

// 16x2 LCD. Only redraws when the text changes.
void show(const char* line1, const char* line2);

// Returns the key that was just pressed, or 0.
char pollKey();

// Latch. The servo is powered only while it moves.
void lock();
void unlock();
bool isLocked();

// Buzzer patterns run in the background; call service() every loop.
void chirp();       // short key click
void remind();      // dose reminder
void alarm();       // tamper / PIN lockout
void confirm();     // accepted
void service();

void setLed(bool on);
bool lidSwitchClosed();
}  // namespace hw
