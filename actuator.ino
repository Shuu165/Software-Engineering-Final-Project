// Bump Actuator component (INT-02): moves the bump and reports the limit switch.
// It never decides when to move; the controller in FairBump.ino does.

Servo bumpServo;

void initActuator() {
  pinMode(PIN_LIMIT, INPUT_PULLUP);
  bumpServo.write(SERVO_LOWERED_ANGLE);   // start flat (set before attach to reduce the twitch)
  bumpServo.attach(PIN_SERVO);
}

void actuatorRaise() { bumpServo.write(SERVO_RAISED_ANGLE); }

void actuatorLower() { bumpServo.write(SERVO_LOWERED_ANGLE); }

bool actuatorRaisedConfirmed() { return digitalRead(PIN_LIMIT) == LOW; }
