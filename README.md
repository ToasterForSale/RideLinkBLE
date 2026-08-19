# RideLinkBLE Arduino library

## Hardware requirements

RideLinkBLE requires an ESP32-family board with Bluetooth Low Energy support.
Classic AVR-based Arduino Uno, Nano, and Mega boards cannot run this
library without separate BLE hardware and a different BLE implementation.

Install the Espressif ESP32 board package, select the correct ESP32 board, then
install `NimBLE-Arduino` through Arduino Library Manager. Copy the `RideLinkBLE`
folder into the Arduino libraries directory and restart the Arduino IDE.

## Compatibility

RideLinkBLE has been tested with the 2025 version of the Fiido T2. Other model
years, controller revisions, or firmware versions may use different protocol
values. RideLinkBLE is an independent project and is not affiliated with or
endorsed by the bike manufacturer.

## Legal and safety notice

Changing controller settings can affect acceleration, throttle operation, and
the speed at which motor assistance stops. In the EU, a standard ebike is 
generally limited to 250 W continuous rated motor power, pedal assistance, 
and assistance that progressively cuts off before 25 km/h. Enabling a throttle 
or assistance above 25 km/h may move the bike into another vehicle category 
with requirements such as approval, registration, insurance, or a helmet. 
Rules vary by country; check local law before using modified settings on 
public roads.

## Protocol discovery

The protocol was reverse-engineered from Android Bluetooth BTSnoop captures made
while the Fiido app was connected. A capture was started before opening the
app's bike screen, then individual controls were changed one at a time while
the corresponding packets were recorded. Comparing captures for power, lights,
PAS, gear count, display units, throttle, slow mode, rocket mode, horn, and
key sounds made it possible to associate writes with controller registers.

The recurring notification was identified as a 44-byte frame beginning with
`46 64 AA 26 1C`: five header bytes, a 38-byte payload, and an XOR checksum.
The app's request packet and seven-byte setting packets were identified by
replaying the observed writes and checking that the bike produced the same
state changes. Payload fields were accepted only after controlled comparisons
against the bike display—for example, odometer and trip distance across a
known route, and maximum and average speed during a ride. Shorter or otherwise
different notifications are preserved as raw packets because their meanings
are not yet established.

This process is why the library exposes both decoded values and `rawPayload`:
the mappings are verified observations from one 2025 Fiido T2/controller, not
an official protocol specification. Other firmware revisions may use different
values.

## Telemetry and controls

The library deliberately exposes both decoded telemetry and the complete raw
38-byte `26/1C` payload. It includes speed, lifetime odometer, trip distance,
average speed, maximum speed, reported ride duration, unit, battery, PAS,
gear count, power, lights, throttle, slow mode, horn, and key-sound state.
It also exposes rocket mode, the saved 6 km/h throttle restriction, and the
effective throttle limit.
Every unresolved byte remains available through `rawPayload`.

Battery payload byte `raw[8]` is a percentage-like value observed in 10-point
steps, such as 30, 70, and 90. The library converts it to `batteryLevel`, from
0 (empty) through 5 (full), matching the bike display's five segments. Values
1..20 map to one segment, 21..40 to two, and so on. Register `AA/38` and its
decoded telemetry flag use horn terminology throughout the API: `hornEnabled`
and `setHornEnabled()`.

The ride fields verified on the tested Fiido T2 are big-endian values in
tenths: payload bytes `2..3` are the lifetime odometer in kilometres, `4..5`
are trip distance in kilometres, `34..35` are maximum speed in km/h, and
`36..37` are average speed in km/h. The average continues to fall while the
bike is stopped, showing that elapsed ride time continues. Duration is
reported independently: request `46 64 55 0C C8 B3` returns an `0C/C8`
response whose final two payload bytes are a big-endian seconds counter. The
library exposes this exact value as `rideDurationSeconds` and requests it
periodically as part of `requestTelemetry()`.

Throttle-mode fields are also decoded. `rocketOverrideActive` reflects
`rocket on` (`raw[11]` bit `0x20` clear while powered); `rocket off` selects the normal 25 km/h
throttle mode. `raw[16]` bit `0x80` is the saved 6 km/h throttle restriction,
while `raw[16]` bit `0x40` is slow mode. Payload byte `raw[32]` reports the
effective throttle ceiling: `6`, `25`, or `100`, where `100` is the
unrestricted sentinel. With rocket mode enabled, turning on the 6 km/h flag
selects a 25 km/h ceiling for both pedal assistance and throttle. With slow
mode enabled, that same flag limits the throttle to 6 km/h while pedal
assistance remains limited to 25 km/h. Thus `raw[32]` describes the throttle
ceiling; it does not by itself encode the pedal-assist ceiling.

`examples/RideLinkDiagnosticConsole` provides a serial command console for
protocol debugging. At 115200 baud, send `help` for help, `telemetry` to poll
the bike, or `power on/off`, `rocket on/off`, `throttle on/off`, and
`throttle6 on/off` for the corresponding controls. Use power and rocket-mode
commands only with the wheel safely lifted. Every input is timestamped and numbered so a
later telemetry response can be matched to it. Send `mark TEXT` to add a
timestamped observation such as `mark rocket icon on`. Diagnostic telemetry also
prints the decoded rocket, slow, 6 km/h restriction, and effective throttle
limit fields alongside their raw bit values.

`requestTelemetry()` is a poll, not a change notification. The bike may reply
with an identical 44-byte frame when nothing changed. The library still invokes
the telemetry callback for that valid frame. Automatic polls in the diagnostic
console suppress duplicates, while a manually entered `telemetry` command
prints its response.

The diagnostic console also accepts compact aliases for repeated testing:
`t`, `p1/p0`, `r1/r0`, `l1/l0`, `pas0..pas5`, `th1/th0`, `slow1/slow0`,
`thl60/thl61`, `g3/g5`, `mph1/mph0`, `h1/h0`, `ks1/ks0`, and `m TEXT`.
Enter `help` to see the complete mapping. `thl60` selects the 25 km/h
throttle ceiling and `thl61` selects the 6 km/h throttle restriction.
For focused testing, `throttle6 on` and `throttle6 off` set and clear bit `0x80` of shared
register `AA/2C` without changing slow mode or key sounds. Keep the driven
wheel safely lifted during testing.

The settings APIs use mappings verified on one bike. Gear count uses `FF/25`,
speed units use `AA/28`, and horn state uses `AA/38`.
Slow mode, the 6 km/h throttle limit, and key sounds share register `AA/2C`,
so the library preserves the other settings' bits when
changing one. Verify settings on the display/app while stationary.

```cpp
#include <RideLinkBLE.h>

RideLinkBLE bike;

void gotTelemetry(const RideLinkTelemetry& t) {
  Serial.printf("%.1f km/h, PAS %u\n", t.currentSpeedKph, t.pasMode);
}

void setup() {
  Serial.begin(115200);
  bike.onTelemetry(gotTelemetry);
  bike.begin("fa:ac:e2:ef:73:a5");
}

void loop() {
  bike.update();
  if (bike.ready()) bike.requestTelemetry();
  delay(1000);
}
```
