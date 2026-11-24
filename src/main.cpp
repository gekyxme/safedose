#include <Arduino.h>
/*
  SafeDose firmware v0.1

  A locking pill box: the latch opens only during a dose window, reminders sound
  until the lid opens, and every event goes to an EEPROM log that is published
  (signed) over MQTT as soon as the network is available.

  Setup: copy secrets.example.h to secrets.h and fill it in. See README.md.
*/
#include <Wire.h>

#if !__has_include("secrets.h")
#error "Copy secrets.example.h to secrets.h and fill in your Wi-Fi, MQTT and key settings."
#endif

#include "cloud.h"
#include "config.h"
#include "event_log.h"
#include "hardware.h"
#include "pins.h"
#include "secrets.h"
#include "sensors.h"

enum class Mode { Locked, DoseDue, Taking, Refill, Lockout };

Mode mode = Mode::Locked;

// Lid
bool lidOpen = false;
bool lidRawLast = false;
uint32_t lidRawChangedAt = 0;
uint32_t lidClosedSince = 0;
bool tamperRaised = false;
float lidDeg = NAN;
float tempC = NAN;

// Schedule
time_t windowStart = 0, windowEnd = 0;
time_t handledWindow = 0;  // window already taken or missed
uint32_t lastReminder = 0;

// Refill, PIN
uint32_t refillUntil = 0;
bool refillLidWasOpened = false;
bool pinEntry = false;
char pinBuffer[9] = "";
uint8_t pinLength = 0;
uint32_t pinStartedAt = 0;
uint8_t wrongTries = 0;
uint32_t lockoutUntil = 0;

// Temperature
uint32_t lastTempCheck = 0;
uint32_t lastTempAlert = 0;
bool tempAlertSent = false;

const char* modeName(Mode m) {
  switch (m) {
    case Mode::Locked: return "locked";
    case Mode::DoseDue: return "dose_due";
    case Mode::Taking: return "taking";
    case Mode::Refill: return "refill";
    case Mode::Lockout: return "pin_lockout";
  }
  return "?";
}

void logEvent(evlog::Type type) {
  uint32_t seq = evlog::add(type, lidDeg, tempC, hw::isLocked());
  Serial.printf("[event] #%lu %s (lid %.1f deg, %.1f C, %u queued)\n", (unsigned long)seq, evlog::name(type), lidDeg,
                tempC, evlog::pending());
}

// ---------------- schedule ----------------
bool parseHhMm(const char* text, int& hour, int& minute) { return sscanf(text, "%d:%d", &hour, &minute) == 2; }

// Is a dose window open at `now`? Fills in its start and end.
bool currentWindow(time_t now, time_t& start, time_t& end) {
#if TEST_MODE
  const time_t period = TEST_WINDOW_EVERY_MIN * 60L;
  start = now - (now % period);
  end = start + WINDOW_LENGTH_MIN * 60L;
  return now < end;
#else
  struct tm local;
  localtime_r(&now, &local);
  for (const char* t : DOSE_TIMES) {
    int h, m;
    if (!parseHhMm(t, h, m)) continue;
    struct tm w = local;
    w.tm_hour = h;
    w.tm_min = m;
    w.tm_sec = 0;
    time_t s = mktime(&w);
    if (now >= s && now < s + WINDOW_LENGTH_MIN * 60L) {
      start = s;
      end = s + WINDOW_LENGTH_MIN * 60L;
      return true;
    }
  }
  return false;
#endif
}

time_t nextWindowStart(time_t now) {
#if TEST_MODE
  const time_t period = TEST_WINDOW_EVERY_MIN * 60L;
  return now - (now % period) + period;
#else
  struct tm local;
  localtime_r(&now, &local);
  time_t best = 0;
  for (int dayOffset = 0; dayOffset < 2 && !best; dayOffset++) {
    for (const char* t : DOSE_TIMES) {
      int h, m;
      if (!parseHhMm(t, h, m)) continue;
      struct tm w = local;
      w.tm_mday += dayOffset;
      w.tm_hour = h;
      w.tm_min = m;
      w.tm_sec = 0;
      time_t s = mktime(&w);
      if (s > now && (!best || s < best)) best = s;
    }
  }
  return best;
#endif
}

// ---------------- lid ----------------
void updateLid() {
  bool switchClosed = hw::lidSwitchClosed();
  float a;
  if (sensors::lidAngle(a, switchClosed)) lidDeg = a;
  bool raw = !switchClosed || (!isnan(lidDeg) && lidDeg > LID_OPEN_DEG);
  if (raw != lidRawLast) {
    lidRawLast = raw;
    lidRawChangedAt = millis();
  }
  if (raw != lidOpen && millis() - lidRawChangedAt > 300) {
    lidOpen = raw;
    if (!lidOpen) lidClosedSince = millis();
    if (hw::isLocked()) {
      if (lidOpen && !tamperRaised) {
        tamperRaised = true;
        logEvent(evlog::TAMPER);
        hw::alarm();
      }
      if (!lidOpen) tamperRaised = false;
    } else {
      logEvent(lidOpen ? evlog::LID_OPEN : evlog::LID_CLOSE);
    }
  }
}

bool lidClosedFor(uint32_t ms) { return !lidOpen && millis() - lidClosedSince > ms; }

// ---------------- modes ----------------
void enterLocked() {
  hw::lock();
  mode = Mode::Locked;
}

void startRefill(uint32_t seconds, evlog::Type why) {
  logEvent(why);
  hw::unlock();
  hw::confirm();
  refillUntil = millis() + seconds * 1000UL;
  refillLidWasOpened = false;
  mode = Mode::Refill;
}

void onCommand(const char* cmd, int minutes) {
  Serial.printf("[cmd] %s %d\n", cmd, minutes);
  if (strcmp(cmd, "unlock") == 0 && mode == Mode::Locked) {
    startRefill(constrain(minutes, 1, 10) * 60UL, evlog::REMOTE_UNLOCK);
  } else if (strcmp(cmd, "ping") == 0) {
    cloud::heartbeatSoon();
  }
}

void handleKey(char key) {
  if (!key) return;
  hw::chirp();
  if (mode == Mode::Lockout) return;
  if (!pinEntry) {
    if (key == '*' && mode == Mode::Locked) {
      pinEntry = true;
      pinLength = 0;
      pinStartedAt = millis();
    }
    return;
  }
  if (key == 'D') {
    pinEntry = false;
  } else if (key >= '0' && key <= '9' && pinLength < 8) {
    pinBuffer[pinLength++] = key;
    pinBuffer[pinLength] = 0;
  } else if (key == '#') {
    pinEntry = false;
    if (strcmp(pinBuffer, CAREGIVER_PIN) == 0) {
      wrongTries = 0;
      startRefill(REFILL_UNLOCK_S, evlog::REFILL);
    } else if (++wrongTries >= PIN_MAX_TRIES) {
      wrongTries = 0;
      logEvent(evlog::PIN_LOCKOUT);
      hw::alarm();
      lockoutUntil = millis() + PIN_LOCKOUT_S * 1000UL;
      mode = Mode::Lockout;
    } else {
      hw::alarm();
    }
  }
}

void runSchedule() {
  if (!cloud::timeValid()) return;
  time_t now = time(nullptr);
  time_t s, e;
  bool inWindow = currentWindow(now, s, e);

  switch (mode) {
    case Mode::Locked:
      if (inWindow && s != handledWindow && !pinEntry) {
        windowStart = s;
        windowEnd = e;
        hw::unlock();
        logEvent(evlog::WINDOW_OPEN);
        hw::remind();
        lastReminder = millis();
        mode = Mode::DoseDue;
      }
      break;
    case Mode::DoseDue:
      if (lidOpen) {
        mode = Mode::Taking;  // LID_OPEN was logged by updateLid()
      } else if (now >= windowEnd) {
        handledWindow = windowStart;
        logEvent(evlog::DOSE_MISSED);
        enterLocked();
      } else if (millis() - lastReminder > REMIND_EVERY_S * 1000UL) {
        hw::remind();
        lastReminder = millis();
      }
      break;
    case Mode::Taking:
      if (lidClosedFor(LID_CLOSED_STABLE_MS)) {
        handledWindow = windowStart;
        logEvent(evlog::DOSE_TAKEN);
        hw::confirm();
        enterLocked();
      }
      break;
    default:
      break;
  }
}

void runTimers() {
  if (mode == Mode::Refill) {
    if (lidOpen) refillLidWasOpened = true;
    if ((int32_t)(millis() - refillUntil) >= 0 && lidClosedFor(LID_CLOSED_STABLE_MS)) enterLocked();
  }
  if (mode == Mode::Lockout && (int32_t)(millis() - lockoutUntil) >= 0) enterLocked();
  if (pinEntry && millis() - pinStartedAt > 20000) pinEntry = false;

  if (millis() - lastTempCheck > TEMP_CHECK_S * 1000UL || lastTempCheck == 0) {
    lastTempCheck = millis();
    float t;
    if (sensors::temperature(t)) tempC = t;
    if (!isnan(tempC) && tempC > TEMP_HIGH_C && (!tempAlertSent || millis() - lastTempAlert > 3600000UL)) {
      tempAlertSent = true;
      lastTempAlert = millis();
      logEvent(evlog::TEMP_HIGH);
    }
  }
}

// ---------------- display ----------------
void formatClock(time_t t, char* out, size_t cap) {
  struct tm local;
  localtime_r(&t, &local);
  strftime(out, cap, "%H:%M", &local);
}

void render() {
  char l1[24], l2[24], hhmm[8] = "--:--", next[8] = "--:--";
  bool timeOk = cloud::timeValid();
  time_t now = time(nullptr);
  if (timeOk) {
    formatClock(now, hhmm, sizeof hhmm);
    formatClock(nextWindowStart(now), next, sizeof next);
  }
  char net = cloud::online() ? '*' : '!';
  char temp[8] = "  --";
  if (!isnan(tempC)) snprintf(temp, sizeof temp, "%4.1f", tempC);

  if (pinEntry) {
    char stars[9] = "";
    for (uint8_t i = 0; i < pinLength; i++) stars[i] = '*';
    stars[pinLength] = 0;
    snprintf(l1, sizeof l1, "PIN: %s", stars);
    snprintf(l2, sizeof l2, "#=OK  D=CANCEL");
  } else {
    switch (mode) {
      case Mode::Locked:
        snprintf(l1, sizeof l1, "LOCKED     %s", hhmm);
        if (!timeOk) snprintf(l2, sizeof l2, "Waiting for time");
        else if (tamperRaised) snprintf(l2, sizeof l2, "TAMPER ALERT   %c", net);
        else snprintf(l2, sizeof l2, "Next %s %sC%c", next, temp, net);
        break;
      case Mode::DoseDue:
        snprintf(l1, sizeof l1, "DOSE DUE   %s", hhmm);
        snprintf(l2, sizeof l2, "Open the lid   %c", net);
        break;
      case Mode::Taking:
        snprintf(l1, sizeof l1, "Take your dose");
        snprintf(l2, sizeof l2, "Close lid after%c", net);
        break;
      case Mode::Refill: {
        long left = max(0L, (long)(refillUntil - millis()) / 1000);
        snprintf(l1, sizeof l1, "REFILL     %ld:%02ld", left / 60, left % 60);
        snprintf(l2, sizeof l2, "Close lid=lock %c", net);
        break;
      }
      case Mode::Lockout: {
        long left = max(0L, (long)(lockoutUntil - millis()) / 1000);
        snprintf(l1, sizeof l1, "PIN LOCKED");
        snprintf(l2, sizeof l2, "Wait %ld:%02ld", left / 60, left % 60);
        break;
      }
    }
  }
  hw::show(l1, l2);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\nSafeDose %s (%s)\n", FIRMWARE_VERSION, DEVICE_ID);

  Wire.begin(pins::I2C_SDA, pins::I2C_SCL, 100000);
  hw::begin();
  hw::show("SafeDose", "starting...");

  sensors::Found f = sensors::begin();
  Serial.printf("[parts] MPU-6050 %s | BMP280 %s | DS3231 %s | EEPROM %s | ATECC608A %s\n", f.mpu ? "ok" : "MISSING",
                f.bmp ? "ok" : "MISSING", f.rtc ? "ok" : "missing", f.eeprom ? "ok" : "MISSING",
                f.atecc ? "ok" : "missing");
  if (!evlog::begin()) Serial.println(F("[log] no EEPROM: using a 32-event RAM buffer"));
  Serial.printf("[log] %u event(s) waiting from before the restart\n", evlog::pending());

  cloud::begin(onCommand);
  logEvent(evlog::BOOT);
  enterLocked();
}

void loop() {
  static uint32_t lastTick = 0;
  hw::service();
  handleKey(hw::pollKey());

  if (millis() - lastTick >= 50) {
    lastTick = millis();
    updateLid();
    runSchedule();
    runTimers();
    render();
  }
  cloud::service(modeName(mode), lidDeg, tempC);
}
