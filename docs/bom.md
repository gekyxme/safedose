# Bill of materials

Everything needed to build one SafeDose prototype on a breadboard. Pin connections are in the root [README](../README.md#pin-map).

## Prototype (one box)

Prices we did not record are marked "not recorded". "Kit" means the part came from the loaned course kit.

| Part | Purpose | Quantity | Source / part number | Unit price | Notes |
|---|---|---|---|---|---|
| ESP32 DevKit V1 | Microcontroller: schedule, Wi-Fi, MQTT, signing | 1 | Course kit | kit | 2.4 GHz Wi-Fi only. |
| MPU-6050 module | Lid angle (accelerometer) | 1 | Course kit | kit | AD0 tied to 3V3, so it answers at 0x69. |
| BMP280 module | Box temperature | 1 | Course kit | kit | SDO tied to GND (0x76). |
| ATECC608A module | Secure element (detected only, not used) | 1 | Course kit | kit | On loan: never lock its configuration. See [ADR 0002](adr/0002-hmac-instead-of-atecc608a-ecdsa.md). |
| SG90 micro servo | Latch | 1 | Course kit | kit | Signal on GPIO 13. |
| Passive buzzer | Reminders, alarm, key clicks | 1 | Course kit | kit | GPIO 27. |
| Red LED | Locked indicator | 1 | Course kit | kit | GPIO 2, through the 330 Ω resistor. |
| Parallax 4×4 matrix membrane keypad | Caregiver PIN entry | 1 | Mouser 619-27899 | not recorded | Rows GPIO 33, 25, 26, 14. Columns GPIO 4, 34, 15, 35. |
| Lumex LCM-S01602DSR/A 16×2 character LCD | Status display | 1 | Mouser 696-LCM-S01602DSRA | not recorded | Reflective, no backlight. 4-bit mode. |
| Microchip 24LC32A-I/P EEPROM (4 KB, DIP-8) | Event buffer (253 events) | 1 | Mouser 579-24LC32A-I/P | not recorded | I2C 0x50, A0 to A2 tied to GND. |
| Solderless breadboard, 830 points | Prototype wiring | 1 | Mouser order | not recorded | |
| Resistor 330 Ω | LED current limit | 1 | Mouser order | not recorded | |
| Resistor 10 kΩ | Pull-ups on keypad columns GPIO 34 and 35 | 2 | Mouser order | not recorded | These pins have no internal pull-up. |
| Resistor 1.2 kΩ | LCD contrast: V0 to GND, two in series | 2 | Mouser order | not recorded | One alone, or V0 straight to GND, gives black blocks. |
| Capacitor 470 µF | Bulk capacitor on the 5 V rail for the servo's start-up current | 1 | Mouser order | not recorded | Placement is not recorded in the repo. |
| Tactile switch | Lid switch | 1 | Mouser order | not recorded | GPIO 32 to GND. Pressed means closed. |
| DS3231 RTC module (ZS-042) with CR2032 cell | Real-time clock that keeps time offline | 1 | Bought separately | not recorded | I2C 0x68. Its on-board AT24C32 (0x57) is not used. |
| Jumper wires, female-to-male | Module connections | 1 set | Bought separately | not recorded | |
| Jumper wires, male-to-male | Breadboard connections | 1 set | Bought separately | not recorded | |

Also needed: a USB cable and a 5 V USB power source for the ESP32, and a computer with Docker for the server.

## Estimate at 1,000 units

**This is an estimate, not a quote.** It assumes a custom PCB with an ESP32 module instead of the DevKit, and typical prices at 1,000-unit volume.

| Item | Unit cost (estimate) |
|---|---|
| ESP32-WROOM module | $2.80 |
| DS3231 + coin cell | $2.50 |
| MPU-6050 | $1.20 |
| BMP280 | $0.90 |
| ATECC608A | $0.70 |
| 24LC32A EEPROM | $0.25 |
| Servo latch | $1.50 |
| 16×2 LCD | $1.50 |
| 4×4 keypad | $0.60 |
| Buzzer, LED, regulator, USB-C connector, passives | $1.00 |
| PCB | $0.80 |
| Enclosure | $2.50 |
| 5 V power adapter | $1.80 |
| Assembly and test | $2.00 |
| **Total** | **$20.05 (about $20 per unit)** |

Not included: one-time costs such as enclosure tooling and certification, and the server, which is shared by all boxes.
