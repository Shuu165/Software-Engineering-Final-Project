// FairBump — configuration (firmware v0.2)
// [CONFIRMED] = measured on the bench. [CHECK] = put in your own value before the demo.
#pragma once
#include <Arduino.h>

// ---------------- Features: 1 = on, 0 = off ----------------
// Switch a part off if it is missing or broken; the bump still works without it.
#define USE_LCD         1   // 16x2 LCD with I2C backpack
#define USE_ULTRASONIC  1   // bump-area check + "car has passed"
#define USE_RTC         1   // active hours from the DS3231
#define USE_RFID        0   // emergency tag. Set to 1 only if 05_rfid shows 0x82 and reads the tag

// ---------------- Pins (Arduino Uno) ----------------
const uint8_t PIN_IR_A     = 2;    // beam A (E18-D80NK black wire), interrupt INT0
const uint8_t PIN_IR_B     = 3;    // beam B (E18-D80NK black wire), interrupt INT1
const uint8_t PIN_LIMIT    = 4;    // limit switch to GND, pressed = bump RAISED
const uint8_t PIN_BUZZER   = 5;    // active buzzer module, I/O pin
const uint8_t PIN_SERVO    = 6;
const uint8_t PIN_US_TRIG  = 7;    // ultrasonic, mounted looking DOWN at the bump
const uint8_t PIN_US_ECHO  = 8;
const uint8_t PIN_RFID_RST = 9;
const uint8_t PIN_RFID_SS  = 10;
const uint8_t PIN_LED      = A0;   // red LED via 220 ohm
// LCD: SDA = A4, SCL = A5.  RTC: the Uno's SDA/SCL sockets next to AREF (same bus).

// ---------------- Speed measurement (FR-01, INT-01) ----------------
const uint8_t BEAM_BLOCKED      = LOW;    // [CONFIRMED] E18 output: 4.8 V clear, 0.01 V detecting
const float   SENSOR_DISTANCE_M = 0.20;   // [CHECK] centre-to-centre of the two lenses on the road
const unsigned long SENSOR_TIMEOUT_MS = 2000;  // B must follow A within 2 s
const unsigned long REARM_LOCKOUT_MS  = 500;   // ignore re-triggers right after a pass

// ---------------- Decision rule (FR-02) ----------------
const float SPEED_LIMIT_MPS = 0.35;   // 30 km/h at 1:24 scale
const float LIMIT_TOLERANCE = 0.0;    // TI-01 band, e.g. 0.05 = raise only above 0.3675 m/s

// ---------------- Bump actuator (INT-02, NFR-02) ----------------
const int SERVO_LOWERED_ANGLE = 0;    // [CHECK] your flat angle
const int SERVO_RAISED_ANGLE  = 85;   // [CHECK] your raised angle (85 from your test)
const unsigned long CONFIRM_TIMEOUT_MS = 500;   // limit switch must close within 0.5 s
const unsigned long HOLD_MS            = 3000;  // backup: lower after 3 s even if no car was seen
const unsigned long LOWER_SETTLE_MS    = 400;   // time allowed for the servo to go flat

// ---------------- Bump area sensor (ultrasonic) ----------------
const float OCCUPIED_MARGIN_CM       = 3.0;    // closer than (baseline - 3 cm) = something on the bump
const unsigned long US_TIMEOUT_US    = 6000;   // max wait per ping (about 1 m); keeps the loop fast
const unsigned long US_PING_EVERY_MS = 60;     // HC-SR04 needs about 60 ms between pings
const unsigned long PASS_CLEAR_MS    = 300;    // bump area clear this long after the car = "car has passed"

// ---------------- Active hours (RTC) ----------------
const uint8_t ACTIVE_START_H = 6,  ACTIVE_START_M = 0;   // [CHECK] demo window 06:00-12:00
const uint8_t ACTIVE_END_H   = 12, ACTIVE_END_M   = 0;
// Serial command 'h' cycles: automatic (RTC) -> always active -> always inactive -> automatic.

// ---------------- Emergency tag (RFID) ----------------
const byte EMERGENCY_UID[] = {0x72, 0x69, 0x6A, 0x06};   // [CONFIRMED] ambulance tag, read Sun 13 Dec
const unsigned long EMERGENCY_WINDOW_MS = 5000;           // tag counts for 5 s after it is read

// ---------------- Driver warning ----------------
const bool PASSIVE_BUZZER = false;              // [CONFIRMED] active buzzer module, beeps on HIGH
const unsigned long WARNING_SHOW_MS = 2000;     // LED on after a speeding pass
const unsigned long BUZZER_BEEP_MS  = 300;
const unsigned long LCD_MESSAGE_MS  = 3000;     // speed message, then back to the idle screen
const uint8_t LCD_ADDR = 0x27;                  // [CONFIRMED] I2C scanner

// ---------------- Logging (INT-03 over USB serial) ----------------
#define FAIRBUMP_ZONE_ID "ZONE-01"
const unsigned long SERIAL_BAUD = 115200;

// ---------------- Controller states (activity diagram v2) ----------------
enum State : uint8_t {
  ST_IDLE,        // waiting for a vehicle
  ST_MEASURING,   // beam A broken, waiting for beam B
  ST_RAISING,     // RAISE sent, waiting for limit-switch confirmation
  ST_RAISED,      // bump up, waiting for the vehicle to pass
  ST_LOWERING,    // LOWER sent, waiting for the servo to settle
  ST_FAULT        // actuator failed: bump flat, LED flashing, needs reset
};
