# FairBump firmware v0.2

Open `FairBump.ino` in the Arduino IDE. The folder must be called `FairBump`; all tabs load together.

## Libraries (Tools > Manage Libraries)
- LiquidCrystal I2C by Frank de Brabander (LCD)
- RTClib by Adafruit (clock), click "Install all" if it asks
- MFRC522 by GithubCommunity, only needed if you set `USE_RFID 1`
- Servo is built in

## Before uploading: check `config.h`
- `SERVO_LOWERED_ANGLE` and `SERVO_RAISED_ANGLE` (85): your own angles
- `SENSOR_DISTANCE_M`: measured centre-to-centre of the two E18 lenses
- `USE_RFID 0`: the RC522 is damaged, keep it disconnected. Set to 1 only with a working reader
- Active hours 06:00-12:00 (change `ACTIVE_START_H` / `ACTIVE_END_H` if the demo is later)

## New in v0.2
- LCD: "FairBump ready / Limit 30 km/h"; speeders see "SLOW DOWN! / Speed 52 km/h";
  safe cars see "Speed 25 km/h / OK - thank you"; a fault shows "FAULT: bump down"
- Ultrasonic: learns the empty road at start-up (keep the bump area EMPTY while it boots);
  the bump will not rise if something is on it (`unsafe_to_raise`); after raising, it lowers
  0.3 s after the car has left the bump (the 3 s hold is only the backup)
- RTC: decides active hours; each JSON line gets a `"time"` field
- RFID: emergency tag 72 69 6A 06 keeps the bump down (`exempt_emergency`), off by default

## Serial Monitor commands (115200 baud)
| Type | Effect |
|---|---|
| `p0.60` | Simulate a pass at 0.60 m/s |
| `R` | Reset after a fault |
| `s` | Print the state (0 idle, 1 measuring, 2 raising, 3 raised, 4 lowering, 5 fault) |
| `h` | Active hours: automatic -> always active -> always inactive -> automatic |
| `c` | Re-learn the ultrasonic empty road (bump area empty) |
| `i` | Print clock time, active hours, ultrasonic baseline and last reading |

## Start-up lines you should see
```
# FairBump v0.2 starting
# ultrasonic: learning empty road, keep the bump area EMPTY
# ultrasonic baseline cm = 16.200
# clock 2026-12-16 07:45:10
# FairBump ready
```
If you see `ULTRASONIC: no baseline`, the bump will never rise (fail-safe). Fix D7/D8, then send `c`.

## Test checklist (TC evidence)
| Do this | Expect the line to end with |
|---|---|
| `p0.60`, bump area empty | `"action":"raised","response_ms":` 500 or less |
| `p0.30` | `"action":"not_speeding"` |
| Block on the bump, then `p0.60` | `"action":"unsafe_to_raise"` (bump stays down, LCD says SLOW DOWN) |
| Hold the flap down, then `p0.60` | `"action":"fault_no_confirm"`, then `R` |
| `h` twice (forced inactive), then `p0.60` | `"action":"outside_hours_speeding"`; `h` again for automatic |
| Real car A then B, fast | `"raised"`, bump lowers soon after the car leaves the bump |
| Hand on A only | `"invalid_timeout"` after 2 s |
| B then A | `"invalid_reversed"` |
