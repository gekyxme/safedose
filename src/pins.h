// SafeDose (Project B) pin map. Matches the 3D bench layout.
#pragma once
#include <Arduino.h>

namespace pins {
constexpr uint8_t I2C_SDA = 21;
constexpr uint8_t I2C_SCL = 22;

constexpr uint8_t SERVO = 13;        // SG90 signal (orange)
constexpr uint8_t BUZZER = 27;       // passive piezo
constexpr uint8_t LED_LOCKED = 2;    // red LED through 330 ohm (also the on-board LED)
constexpr uint8_t LID_SWITCH = 32;   // tactile switch to GND, internal pull-up

// 4x4 keypad: rows are driven, columns are read
constexpr uint8_t KEYPAD_ROWS[4] = {33, 25, 26, 14};  // R1..R4
constexpr uint8_t KEYPAD_COLS[4] = {4, 34, 15, 35};   // C1..C4 (34 and 35 have external 10k pull-ups)

// 16x2 LCD in 4-bit mode (RW tied to GND)
constexpr uint8_t LCD_RS = 16;  // RX2
constexpr uint8_t LCD_E = 17;   // TX2
constexpr uint8_t LCD_D4 = 18;
constexpr uint8_t LCD_D5 = 19;
constexpr uint8_t LCD_D6 = 23;
constexpr uint8_t LCD_D7 = 5;
}  // namespace pins

namespace i2c_addr {
constexpr uint8_t EEPROM = 0x50;      // 24LC32A event buffer
constexpr uint8_t RTC_EEPROM = 0x57;  // AT24C32 on the DS3231 module (unused)
constexpr uint8_t ATECC = 0x60;       // ATECC608A
constexpr uint8_t RTC = 0x68;         // DS3231
constexpr uint8_t MPU = 0x69;         // MPU-6050 with AD0 tied to 3V3
constexpr uint8_t BMP = 0x76;         // BMP280 with SDO tied to GND
}  // namespace i2c_addr

constexpr char KEYMAP[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'},
};
