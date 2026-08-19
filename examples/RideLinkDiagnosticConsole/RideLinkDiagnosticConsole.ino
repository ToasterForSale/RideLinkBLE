#include <RideLinkBLE.h>

// The bike connection and the previous frame used for byte comparisons.
RideLinkBLE bike;
RideLinkTelemetry previous;
bool havePrevious = false;
volatile uint32_t lastInputId = 0;
volatile uint32_t lastInputAt = 0;
volatile bool printNextTelemetry = false;
bool verbose = false;

// ---------------------------------------------------------------------------
// Serial command console
// ---------------------------------------------------------------------------

// Print every command accepted by the diagnostic console.
void printHelp() {
  Serial.println(F("Commands (send a line, then press Enter):"));
  Serial.println(F("  (h) help                          show this help"));
  Serial.println(F("  (t) telemetry                     poll telemetry (always prints response)"));
  Serial.println(F("  (p1/p0) power on|off              bike power"));
  Serial.println(F("  (r1/r0) rocket on|off             rocket override"));
  Serial.println(F("  (l1/l0) lights on|off             lights"));
  Serial.println(F("  (pas0..pas5) pas 0..5             set PAS mode"));
  Serial.println(F("  (th1/th0) throttle on|off         throttle unlock"));
  Serial.println(F("  (slow1/slow0) slow on|off         slow mode"));
  Serial.println(F("  (thl60/thl61) throttle6 on|off    6 km/h restriction"));
  Serial.println(F("  (g3/g5) gears 3/5                 three/five gears"));
  Serial.println(F("  (mph1/mph0) display mph|kmh       display unit"));
  Serial.println(F("  (h1/h0) horn on|off               horn"));
  Serial.println(F("  (ks1/ks0) keysound on|off         key sounds"));
  Serial.println(F("  (v1/v0) verbose on|off            raw packet and payload output"));
  Serial.println(F("  (m TEXT) mark TEXT                timestamp a display observation"));
  Serial.println(F("Each input is echoed with an ID used by later telemetry lines."));
  Serial.println(F("Raw output: [XX] changed; change list marks KNOWN/UNKNOWN."));
}

// Print in the start.
void printStart() {
  Serial.println(F("Send help for a list of commands"));
}

// Read one command and call the matching RideLinkBLE function.
void handleCommand(String command) {
  command.trim();
  if (command.length() == 0) return;

  const uint32_t inputId = lastInputId + 1;
  const uint32_t inputAt = millis();
  lastInputId = inputId;
  lastInputAt = inputAt;
  Serial.printf("[%lu ms] INPUT #%lu: %s\n",
                (unsigned long)inputAt, (unsigned long)inputId,
                command.c_str());

  String normalized = command;
  normalized.toLowerCase();
  if (normalized.startsWith("mark ") || normalized.startsWith("m ")) {
    const size_t markerOffset = normalized.startsWith("mark ") ? 5 : 2;
    Serial.printf("[%lu ms] MARK #%lu: %s\n",
                  (unsigned long)millis(), (unsigned long)inputId,
                  command.substring(markerOffset).c_str());
    return;
  }

  bool ok = false;
  if (normalized == "help" || normalized == "h") {
    printHelp();
    return;
  } else if (normalized == "telemetry" || normalized == "t") {
    // A manual poll should show its response even when the payload is
    // identical to the previous frame. Automatic polls remain change-only.
    printNextTelemetry = true;
    ok = bike.requestTelemetry();
  } else if (normalized == "power on" || normalized == "p1") {
    ok = bike.setPowerEnabled(true);
  } else if (normalized == "power off" || normalized == "p0") {
    ok = bike.setPowerEnabled(false);
  } else if (normalized == "rocket on" || normalized == "r1") {
    ok = bike.setRocketOverride(true);
  } else if (normalized == "rocket off" || normalized == "r0") {
    ok = bike.setRocketOverride(false);
  } else if (normalized == "lights on" || normalized == "l1") {
    ok = bike.setLightsEnabled(true);
  } else if (normalized == "lights off" || normalized == "l0") {
    ok = bike.setLightsEnabled(false);
  } else if ((normalized.startsWith("pas ") && normalized.length() == 5) ||
             (normalized.startsWith("pas") && normalized.length() == 4)) {
    char mode = normalized.startsWith("pas ") ? normalized[4] : normalized[3];
    if (mode >= '0' && mode <= '5') ok = bike.setPasMode(mode - '0');
    else {
      Serial.println(F("PAS must be 0..5"));
      return;
    }
  } else if (normalized == "throttle on" || normalized == "th1") {
    ok = bike.setThrottleUnlocked(true);
  } else if (normalized == "throttle off" || normalized == "th0") {
    ok = bike.setThrottleUnlocked(false);
  } else if (normalized == "slow on" || normalized == "slow1") {
    ok = bike.setSlowModeEnabled(true);
  } else if (normalized == "slow off" || normalized == "slow0") {
    ok = bike.setSlowModeEnabled(false);
  } else if (normalized == "throttle6 on" || normalized == "thl61") {
    ok = bike.setThrottle6KphRestriction(true);
  } else if (normalized == "throttle6 off" || normalized == "thl60") {
    ok = bike.setThrottle6KphRestriction(false);
  } else if (normalized == "gears 3" || normalized == "g3") {
    ok = bike.setGearCount(3);
  } else if (normalized == "gears 5" || normalized == "g5") {
    ok = bike.setGearCount(5);
  } else if (normalized == "display mph" || normalized == "mph1") {
    ok = bike.setSpeedUnitMph(true);
  } else if (normalized == "display kmh" || normalized == "mph0") {
    ok = bike.setSpeedUnitMph(false);
  } else if (normalized == "horn on" || normalized == "h1") {
    ok = bike.setHornEnabled(true);
  } else if (normalized == "horn off" || normalized == "h0") {
    ok = bike.setHornEnabled(false);
  } else if (normalized == "keysound on" || normalized == "ks1") {
    ok = bike.setKeySoundsEnabled(true);
  } else if (normalized == "keysound off" || normalized == "ks0") {
    ok = bike.setKeySoundsEnabled(false);
  } else if (normalized == "verbose on" || normalized == "v1") {
    verbose = true;
    Serial.println(F("Verbose raw output enabled"));
    return;
  } else if (normalized == "verbose off" || normalized == "v0") {
    verbose = false;
    Serial.println(F("Verbose raw output disabled"));
    return;
  } else {
    Serial.println(F("Unknown command; send help for help"));
    return;
  }
  if (!ok && (normalized == "telemetry" || normalized == "t")) {
    printNextTelemetry = false;
  }
  Serial.printf("[%lu ms] RESULT #%lu: %s\n", (unsigned long)millis(),
                (unsigned long)inputId,
                ok ? "command sent" : "command failed (not connected)");
}

// ---------------------------------------------------------------------------
// Raw telemetry display
// ---------------------------------------------------------------------------

// Print one byte as two hexadecimal digits.
void printHexByte(uint8_t value) {
  if (value < 0x10) Serial.print('0');
  Serial.print(value, HEX);
}

// Return the meaning of a confirmed telemetry byte, or nullptr if unknown.
const char* knownFieldName(size_t index) {
  switch (index) {
    case 2:  return "lifetime odometer high byte";
    case 3:  return "lifetime odometer low byte";
    case 4:  return "trip distance high byte";
    case 5:  return "trip distance low byte";
    case 6:  return "speed high byte";
    case 7:  return "speed low byte";
    case 8:  return "battery value (percentage-like, converted to 0..5)";
    case 9:  return "gear count";
    case 10: return "PAS mode";
    case 11: return "power/light/rocket flags";
    case 12: return "speed unit";
    case 15: return "throttle setting";
    case 16: return "slow mode/6 km/h throttle limit/key sounds";
    case 28: return "horn setting";
    case 32: return "effective throttle limit";
    case 34: return "recorded maximum speed high byte";
    case 35: return "recorded maximum speed low byte";
    case 36: return "average speed high byte";
    case 37: return "average speed low byte";
    default: return nullptr;
  }
}

// Print the complete frame. Changed payload bytes appear inside [brackets].
void printRawFrame(const RideLinkTelemetry& value) {
  static const uint8_t header[] = {0x46, 0x64, 0xAA, 0x26, 0x1C};
  uint8_t checksum = 0;

  Serial.print(F("RAW "));
  for (size_t i = 0; i < sizeof(header); ++i) {
    checksum ^= header[i];
    printHexByte(header[i]);
    Serial.print(' ');
  }

  for (size_t i = 0; i < value.rawPayloadLength; ++i) {
    const bool changed = havePrevious && i < previous.rawPayloadLength &&
                         value.rawPayload[i] != previous.rawPayload[i];
    checksum ^= value.rawPayload[i];
    if (changed) Serial.print('[');
    printHexByte(value.rawPayload[i]);
    if (changed) Serial.print(']');
    Serial.print(' ');
  }

  printHexByte(checksum);
  Serial.println();
}

// Print every notification, including packet types that are not decoded as
// normal 26/1C telemetry.  These packets may contain trip statistics or the
// values returned when the bike is switched off.
void rawFrame(const uint8_t* data, size_t length) {
  if (!verbose) return;

  // Standard telemetry is already printed by telemetry() with changed-byte
  // markers and indexed payload output.  Avoid duplicating it here.
  const bool standardTelemetry =
      length == 44 && data[0] == 0x46 && data[1] == 0x64 &&
      data[2] == 0xAA && data[3] == 0x26 && data[4] == 0x1C;
  if (standardTelemetry) return;

  Serial.printf("[%lu ms] RAW-PACKET length=%u ",
                (unsigned long)millis(), (unsigned)length);
  for (size_t i = 0; i < length; ++i) {
    if (data[i] < 0x10) Serial.print('0');
    Serial.print(data[i], HEX);
    if (i + 1 < length) Serial.print(' ');
  }
  Serial.println();
}

// Print the indexed telemetry payload for continued protocol research.
void printUnresolvedFields(const RideLinkTelemetry& value) {
  Serial.print(F("PAYLOAD-INDEXED"));
  for (size_t i = 0; i < value.rawPayloadLength; ++i) {
    Serial.printf(" %02u:%02X", (unsigned)i, value.rawPayload[i]);
  }
  Serial.println();
}

// List every changed payload byte and identify confirmed fields.
void printChanges(const RideLinkTelemetry& value) {
  if (!havePrevious) {
    //Serial.println(F("CHANGES baseline frame; nothing to compare"));
    return;
  }

  for (size_t i = 0; i < value.rawPayloadLength; ++i) {
    if (i >= previous.rawPayloadLength || value.rawPayload[i] == previous.rawPayload[i]) {
      continue;
    }

    Serial.printf("  raw[%02u] ", (unsigned)i);
    printHexByte(previous.rawPayload[i]);
    Serial.print(F(" -> "));
    printHexByte(value.rawPayload[i]);

    const char* name = knownFieldName(i);
    if (name) {
      Serial.printf("  KNOWN: %s\n", name);
    } else {
      Serial.println(F("  UNKNOWN"));
    }
  }
}

// ---------------------------------------------------------------------------
// Telemetry callback
// ---------------------------------------------------------------------------

// Print decoded values and raw bytes only when the telemetry changes.
void telemetry(const RideLinkTelemetry& value) {
  const bool forced = printNextTelemetry;
  printNextTelemetry = false;
  const bool changed = !havePrevious ||
      value.rawPayloadLength != previous.rawPayloadLength ||
      memcmp(value.rawPayload, previous.rawPayload, value.rawPayloadLength) != 0;
  if (!changed && !forced) return;

  const float speed = value.displayUnitMph
                          ? value.currentSpeedKph * 0.621371f
                          : value.currentSpeedKph;
  const uint32_t inputId = lastInputId;
  const uint32_t inputAge = millis() - lastInputAt;
  const bool stateBit20 = (value.rawStateFlags & 0x20) != 0;
  const bool mode2CBit80 = (value.rawPayload[16] & 0x80) != 0;
  Serial.printf("[%lu ms after #%lu +%lu ms] TELEMETRY\n",
                (unsigned long)millis(), (unsigned long)inputId,
                (unsigned long)inputAge);
  Serial.printf("  RIDE speed=%.1f %s odometer=%.1f km trip=%.1f km "
                "average=%.1f km/h maximum=%.1f km/h duration=%u:%02u\n",
                speed, value.displayUnitMph ? "mph" : "km/h",
                value.lifetimeOdometerKm, value.tripDistanceKm,
                value.averageSpeedKph, value.recordedMaxSpeedKph,
                value.rideDurationSeconds / 60,
                value.rideDurationSeconds % 60);
  Serial.printf("  STATE battery=%u/5 PAS=%u gears=%u power=%u lights=%u rocket=%u\n",
                value.batteryLevel, value.pasMode, value.gearCount,
                value.powerOn, value.lightsOn, value.rocketOverrideActive);
  Serial.printf("  CONTROL throttle=%u slow=%u throttle6=%u ceiling=%u km/h "
                "horn=%u keySounds=%u\n",
                value.throttleUnlocked, value.slowModeEnabled,
                value.throttle6KphRestrictionConfigured,
                value.effectiveThrottleCeilingKph,
                value.hornEnabled, value.keySoundsEnabled);
  if (verbose) {
    Serial.printf("  BITS rawStateFlags=%02X bit20=%u reg2C=%02X bit80=%u\n",
                  value.rawStateFlags, stateBit20,
                  value.rawPayload[16], mode2CBit80);
  }
  if (verbose) printRawFrame(value);
  printChanges(value);
  if (verbose) printUnresolvedFields(value);
  previous = value;
  havePrevious = true;
}

// ---------------------------------------------------------------------------
// Arduino setup and main loop
// ---------------------------------------------------------------------------

// Start Serial, register the callback, and initialize the bike connection.
void setup() {
  Serial.begin(115200);
  Serial.setTimeout(100);
  bike.onTelemetry(telemetry);
  bike.onRawFrame(rawFrame);
  bike.begin("xx:xx:xx:xx:xx:xx");
  delay(50);
  printStart();
}

// Maintain BLE, process serial commands, and request telemetry once per second.
void loop() {
  bike.update();
  if (Serial.available()) handleCommand(Serial.readStringUntil('\n'));
  static uint32_t lastPoll = 0;
  if (bike.ready() && millis() - lastPoll >= 1000) {
    lastPoll = millis();
    bike.requestTelemetry();
  }
  delay(5);
}
