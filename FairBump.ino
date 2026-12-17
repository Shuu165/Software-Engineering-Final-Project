// This tab is the Bump Decision Controller: Main System

#include <Servo.h>
#include <Wire.h>
#include "config.h"
#if USE_LCD
#include <LiquidCrystal_I2C.h>
#endif
#if USE_RTC
#include <RTClib.h>
#endif
#if USE_RFID
#include <SPI.h>
#include <MFRC522.h>
#endif

State state = ST_IDLE;
unsigned long tStateStart = 0;   // millis() when the current state began
float lastSpeed = -1;            // m/s of the current pass, -1 if no valid reading
long  lastResponseMs = -1;       // decision -> limit switch confirmation, NFR-02 evidence

void setState(State s) {
  state = s;
  tStateStart = millis();
}

// Every path ends here: "Record event in log", then ready for the next vehicle.
void finishPass(const char *action) {
  logEvent(action, lastSpeed, lastResponseMs);
  speedReset();
  lastSpeed = -1;
  lastResponseMs = -1;
  setState(ST_IDLE);
}

// The decision diamonds of the activity diagram, in the same order.
void decide(float mps) {
  lastSpeed = mps;

  // [Emergency tag detected?] -> keep bump lowered
  if (emergencyTagRecent()) { showEmergency(); finishPass("exempt_emergency"); return; }

  // [Active hours and speed > limit?]
  bool speeding = mps > SPEED_LIMIT_MPS * (1.0 + LIMIT_TOLERANCE);
  if (!inActiveHours()) {
    showOutsideHours(mps);
    finishPass(speeding ? "outside_hours_speeding" : "outside_hours");
    return;
  }
  if (!speeding) { showSpeedOk(mps); finishPass("not_speeding"); return; }

  // [Bump area clear?] no -> keep lowered, show SLOW DOWN only
  if (!bumpAreaClear()) { showSlowDown(mps); finishPass("unsafe_to_raise"); return; }

  // yes -> raise bump first (fastest), then the warning
  actuatorRaise();
  setState(ST_RAISING);
  showSlowDown(mps);
}

void enterFault() {
  actuatorLower();                       // fail-safe: go flat
  showFault();                           // LED flashes, LCD says FAULT
  logEvent("fault_no_confirm", lastSpeed, -1);
  speedReset();
  setState(ST_FAULT);
}

// Serial commands for testing and the demo:
//   p0.60  simulate a pass at 0.60 m/s (any number)
//   R      reset after a fault
//   s      print the current state
//   h      active hours: automatic -> always active -> always inactive -> automatic
//   c      re-learn the ultrasonic empty-road baseline (keep the bump area empty)
//   i      print clock time, ultrasonic baseline and last reading
void handleSerialCommands() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == 'p' && state == ST_IDLE) {
    float v = Serial.parseFloat();
    logDebugValue(F("simulated pass, m/s = "), v);
    decide(v);
  } else if (c == 'R' && state == ST_FAULT) {
    clearFault();
    logDebug(F("fault cleared by operator"));
    finishPass("fault_reset");
  } else if (c == 's') {
    logDebugValue(F("state = "), (float)state);
  } else if (c == 'h') {
    cycleActiveOverride();
  } else if (c == 'c' && state == ST_IDLE) {
    calibrateUltrasonic();
  } else if (c == 'i') {
    printSensorInfo();
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  Serial.setTimeout(50);    // keeps parseFloat short
  logDebug(F("FairBump v0.2 starting"));
  initWarning();            // LCD first, so it shows "starting" during calibration
  initSpeed();
  initActuator();
  initSensors();            // learns the ultrasonic baseline: keep the bump area EMPTY
  setState(ST_IDLE);
  showIdle();
  logDebug(F("FairBump ready"));
}

void loop() {
  speedUpdate();
  updateSensors(state);
  updateWarning();
  handleSerialCommands();

  switch (state) {
    case ST_IDLE:
      if (speedReversed())      finishPass("invalid_reversed");   // B before A
      else if (speedBeamAHit()) setState(ST_MEASURING);           // start timer
      break;

    case ST_MEASURING: {
      float mps;
      if (speedReady(mps))      decide(mps);                      // stop timer, calculate speed
      else if (speedTimedOut()) finishPass("invalid_timeout");    // no B within 2 s
      break;
    }

    case ST_RAISING:
      if (actuatorRaisedConfirmed()) {
        lastResponseMs = (long)(millis() - tStateStart);
        setState(ST_RAISED);
        sensorsOnRaised();                                        // start watching for the car
      } else if (millis() - tStateStart > CONFIRM_TIMEOUT_MS) {
        enterFault();
      }
      break;

    case ST_RAISED:
      // "Lower bump after vehicle passes": car left the bump area, or the hold time ends
      if (vehicleHasPassed() || millis() - tStateStart > HOLD_MS) {
        if (!vehicleHasPassed()) logDebug(F("hold time ended -> lower"));
        actuatorLower();
        setState(ST_LOWERING);
      }
      break;

    case ST_LOWERING:
      if (millis() - tStateStart > LOWER_SETTLE_MS) finishPass("raised");
      break;

    case ST_FAULT:
      // Stays here until an operator sends 'R' (or presses the Uno reset button).
      break;
  }
}
