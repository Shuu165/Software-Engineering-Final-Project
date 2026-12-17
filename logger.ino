// Event Logger component (INT-03 over USB serial).
// Each event is ONE line of JSON. Debug lines start with '#' so the laptop script can ignore them.
// Example: {"zone_id":"ZONE-01","time":"2026-12-16 08:01:23","uptime_ms":51234,"speed_mps":0.612,
//           "limit_mps":0.350,"action":"raised","response_ms":180}
// "time" is only present when the RTC is working.

void logEvent(const char *action, float speedMps, long responseMs) {
  Serial.print(F("{\"zone_id\":\"" FAIRBUMP_ZONE_ID "\","));
  char t[20];
  if (rtcTimeString(t)) { Serial.print(F("\"time\":\"")); Serial.print(t); Serial.print(F("\",")); }
  Serial.print(F("\"uptime_ms\":"));
  Serial.print(millis());
  Serial.print(F(",\"speed_mps\":"));
  if (speedMps < 0) Serial.print(F("null")); else Serial.print(speedMps, 3);
  Serial.print(F(",\"limit_mps\":"));
  Serial.print(SPEED_LIMIT_MPS, 3);
  Serial.print(F(",\"action\":\""));
  Serial.print(action);
  Serial.print(F("\",\"response_ms\":"));
  if (responseMs < 0) Serial.print(F("null")); else Serial.print(responseMs);
  Serial.println('}');
}

void logDebug(const __FlashStringHelper *msg) {
  Serial.print(F("# "));
  Serial.println(msg);
}

void logDebugValue(const __FlashStringHelper *label, float value) {
  Serial.print(F("# "));
  Serial.print(label);
  Serial.println(value, 3);
}
