#include "sensors.h"

#include <Adafruit_BMP280.h>
#include <Wire.h>

#include "pins.h"

namespace {
Adafruit_BMP280 bmp;
bool haveMpu = false, haveBmp = false, haveRtc = false;
float refX = 0, refY = 0, refZ = 1;
bool refSet = false;

bool writeReg(uint8_t addr, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t addr, uint8_t reg, uint8_t* buf, uint8_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr, (int)len) != len) return false;
  for (uint8_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

uint8_t bcd2bin(uint8_t v) { return v - 6 * (v >> 4); }
uint8_t bin2bcd(uint8_t v) { return v + 6 * (v / 10); }

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

bool readAccel(float& x, float& y, float& z) {
  uint8_t b[6];
  if (!readRegs(i2c_addr::MPU, 0x3B, b, 6)) return false;
  x = (int16_t)(b[0] << 8 | b[1]) / 16384.0f;
  y = (int16_t)(b[2] << 8 | b[3]) / 16384.0f;
  z = (int16_t)(b[4] << 8 | b[5]) / 16384.0f;
  return true;
}
}  // namespace

namespace sensors {

bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

Found begin() {
  Found f{};
  // Wake the ATECC608A (it ignores its address while asleep) before probing it.
  Wire.beginTransmission(0x00);
  Wire.endTransmission();
  delay(3);
  f.atecc = i2cPresent(i2c_addr::ATECC);
  f.eeprom = i2cPresent(i2c_addr::EEPROM);

  haveMpu = i2cPresent(i2c_addr::MPU);
  if (haveMpu) {
    writeReg(i2c_addr::MPU, 0x6B, 0x00);  // wake, internal clock
    writeReg(i2c_addr::MPU, 0x1C, 0x00);  // +-2 g
    writeReg(i2c_addr::MPU, 0x1A, 0x03);  // 44 Hz low-pass
  }
  f.mpu = haveMpu;

  haveBmp = bmp.begin(i2c_addr::BMP, BMP280_CHIPID) || bmp.begin(i2c_addr::BMP, 0x60 /* BME280 clone */);
  f.bmp = haveBmp;

  haveRtc = i2cPresent(i2c_addr::RTC);
  f.rtc = haveRtc;
  return f;
}

bool lidAngle(float& degrees, bool lidSwitchClosed) {
  if (!haveMpu) return false;
  float x, y, z;
  if (!readAccel(x, y, z)) return false;
  if (!refSet) {
    refX = x; refY = y; refZ = z;
    refSet = true;
  } else if (lidSwitchClosed) {
    // Slowly follow the closed position so the box can sit at any tilt.
    refX += 0.05f * (x - refX);
    refY += 0.05f * (y - refY);
    refZ += 0.05f * (z - refZ);
  }
  float dot = x * refX + y * refY + z * refZ;
  float mag = sqrtf(x * x + y * y + z * z) * sqrtf(refX * refX + refY * refY + refZ * refZ);
  if (mag < 0.01f) return false;
  degrees = acosf(constrain(dot / mag, -1.0f, 1.0f)) * 180.0f / PI;
  return true;
}

bool temperature(float& celsius) {
  if (!haveBmp) return false;
  float t = bmp.readTemperature();
  if (isnan(t)) return false;
  celsius = t;
  return true;
}

bool rtcRead(time_t& utc) {
  if (!haveRtc) return false;
  uint8_t status = 0;
  if (!readRegs(i2c_addr::RTC, 0x0F, &status, 1) || (status & 0x80)) return false;  // never set / lost power
  uint8_t r[7];
  if (!readRegs(i2c_addr::RTC, 0x00, r, 7)) return false;
  int sec = bcd2bin(r[0] & 0x7F), min = bcd2bin(r[1]), hour = bcd2bin(r[2] & 0x3F);
  int day = bcd2bin(r[4]), month = bcd2bin(r[5] & 0x1F), year = 2000 + bcd2bin(r[6]);
  utc = (time_t)daysFromCivil(year, month, day) * 86400 + hour * 3600 + min * 60 + sec;
  return year >= 2024;
}

bool rtcWrite(time_t utc) {
  if (!haveRtc) return false;
  struct tm u;
  gmtime_r(&utc, &u);
  uint8_t r[8] = {0x00, bin2bcd(u.tm_sec), bin2bcd(u.tm_min), bin2bcd(u.tm_hour), (uint8_t)(u.tm_wday + 1),
                  bin2bcd(u.tm_mday), bin2bcd(u.tm_mon + 1), bin2bcd(u.tm_year - 100)};
  Wire.beginTransmission(i2c_addr::RTC);
  Wire.write(r, 8);
  if (Wire.endTransmission() != 0) return false;
  uint8_t status = 0;
  readRegs(i2c_addr::RTC, 0x0F, &status, 1);
  return writeReg(i2c_addr::RTC, 0x0F, status & ~0x80);  // clear "oscillator stopped"
}

}  // namespace sensors
