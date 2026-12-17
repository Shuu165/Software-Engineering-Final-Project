// Speed Measurement component (FR-01, INT-01)
// Interrupts timestamp the moment each beam is broken; the main loop reads the result.

volatile unsigned long sp_tA = 0, sp_tB = 0;
volatile bool sp_gotA = false, sp_gotB = false, sp_reversed = false;
volatile bool sp_armed = true;
unsigned long sp_lockoutUntil = 0;

void isrBeamA() {
  if (sp_armed && !sp_gotA) { sp_tA = micros(); sp_gotA = true; }
}

void isrBeamB() {
  if (!sp_armed || sp_gotB) return;
  if (sp_gotA) { sp_tB = micros(); sp_gotB = true; }
  else         { sp_reversed = true; }
}

void initSpeed() {
  pinMode(PIN_IR_A, INPUT_PULLUP);
  pinMode(PIN_IR_B, INPUT_PULLUP);
  int edge = (BEAM_BLOCKED == LOW) ? FALLING : RISING;
  attachInterrupt(digitalPinToInterrupt(PIN_IR_A), isrBeamA, edge);
  attachInterrupt(digitalPinToInterrupt(PIN_IR_B), isrBeamB, edge);
}

bool beamBlocked(uint8_t pin) { return digitalRead(pin) == BEAM_BLOCKED; }

// Re-arm only after the lockout and once both beams are clear again
void speedUpdate() {
  if (!sp_armed && millis() >= sp_lockoutUntil && !beamBlocked(PIN_IR_A) && !beamBlocked(PIN_IR_B)) {
    sp_armed = true;
  }
}

bool speedBeamAHit() {
  noInterrupts(); bool r = sp_gotA; interrupts();
  return r;
}

bool speedReversed() {
  noInterrupts(); bool r = sp_reversed; interrupts();
  return r;
}

// True once beam B has been broken after beam A; writes the speed in m/s
bool speedReady(float &mps) {
  noInterrupts();
  bool done = sp_gotA && sp_gotB;
  unsigned long ta = sp_tA, tb = sp_tB;
  interrupts();
  if (!done) return false;
  unsigned long dt = tb - ta;
  if (dt == 0) dt = 1;
  mps = SENSOR_DISTANCE_M / (dt / 1000000.0);
  return true;
}

// True if beam A was broken but beam B did not follow within the timeout
bool speedTimedOut() {
  noInterrupts();
  bool waiting = sp_gotA && !sp_gotB;
  unsigned long ta = sp_tA;
  interrupts();
  return waiting && (micros() - ta) > SENSOR_TIMEOUT_MS * 1000UL;
}

void speedReset() {
  noInterrupts();
  sp_gotA = sp_gotB = sp_reversed = false;
  sp_armed = false;
  interrupts();
  sp_lockoutUntil = millis() + REARM_LOCKOUT_MS;
}
