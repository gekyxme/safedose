// MPU-6050 lid angle, BMP280 temperature, DS3231 clock.
#pragma once
#include <Arduino.h>
#include <time.h>

namespace sensors {
struct Found {
  bool mpu, bmp, rtc, eeprom, atecc;
};

Found begin();  // call after Wire.begin()

// Lid angle in degrees away from the closed position.
// While the lid switch reports closed, the closed position is re-learned slowly.
bool lidAngle(float& degrees, bool lidSwitchClosed);

bool temperature(float& celsius);

// DS3231 keeps UTC. rtcRead fails if the clock was never set or lost power.
bool rtcRead(time_t& utc);
bool rtcWrite(time_t utc);

bool i2cPresent(uint8_t addr);
}  // namespace sensors
