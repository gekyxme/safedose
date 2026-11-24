#include "event_log.h"

#include <Preferences.h>
#include <Wire.h>
#include <time.h>

#include "pins.h"

namespace {
// EEPROM layout: header in the first 32-byte page, then 16-byte records (two per page, never split).
constexpr uint16_t HEADER_ADDR = 0x0000;
constexpr uint16_t FIRST_RECORD = 0x0020;
constexpr uint16_t SLOTS = (4096 - FIRST_RECORD) / sizeof(evlog::Record);  // 254
constexpr uint16_t MAGIC = 0x5344;  // "SD"

struct Header {
  uint16_t magic;
  uint16_t head;  // next slot to write
  uint16_t tail;  // oldest unsent slot
  uint16_t reserved;
};

bool useEeprom = false;
Header header{};
Preferences prefs;
uint32_t nextSeq = 1;

// RAM fallback if the EEPROM isn't there
constexpr uint16_t RAM_SLOTS = 32;
evlog::Record ramLog[RAM_SLOTS];

bool waitReady() {
  for (int i = 0; i < 25; i++) {
    Wire.beginTransmission(i2c_addr::EEPROM);
    if (Wire.endTransmission() == 0) return true;  // ACK: write cycle finished
    delay(1);
  }
  return false;
}

bool eepromWrite(uint16_t addr, const void* data, uint8_t len) {
  Wire.beginTransmission(i2c_addr::EEPROM);
  Wire.write(addr >> 8);
  Wire.write(addr & 0xFF);
  Wire.write((const uint8_t*)data, len);
  if (Wire.endTransmission() != 0) return false;
  return waitReady();
}

bool eepromRead(uint16_t addr, void* data, uint8_t len) {
  Wire.beginTransmission(i2c_addr::EEPROM);
  Wire.write(addr >> 8);
  Wire.write(addr & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)i2c_addr::EEPROM, (int)len) != len) return false;
  uint8_t* p = (uint8_t*)data;
  for (uint8_t i = 0; i < len; i++) p[i] = Wire.read();
  return true;
}

uint16_t slots() { return useEeprom ? SLOTS : RAM_SLOTS; }
uint16_t slotAddr(uint16_t slot) { return FIRST_RECORD + slot * sizeof(evlog::Record); }
void saveHeader() {
  if (useEeprom) eepromWrite(HEADER_ADDR, &header, sizeof header);
}
}  // namespace

namespace evlog {

bool begin() {
  prefs.begin("safedose", false);
  nextSeq = prefs.getUInt("seq", 1);

  Wire.beginTransmission(i2c_addr::EEPROM);
  useEeprom = Wire.endTransmission() == 0;
  if (useEeprom) {
    if (!eepromRead(HEADER_ADDR, &header, sizeof header) || header.magic != MAGIC || header.head >= SLOTS ||
        header.tail >= SLOTS) {
      header = {MAGIC, 0, 0, 0};
      saveHeader();
    }
  } else {
    header = {MAGIC, 0, 0, 0};
  }
  return useEeprom;
}

uint32_t add(Type type, float lidDeg, float tempC, bool locked) {
  Record r{};
  r.seq = nextSeq++;
  time_t now = time(nullptr);
  r.ts = now > 1700000000 ? (uint32_t)now : 0;
  r.type = type;
  r.flags = locked ? 1 : 0;
  r.lidDeci = isnan(lidDeg) ? INT16_MIN : (int16_t)lroundf(lidDeg * 10);
  r.tempDeci = isnan(tempC) ? INT16_MIN : (int16_t)lroundf(tempC * 10);
  prefs.putUInt("seq", nextSeq);

  if (useEeprom) eepromWrite(slotAddr(header.head), &r, sizeof r);
  else ramLog[header.head] = r;

  header.head = (header.head + 1) % slots();
  if (header.head == header.tail) header.tail = (header.tail + 1) % slots();  // full: drop the oldest
  saveHeader();
  return r.seq;
}

bool oldest(Record& out) {
  if (header.head == header.tail) return false;
  if (useEeprom) return eepromRead(slotAddr(header.tail), &out, sizeof out);
  out = ramLog[header.tail];
  return true;
}

void dropOldest() {
  if (header.head == header.tail) return;
  header.tail = (header.tail + 1) % slots();
  saveHeader();
}

uint16_t pending() { return (header.head + slots() - header.tail) % slots(); }

const char* name(uint8_t type) {
  switch (type) {
    case BOOT: return "boot";
    case WINDOW_OPEN: return "window_open";
    case LID_OPEN: return "lid_open";
    case LID_CLOSE: return "lid_close";
    case DOSE_TAKEN: return "dose_taken";
    case DOSE_MISSED: return "dose_missed";
    case REFILL: return "refill";
    case PIN_LOCKOUT: return "pin_lockout";
    case TAMPER: return "tamper";
    case TEMP_HIGH: return "temp_high";
    case REMOTE_UNLOCK: return "remote_unlock";
    default: return "unknown";
  }
}

}  // namespace evlog
