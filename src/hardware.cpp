#include "hardware.h"

#include <ESP32Servo.h>
#include <LiquidCrystal.h>

#include "config.h"
#include "pins.h"

namespace {
LiquidCrystal lcd(pins::LCD_RS, pins::LCD_E, pins::LCD_D4, pins::LCD_D5, pins::LCD_D6, pins::LCD_D7);
Servo latch;
bool latchLocked = true;
uint32_t latchDetachAt = 0;
char shownLine1[17] = "", shownLine2[17] = "";
uint32_t lastLcdInit = 0;

// The servo's start-up current dips the 5V rail and can reset the LCD controller (it then shows a
// row of blocks). Re-initialise after every latch move, and once a minute as a safety net.
void lcdInit() {
  lcd.begin(16, 2);
  shownLine1[0] = shownLine2[0] = 0;  // force show() to redraw both lines
  lastLcdInit = millis();
}

// ---- buzzer: a tiny sequencer of {frequency, duration} steps ----
struct Step { uint16_t hz; uint16_t ms; };
Step pattern[8];
uint8_t patternLen = 0, patternPos = 0;
uint32_t stepEndsAt = 0;

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void toneOut(uint32_t hz) { ledcWriteTone(pins::BUZZER, hz); }
void buzzerBegin() { ledcAttach(pins::BUZZER, 2000, 8); toneOut(0); }
#else
constexpr uint8_t BUZZER_CH = 6;  // LEDC timer 3, away from the servo's timer 0
void toneOut(uint32_t hz) { ledcWriteTone(BUZZER_CH, hz); }
void buzzerBegin() { ledcSetup(BUZZER_CH, 2000, 8); ledcAttachPin(pins::BUZZER, BUZZER_CH); toneOut(0); }
#endif

void play(std::initializer_list<Step> steps) {
  patternLen = 0;
  for (const Step& s : steps) {
    if (patternLen < 8) pattern[patternLen++] = s;
  }
  patternPos = 0;
  stepEndsAt = 0;  // start on the next service() call
}

void moveLatch(int deg) {
  if (!latch.attached()) latch.attach(pins::SERVO, 500, 2400);
  latch.write(deg);
  latchDetachAt = millis() + 700;
}

// ---- keypad ----
char scanKeypad() {
  char key = 0;
  for (uint8_t r = 0; r < 4; r++) {
    pinMode(pins::KEYPAD_ROWS[r], OUTPUT);
    digitalWrite(pins::KEYPAD_ROWS[r], LOW);
    delayMicroseconds(30);
    for (uint8_t c = 0; c < 4; c++) {
      if (digitalRead(pins::KEYPAD_COLS[c]) == LOW) key = KEYMAP[r][c];
    }
    pinMode(pins::KEYPAD_ROWS[r], INPUT);  // high-Z when not selected
  }
  return key;
}
}  // namespace

namespace hw {

void begin() {
  pinMode(pins::LED_LOCKED, OUTPUT);
  pinMode(pins::LID_SWITCH, INPUT_PULLUP);
  for (uint8_t r = 0; r < 4; r++) pinMode(pins::KEYPAD_ROWS[r], INPUT);
  pinMode(pins::KEYPAD_COLS[0], INPUT_PULLUP);
  pinMode(pins::KEYPAD_COLS[1], INPUT);  // GPIO 34: external 10k pull-up
  pinMode(pins::KEYPAD_COLS[2], INPUT_PULLUP);
  pinMode(pins::KEYPAD_COLS[3], INPUT);  // GPIO 35: external 10k pull-up

  ESP32PWM::allocateTimer(0);
  latch.setPeriodHertz(50);
  buzzerBegin();
  lock();
  delay(700);  // let the servo finish moving before the LCD starts
  latch.detach();
  lcdInit();
}

void show(const char* line1, const char* line2) {
  char a[17], b[17];
  snprintf(a, sizeof a, "%-16.16s", line1);
  snprintf(b, sizeof b, "%-16.16s", line2);
  if (strcmp(a, shownLine1) != 0) {
    lcd.setCursor(0, 0);
    lcd.print(a);
    strcpy(shownLine1, a);
  }
  if (strcmp(b, shownLine2) != 0) {
    lcd.setCursor(0, 1);
    lcd.print(b);
    strcpy(shownLine2, b);
  }
}

char pollKey() {
  static char last = 0, reported = 0;
  static uint32_t changedAt = 0;
  char k = scanKeypad();
  if (k != last) {
    last = k;
    changedAt = millis();
  }
  if (millis() - changedAt > 30 && k != reported) {
    reported = k;
    return k;  // 0 on release
  }
  return 0;
}

void lock() {
  moveLatch(SERVO_LOCKED_DEG);
  latchLocked = true;
  setLed(true);
}

void unlock() {
  moveLatch(SERVO_UNLOCKED_DEG);
  latchLocked = false;
  setLed(false);
}

bool isLocked() { return latchLocked; }

void chirp() { play({{3000, 40}}); }
void remind() { play({{2000, 150}, {0, 100}, {2000, 150}, {0, 100}, {2600, 300}}); }
void alarm() { play({{3200, 200}, {0, 80}, {3200, 200}, {0, 80}, {3200, 200}, {0, 80}, {3200, 400}}); }
void confirm() { play({{2000, 80}, {2600, 120}}); }

void service() {
  uint32_t now = millis();
  if (patternPos < patternLen && (int32_t)(now - stepEndsAt) >= 0) {
    toneOut(pattern[patternPos].hz);
    stepEndsAt = now + pattern[patternPos].ms;
    patternPos++;
  } else if (patternPos >= patternLen && patternLen > 0 && (int32_t)(now - stepEndsAt) >= 0) {
    toneOut(0);
    patternLen = 0;
  }
  if (latch.attached() && (int32_t)(now - latchDetachAt) >= 0) {
    latch.detach();
    lcdInit();  // the move may have reset the LCD
  }
  if (now - lastLcdInit > 60000UL) lcdInit();
}

void setLed(bool on) { digitalWrite(pins::LED_LOCKED, on ? HIGH : LOW); }

bool lidSwitchClosed() { return digitalRead(pins::LID_SWITCH) == LOW; }

}  // namespace hw