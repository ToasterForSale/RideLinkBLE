#include <RideLinkBLE.h>

// This object handles the Bluetooth connection and bike protocol.
RideLinkBLE bike;

// Convert a true/false value into text that is easy to read.
const char* onOff(bool enabled) {
  return enabled ? "on" : "off";
}

// The library calls this function whenever new telemetry arrives.
// All decoded bike values are available through the variable "t".
void telemetry(const RideLinkTelemetry& t) {
  // The library stores speed in km/h. Convert it when MPH is selected.
  const float speed = t.displayUnitMph ? t.currentSpeedKph * 0.621371f
                                      : t.currentSpeedKph;

  Serial.printf("Speed %.1f %s | Battery level %u/5 | PAS %u | Gears %u\n",
                speed, t.displayUnitMph ? "mph" : "km/h",
                t.batteryLevel, t.pasMode, t.gearCount);
  Serial.printf("Odometer %.1f km | Trip %.1f km | Average %.1f km/h | "
                "Maximum %.1f km/h | Duration %u:%02u\n",
                t.lifetimeOdometerKm, t.tripDistanceKm, t.averageSpeedKph,
                t.recordedMaxSpeedKph, t.rideDurationSeconds / 60,
                t.rideDurationSeconds % 60);
  Serial.printf("Rocket %s | Slow %s | 6-km/h throttle flag %s | "
                "Throttle ceiling %u km/h\n",
                onOff(t.rocketOverrideActive), onOff(t.slowModeEnabled),
                onOff(t.throttle6KphRestrictionConfigured),
                t.effectiveThrottleCeilingKph);
  Serial.printf("Power %s | Lights %s | Throttle %s | Slow %s | "
                "Horn %s | Key sounds %s\n\n",
                onOff(t.powerOn), onOff(t.lightsOn),
                onOff(t.throttleUnlocked), onOff(t.slowModeEnabled),
                onOff(t.hornEnabled), onOff(t.keySoundsEnabled));
}

void setup() {
  // Open the Serial Monitor at 115200 baud.
  Serial.begin(115200);

  // Tell the library which function should receive telemetry.
  bike.onTelemetry(telemetry);

  // Start Bluetooth and store the bike's BLE address.
  // Replace this address if your bike uses a different one.
  bike.begin("fa:ac:e2:ef:73:a5");
}

void loop() {
  // Keep the Bluetooth connection running and reconnect when necessary.
  // Call update() as often as possible.
  bike.update();

  // Ask for fresh telemetry once per second after the bike is connected.
  static uint32_t lastPoll = 0;
  if (bike.ready() && millis() - lastPoll >= 1000) {
    lastPoll = millis();
    bike.requestTelemetry();
  }

  // A short delay leaves time for Bluetooth background work.
  delay(5);
}
