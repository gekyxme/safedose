// Event log: a ring buffer in the 24LC32A EEPROM, so events survive Wi-Fi outages and reboots.
#pragma once
#include <Arduino.h>

namespace evlog {

enum Type : uint8_t {
  BOOT = 1,
  WINDOW_OPEN,
  LID_OPEN,
  LID_CLOSE,
  DOSE_TAKEN,
  DOSE_MISSED,
  REFILL,
  PIN_LOCKOUT,
  TAMPER,
  TEMP_HIGH,
  REMOTE_UNLOCK,
};

struct Record {
  uint32_t seq;
  uint32_t ts;       // UTC seconds, 0 if the time wasn't known yet
  uint8_t type;
  uint8_t flags;     // bit 0: latch locked
  int16_t lidDeci;   // lid angle x10
  int16_t tempDeci;  // temperature x10
  uint8_t reserved[2];
};
static_assert(sizeof(Record) == 16, "Record must be 16 bytes to fit EEPROM pages evenly");

bool begin();  // false: no EEPROM, a small RAM buffer is used instead
uint32_t add(Type type, float lidDeg, float tempC, bool locked);
bool oldest(Record& out);  // oldest event not yet confirmed sent
void dropOldest();
uint16_t pending();
const char* name(uint8_t type);

}  // namespace evlog
