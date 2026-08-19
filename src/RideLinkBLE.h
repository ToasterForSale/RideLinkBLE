#pragma once

#include <Arduino.h>
#include <NimBLEDevice.h>

struct RideLinkTelemetry {
  bool isValid = false;
  float currentSpeedKph = 0.0f;
  float lifetimeOdometerKm = 0.0f;
  float tripDistanceKm = 0.0f; // current trip distance in kilometres
  float averageSpeedKph = 0.0f; // current trip average in km/h
  float recordedMaxSpeedKph = 0.0f;
  uint16_t rideDurationSeconds = 0; // elapsed ride time reported by the bike
  bool displayUnitMph = false;
  uint8_t batteryLevel = 0;    // five-segment display level, 0 (empty) to 5 (full)
  uint8_t pasMode = 0;
  uint8_t gearCount = 0;       // 3 or 5; zero for an unsupported value
  uint8_t rawStateFlags = 0;
  bool powerOn = false;
  bool lightsOn = false;
  bool rocketOverrideActive = false;
  bool throttleUnlocked = false;
  bool slowModeEnabled = false;
  bool throttle6KphRestrictionConfigured = false;
  // Effective throttle ceiling; 100 means unrestricted. Pedal-assist limits
  // are mode-dependent and are not represented by this byte alone.
  uint8_t effectiveThrottleCeilingKph = 0;
  bool hornEnabled = false;
  bool keySoundsEnabled = false;

  uint8_t rawPayload[38] = {};
  uint8_t rawPayloadLength = 0;
};

using RideLinkTelemetryCallback = void (*)(const RideLinkTelemetry& telemetry);
using RideLinkRawFrameCallback = void (*)(const uint8_t* frame, size_t length);

class RideLinkBLE : public NimBLEClientCallbacks {
 public:
  bool begin(const char* address);
  void update();
  bool connected() const;
  bool ready() const;
  // Poll the bike for telemetry. A valid response may contain the same
  // payload as the previous poll; telemetry callbacks are still delivered.
  bool requestTelemetry();
  // Controls the bike's normal power/state packet (register 0x27).
  bool setPowerEnabled(bool enabled);
  bool setRocketOverride(bool enabled);
  bool setLightsEnabled(bool enabled);
  bool setPasMode(uint8_t mode);
  // Verified controller settings.
  bool setThrottleUnlocked(bool enabled);
  bool setSlowModeEnabled(bool enabled);
  // Limit throttle operation to 6 km/h while preserving the other settings
  // in shared register 0x2C. The limit is effective in the applicable mode.
  bool setThrottle6KphRestriction(bool enabled);
  bool setGearCount(uint8_t gears);       // currently supports 3 or 5
  // Select MPH when true, or km/h when false.
  bool setSpeedUnitMph(bool mph);
  bool setHornEnabled(bool enabled);
  bool setKeySoundsEnabled(bool enabled);
  const RideLinkTelemetry& telemetry() const { return telemetry_; }
  void onTelemetry(RideLinkTelemetryCallback callback) { telemetryCallback_ = callback; }
  void onRawFrame(RideLinkRawFrameCallback callback) { rawCallback_ = callback; }

  void onConnect(NimBLEClient*) override;
  void onConnectFail(NimBLEClient*, int reason) override;
  void onDisconnect(NimBLEClient*, int reason) override;

 private:
  bool connectBike();
  bool writeFrame(const uint8_t* frame, size_t length);
  bool writeSettingFrame(uint8_t type, uint8_t reg, uint8_t value);
  void received(uint8_t* data, size_t length);
  static void notifyThunk(NimBLERemoteCharacteristic*, uint8_t*, size_t, bool);

  NimBLEClient* client_ = nullptr;
  NimBLERemoteCharacteristic* write_ = nullptr;
  NimBLERemoteCharacteristic* notify_ = nullptr;
  NimBLEAddress address_;
  RideLinkTelemetry telemetry_;
  RideLinkTelemetryCallback telemetryCallback_ = nullptr;
  RideLinkRawFrameCallback rawCallback_ = nullptr;
  uint32_t lastAttempt_ = 0;
  uint32_t lastDurationRequest_ = 0;
  // Register 0x2C is shared by slow mode, the 6 km/h throttle limit, and key
  // sounds. 0xB0 is the captured baseline.
  uint8_t setting2C_ = 0xB0;
  bool link_ = false;
  bool ready_ = false;
};
