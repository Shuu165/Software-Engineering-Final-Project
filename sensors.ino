// Bump Area Sensor (ultrasonic), Emergency Tag Reader (RFID) and Clock (RTC).

// ===================== Ultrasonic: bump area =====================
float us_baseline = -1;       // empty road, bump lowered (cm); -1 = unknown
float us_raisedBase = -1;     // reading right after the bump went up
float us_last = -1, us_prev = -1;
unsigned long us_lastPing = 0;
bool  us_seenCar = false;     // something was on the raised bump
unsigned long us_clearSince = 0;

float usPing() {
#if USE_ULTRASONIC
  digitalWrite(PIN_US_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_US_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_US_TRIG, LOW);
  unsigned long us = pulseIn(PIN_US_ECHO, HIGH, US_TIMEOUT_US);
  if (us == 0) return -1;          // no echo
  return us / 58.0;
#else
  return -1;
#endif
}

void calibrateUltrasonic() {
#if USE_ULTRASONIC
  float sum = 0; uint8_t n = 0;
  for (uint8_t i = 0; i < 10; i++) {
    float d = usPing();
    if (d > 0) { sum += d; n++; }
    delay(US_PING_EVERY_MS);
  }
  us_baseline = (n >= 5) ? sum / n : -1;
  if (us_baseline > 0) logDebugValue(F("ultrasonic baseline cm = "), us_baseline);
  else logDebug(F("ULTRASONIC: no baseline (no echo). Bump will NOT raise. Check D7/D8, then send c"));
  us_last = us_prev = us_baseline;
#endif
}

// True only when the last two readings both see the empty road. No echo = not clear (fail-safe).
bool bumpAreaClear() {
#if USE_ULTRASONIC
  if (us_baseline < 0) return false;
  bool lastOk = us_last > 0 && us_last >= us_baseline - OCCUPIED_MARGIN_CM;
  bool prevOk = us_prev > 0 && us_prev >= us_baseline - OCCUPIED_MARGIN_CM;
  return lastOk && prevOk;
#else
  return true;
#endif
}

// Called once the bump is confirmed up: the raised flap is closer to the sensor,
// so the "empty" distance is re-measured before the car arrives.
void sensorsOnRaised() {
#if USE_ULTRASONIC
  float d = usPing();
  us_raisedBase = (d > 0) ? d : us_baseline;
  us_seenCar = false;
  us_clearSince = 0;
#endif
}

// The car was seen on the raised bump and the area has been clear again for PASS_CLEAR_MS.
bool vehicleHasPassed() {
#if USE_ULTRASONIC
  return us_seenCar && us_clearSince && (millis() - us_clearSince >= PASS_CLEAR_MS);
#else
  return false;   // HOLD_MS lowers the bump instead
#endif
}

void updateUltrasonic(State st) {
#if USE_ULTRASONIC
  if (st == ST_RAISING) return;                       // keep the NFR-02 timing clean
  if (millis() - us_lastPing < US_PING_EVERY_MS) return;
  us_lastPing = millis();
  us_prev = us_last;
  us_last = usPing();

  if (st == ST_RAISED && us_raisedBase > 0) {
    bool occupied = (us_last < 0) || (us_last < us_raisedBase - OCCUPIED_MARGIN_CM);
    if (occupied) { us_seenCar = true; us_clearSince = 0; }
    else if (us_seenCar && us_clearSince == 0) us_clearSince = millis();
  }
#endif
}

// ===================== RTC: active hours =====================
#if USE_RTC
RTC_DS3231 rtc;
bool rtcOk = false;
#endif
int8_t activeOverride = -1;   // -1 automatic, 1 always active, 0 always inactive

bool inActiveHours() {
  if (activeOverride == 1) return true;
  if (activeOverride == 0) return false;
#if USE_RTC
  if (!rtcOk) return true;    // clock missing: keep protecting the zone
  DateTime now = rtc.now();
  int m = now.hour() * 60 + now.minute();
  int s = ACTIVE_START_H * 60 + ACTIVE_START_M;
  int e = ACTIVE_END_H * 60 + ACTIVE_END_M;
  return m >= s && m < e;
#else
  return true;
#endif
}

void cycleActiveOverride() {
  if (activeOverride == -1) activeOverride = 1;
  else if (activeOverride == 1) activeOverride = 0;
  else activeOverride = -1;
  if (activeOverride == -1) logDebug(F("active hours: AUTOMATIC (RTC)"));
  else if (activeOverride == 1) logDebug(F("active hours: forced ACTIVE"));
  else logDebug(F("active hours: forced INACTIVE"));
}

// Writes "YYYY-MM-DD HH:MM:SS" into buf (20 chars). False if no clock.
bool rtcTimeString(char *buf) {
#if USE_RTC
  if (!rtcOk) return false;
  DateTime n = rtc.now();
  snprintf(buf, 20, "%04d-%02d-%02d %02d:%02d:%02d",
           n.year(), n.month(), n.day(), n.hour(), n.minute(), n.second());
  return true;
#else
  return false;
#endif
}

// ===================== RFID: emergency tag =====================
#if USE_RFID
MFRC522 rfid(PIN_RFID_SS, PIN_RFID_RST);
bool rfidOk = false;
#endif
unsigned long tagSeenAt = 0;
bool tagEverSeen = false;
unsigned long lastRfidPoll = 0;

bool emergencyTagRecent() {
  return tagEverSeen && (millis() - tagSeenAt < EMERGENCY_WINDOW_MS);
}

void updateRfid(State st) {
#if USE_RFID
  if (!rfidOk || st == ST_RAISING) return;
  if (millis() - lastRfidPoll < 100) return;
  lastRfidPoll = millis();
  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) return;
  bool match = rfid.uid.size == sizeof(EMERGENCY_UID);
  for (byte i = 0; match && i < rfid.uid.size; i++) match = rfid.uid.uidByte[i] == EMERGENCY_UID[i];
  if (match) { tagSeenAt = millis(); tagEverSeen = true; logDebug(F("emergency tag seen")); }
  else logDebug(F("unknown tag ignored"));
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
#endif
}

// ===================== Common =====================
void initSensors() {
#if USE_ULTRASONIC
  pinMode(PIN_US_TRIG, OUTPUT);
  pinMode(PIN_US_ECHO, INPUT);
  logDebug(F("ultrasonic: learning empty road, keep the bump area EMPTY"));
  calibrateUltrasonic();
#endif
#if USE_RTC
  rtcOk = rtc.begin();
  if (rtcOk) { char b[20]; rtcTimeString(b); Serial.print(F("# clock ")); Serial.println(b); }
  else logDebug(F("RTC NOT found: treating every hour as active"));
#endif
#if USE_RFID
  SPI.begin();
  rfid.PCD_Init();
  byte v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  rfidOk = !(v == 0x00 || v == 0xFF);
  Serial.print(F("# RFID version = 0x")); Serial.println(v, HEX);
  if (!rfidOk) logDebug(F("RFID NOT detected: exemption disabled"));
#endif
}

void updateSensors(State st) {
  updateUltrasonic(st);
  updateRfid(st);
}

void printSensorInfo() {
  char b[20];
  if (rtcTimeString(b)) { Serial.print(F("# clock ")); Serial.println(b); }
  else logDebug(F("clock: none"));
  logDebugValue(F("in active hours = "), inActiveHours() ? 1 : 0);
  logDebugValue(F("ultrasonic baseline cm = "), us_baseline);
  logDebugValue(F("ultrasonic last cm = "), us_last);
  logDebugValue(F("bump area clear = "), bumpAreaClear() ? 1 : 0);
}
