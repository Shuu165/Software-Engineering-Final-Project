// Driver Warning Display component: 16x2 LCD, red LED and buzzer.

#if USE_LCD
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
#endif

unsigned long warnUntil = 0;
unsigned long buzzUntil = 0;
unsigned long lcdUntil  = 0;    // when to go back to the idle screen
bool warnActive = false;
bool faultMode  = false;

void buzzerSet(bool on) {
  if (PASSIVE_BUZZER) { if (on) tone(PIN_BUZZER, 2000); else noTone(PIN_BUZZER); }
  else digitalWrite(PIN_BUZZER, on ? HIGH : LOW);
}

int toScaleKmh(float mps) { return (int)(mps * 3.6 * 24.0 + 0.5); }   // 1:24 scale

// Two lines on the LCD. line2 may be a RAM string (speed text).
void lcdText(const __FlashStringHelper *line1, const char *line2) {
#if USE_LCD
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(line1);
  lcd.setCursor(0, 1); lcd.print(line2);
#endif
}

void speedLine(char *buf, float mps) {           // "Speed 52 km/h"
  snprintf(buf, 17, "Speed %d km/h", toScaleKmh(mps));
}

void showIdle() {
  char l2[17];
  snprintf(l2, 17, "Limit %d km/h", toScaleKmh(SPEED_LIMIT_MPS));
  lcdText(F("FairBump  ready"), l2);
  lcdUntil = 0;
}

void initWarning() {
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  buzzerSet(false);
#if USE_LCD
  lcd.init();
  lcd.backlight();
  lcdText(F("FairBump"), "starting...");
#endif
}

void showSlowDown(float mps) {
  warnActive = true;
  warnUntil = millis() + WARNING_SHOW_MS;
  buzzUntil = millis() + BUZZER_BEEP_MS;
  digitalWrite(PIN_LED, HIGH);
  buzzerSet(true);
  char l2[17]; speedLine(l2, mps);
  lcdText(F("  SLOW DOWN!"), l2);
  lcdUntil = millis() + LCD_MESSAGE_MS;
}

void showSpeedOk(float mps) {
  char l1[17]; speedLine(l1, mps);
#if USE_LCD
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(l1);
  lcd.setCursor(0, 1); lcd.print(F("OK - thank you"));
#endif
  lcdUntil = millis() + LCD_MESSAGE_MS;
}

void showOutsideHours(float mps) {
  char l1[17]; speedLine(l1, mps);
#if USE_LCD
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(l1);
  lcd.setCursor(0, 1); lcd.print(F("Outside hours"));
#endif
  lcdUntil = millis() + LCD_MESSAGE_MS;
}

void showEmergency() {
  lcdText(F("EMERGENCY"), "Bump stays down");
  lcdUntil = millis() + LCD_MESSAGE_MS;
}

void showFault() {
  faultMode = true;
  lcdText(F("FAULT: bump down"), "Maintenance req.");
  lcdUntil = 0;                                 // stays until reset
}

void clearFault() {
  faultMode = false;
  digitalWrite(PIN_LED, LOW);
  showIdle();
}

void updateWarning() {
  unsigned long now = millis();
  if (faultMode) {                              // fast flash = maintenance needed
    digitalWrite(PIN_LED, (now / 150) % 2 ? HIGH : LOW);
    buzzerSet(false);
    return;
  }
  if (buzzUntil && now >= buzzUntil) { buzzerSet(false); buzzUntil = 0; }
  if (warnActive && now >= warnUntil) { digitalWrite(PIN_LED, LOW); warnActive = false; }
  if (lcdUntil && now >= lcdUntil) showIdle();
}
