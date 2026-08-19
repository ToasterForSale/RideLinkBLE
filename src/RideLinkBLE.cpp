#include "RideLinkBLE.h"

// Controller BLE service: notifications arrive on FFE1 and commands use FFE2.
static const NimBLEUUID SERVICE_UUID("00010203-0405-0607-0809-0a0b0c0dffe0");
static const NimBLEUUID NOTIFY_UUID("00010203-0405-0607-0809-0a0b0c0dffe1");
static const NimBLEUUID WRITE_UUID("00010203-0405-0607-0809-0a0b0c0dffe2");
static constexpr uint32_t RETRY_MS = 5000;
static constexpr uint32_t DURATION_POLL_MS = 2500;
static RideLinkBLE* gRideLink = nullptr;

// Calculate the XOR checksum used by every protocol packet.
static uint8_t xorChecksum(const uint8_t* p, size_t n) {
  uint8_t result = 0;
  for (size_t i = 0; i < n; ++i) result ^= p[i];
  return result;
}

// ---------------------------------------------------------------------------
// Setup and connection
// ---------------------------------------------------------------------------

// Start NimBLE and store the bike's random BLE address.
bool RideLinkBLE::begin(const char* address) {
  NimBLEDevice::init("RideLinkBLE");
  NimBLEDevice::setSecurityAuth(false, false, false);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  address_ = NimBLEAddress(std::string(address), BLE_ADDR_RANDOM);
  gRideLink = this;
  lastAttempt_ = millis() - RETRY_MS;
  return true;
}

// Reconnect automatically every five seconds when the bike is unavailable.
void RideLinkBLE::update() {
  if (!ready_ && (!client_ || !client_->isConnected()) &&
      millis() - lastAttempt_ >= RETRY_MS) {
    lastAttempt_ = millis();
    connectBike();
  }
}

// Connect, find the controller service, and subscribe to telemetry.
bool RideLinkBLE::connectBike() {
  // A new attempt starts with no usable link or cached characteristics.
  link_ = ready_ = false;
  write_ = notify_ = nullptr;

  // Create the BLE client once, then reuse it for later reconnect attempts.
  if (!client_) {
    client_ = NimBLEDevice::createClient();
    if (!client_) return false;
    client_->setClientCallbacks(this, false);
    client_->setConnectTimeout(10000);
  }

  // Refresh cached attributes, connect synchronously, and exchange the MTU.
  // The larger MTU lets one 44-byte telemetry packet arrive in one piece.
  if (!client_->connect(address_, true, false, true)) return false;

  // Find the service containing the command and telemetry channels.
  NimBLERemoteService* service = client_->getService(SERVICE_UUID);
  if (!service) {
    client_->disconnect();
    return false;
  }

  // FFE2 sends commands to the bike. FFE1 receives telemetry notifications.
  write_ = service->getCharacteristic(WRITE_UUID);
  notify_ = service->getCharacteristic(NOTIFY_UUID);
  if (!write_) {
    client_->disconnect();
    return false;
  }

  // Subscribe so the bike can deliver telemetry without being read manually.
  if (notify_ && notify_->canNotify()) notify_->subscribe(true, notifyThunk);

  // The command channel is now ready. Request the first telemetry update.
  ready_ = true;
  lastDurationRequest_ = millis() - DURATION_POLL_MS;
  requestTelemetry();
  return true;
}

// Send one packet to the bike without waiting for a reply.
bool RideLinkBLE::writeFrame(const uint8_t* frame, size_t length) {
  return ready_ && write_ && client_ && client_->isConnected() &&
         write_->writeValue(frame, length, false);
}

// Build and send a standard seven-byte setting packet.
bool RideLinkBLE::writeSettingFrame(uint8_t type, uint8_t reg, uint8_t value) {
  uint8_t frame[] = {0x46, 0x64, type, 0x01, reg, value, 0};
  frame[6] = xorChecksum(frame, 6);
  return writeFrame(frame, sizeof(frame));
}

// ---------------------------------------------------------------------------
// Bike controls
// ---------------------------------------------------------------------------

// Poll the bike for its current telemetry. Ride duration is returned by a
// separate 0C/C8 query, which the official app sends about every 2.5 seconds.
// Request it first so the following 26/1C response and callback contain the
// latest decoded duration. The bike can return an unchanged 26/1C frame;
// received() still delivers it to the library callback.
bool RideLinkBLE::requestTelemetry() {
  const uint32_t now = millis();
  if (now - lastDurationRequest_ >= DURATION_POLL_MS) {
    const uint8_t durationFrame[] = {0x46, 0x64, 0x55, 0x0C, 0xC8, 0xB3};
    if (writeFrame(durationFrame, sizeof(durationFrame))) {
      lastDurationRequest_ = now;
    }
  }

  const uint8_t telemetryFrame[] = {0x46, 0x64, 0x55, 0x26, 0x1C, 0x4D};
  return writeFrame(telemetryFrame, sizeof(telemetryFrame));
}

// Turn normal bike power on or off while preserving known state flags.
bool RideLinkBLE::setPowerEnabled(bool enabled) {
  uint8_t value = enabled ? (telemetry_.rawStateFlags | 0x80) : 0;
  return writeSettingFrame(0xAA, 0x27, value);
}

// Enable or disable rocket mode using register 0x27.
bool RideLinkBLE::setRocketOverride(bool enabled) {
  // Rocket, power, and lights share register 0x27. Preserve the current light
  // flag instead of using the captured 0x80/0xA0 constants, which would turn
  // the headlight off as a side effect of a Rocket change.
  uint8_t value = telemetry_.rawStateFlags | 0x80;
  if (enabled) {
    value &= (uint8_t)~0x20;
  } else {
    value |= 0x20;
  }
  return writeSettingFrame(0xAA, 0x27, value);
}

// Change the light bit while keeping the bike powered on.
bool RideLinkBLE::setLightsEnabled(bool enabled) {
  uint8_t value = telemetry_.rawStateFlags | 0x80;
  if (enabled) {
    value |= 0x08;
  } else {
    value &= (uint8_t)~0x08;
  }

  return writeSettingFrame(0xAA, 0x27, value);
}

// Select PAS mode 0 through 5.
bool RideLinkBLE::setPasMode(uint8_t mode) {
  if (mode > 5) return false;
  return writeSettingFrame(0xAA, 0x26, mode);
}

// ---------------------------------------------------------------------------
// App settings
// ---------------------------------------------------------------------------

// Enable or disable throttle input. The protocol value is inverted.
bool RideLinkBLE::setThrottleUnlocked(bool enabled) {
  return writeSettingFrame(0xAA, 0x2B, enabled ? 0x00 : 0x02);
}

// Change slow-mode bit 6 without changing the key-sound bit.
bool RideLinkBLE::setSlowModeEnabled(bool enabled) {
  uint8_t value = enabled ? (setting2C_ | 0x40)
                          : (setting2C_ & (uint8_t)~0x40);
  if (!writeSettingFrame(0xAA, 0x2C, value)) return false;
  setting2C_ = value;
  return true;
}

// Change the 6 km/h throttle-limit bit without changing slow mode or key
// sounds. Rocket mode can override this saved restriction.
bool RideLinkBLE::setThrottle6KphRestriction(bool enabled) {
  uint8_t value = enabled ? (setting2C_ | 0x80)
                          : (setting2C_ & (uint8_t)~0x80);
  if (!writeSettingFrame(0xAA, 0x2C, value)) return false;
  setting2C_ = value;
  return true;
}

// Select either the three-gear or five-gear layout.
bool RideLinkBLE::setGearCount(uint8_t gears) {
  if (gears != 3 && gears != 5) return false;
  return writeSettingFrame(0xFF, 0x25, gears == 5 ? 0x50 : 0x30);
}

// Select MPH when true, or km/h when false.
bool RideLinkBLE::setSpeedUnitMph(bool mph) {
  return writeSettingFrame(0xAA, 0x28, mph ? 0x80 : 0x00);
}

// Enable or disable the bike's horn. The protocol value is inverted.
bool RideLinkBLE::setHornEnabled(bool enabled) {
  return writeSettingFrame(0xAA, 0x38, enabled ? 0x00 : 0x04);
}

// Change inverted key-sound bit 4 without changing the slow-mode bit.
bool RideLinkBLE::setKeySoundsEnabled(bool enabled) {
  uint8_t value = enabled ? (setting2C_ & (uint8_t)~0x10)
                          : (setting2C_ | 0x10);
  if (!writeSettingFrame(0xAA, 0x2C, value)) return false;
  setting2C_ = value;
  return true;
}

// ---------------------------------------------------------------------------
// Telemetry
// ---------------------------------------------------------------------------

// Validate and decode one notification received from the bike.
void RideLinkBLE::received(uint8_t* data, size_t length) {
  // Raw callbacks receive every notification, including unknown packet types.
  if (rawCallback_) rawCallback_(data, length);

  if (length < 6 || data[0] != 0x46 || data[1] != 0x64 ||
      data[2] != 0xAA || xorChecksum(data, length - 1) != data[length - 1]) {
    return;
  }

  // The 0C/C8 response has a 12-byte payload. Its final two payload bytes are
  // the elapsed ride duration in seconds, stored big-endian.
  if (length == 18 && data[3] == 0x0C && data[4] == 0xC8) {
    telemetry_.rideDurationSeconds = ((uint16_t)data[15] << 8) | data[16];
    return;
  }

  // Only the complete 26/1C packet contains the main telemetry payload.
  if (length != 44 || data[3] != 0x26 || data[4] != 0x1C) return;

  memcpy(telemetry_.rawPayload, data + 5, 38);
  telemetry_.rawPayloadLength = 38;
  telemetry_.isValid = true;
  // Lifetime and trip distances: big-endian kilometre values in tenths.
  telemetry_.lifetimeOdometerKm = ((telemetry_.rawPayload[2] << 8) |
                                   telemetry_.rawPayload[3]) / 10.0f;
  telemetry_.tripDistanceKm = ((telemetry_.rawPayload[4] << 8) |
                               telemetry_.rawPayload[5]) / 10.0f;
  telemetry_.currentSpeedKph = ((telemetry_.rawPayload[6] << 8) |
                                telemetry_.rawPayload[7]) / 10.0f;
  // Recorded maximum speed: big-endian km/h value in tenths.
  telemetry_.recordedMaxSpeedKph = ((telemetry_.rawPayload[34] << 8) |
                                    telemetry_.rawPayload[35]) / 10.0f;
  // Average speed is also big-endian km/h in tenths. It falls while stopped
  // because the bike continues counting elapsed ride time.
  telemetry_.averageSpeedKph = ((telemetry_.rawPayload[36] << 8) |
                                telemetry_.rawPayload[37]) / 10.0f;
  // The controller reports a percentage-like value in 10-point steps. Convert
  // it to the five segments used by the bike display: 1..20 is one segment,
  // 21..40 is two, and so on. Clamp unexpected values above 100 to full.
  const uint8_t batteryValue = telemetry_.rawPayload[8];
  telemetry_.batteryLevel = batteryValue == 0
                                ? 0
                                : min((uint8_t)((batteryValue + 19) / 20),
                                      (uint8_t)5);
  telemetry_.gearCount = telemetry_.rawPayload[9] == 0x30 ? 3 :
                         telemetry_.rawPayload[9] == 0x50 ? 5 : 0;
  telemetry_.displayUnitMph = (telemetry_.rawPayload[12] & 0x80) != 0;
  telemetry_.pasMode = telemetry_.rawPayload[10];
  telemetry_.rawStateFlags = telemetry_.rawPayload[11];
  telemetry_.powerOn = (telemetry_.rawStateFlags & 0x80) != 0;
  telemetry_.lightsOn = (telemetry_.rawStateFlags & 0x08) != 0;
  telemetry_.rocketOverrideActive = telemetry_.powerOn &&
                                    (telemetry_.rawStateFlags & 0x20) == 0;
  telemetry_.throttleUnlocked = telemetry_.rawPayload[15] == 0x00;
  telemetry_.slowModeEnabled = (telemetry_.rawPayload[16] & 0x40) != 0;
  telemetry_.throttle6KphRestrictionConfigured =
      (telemetry_.rawPayload[16] & 0x80) != 0;
  telemetry_.effectiveThrottleCeilingKph = telemetry_.rawPayload[32];
  telemetry_.keySoundsEnabled = (telemetry_.rawPayload[16] & 0x10) == 0;
  telemetry_.hornEnabled = telemetry_.rawPayload[28] == 0x00;
  setting2C_ = telemetry_.rawPayload[16];
  if (telemetryCallback_) telemetryCallback_(telemetry_);
}

// Forward NimBLE's static notification callback to this library instance.
void RideLinkBLE::notifyThunk(NimBLERemoteCharacteristic*, uint8_t* data,
                           size_t length, bool) {
  if (gRideLink) gRideLink->received(data, length);
}

// ---------------------------------------------------------------------------
// NimBLE connection callbacks and status
// ---------------------------------------------------------------------------

// Mark the BLE link as connected.
void RideLinkBLE::onConnect(NimBLEClient*) { link_ = true; }

// Clear connection state after a failed attempt.
void RideLinkBLE::onConnectFail(NimBLEClient*, int) { link_ = ready_ = false; }

// Clear cached characteristics when the bike disconnects.
void RideLinkBLE::onDisconnect(NimBLEClient*, int) {
  link_ = ready_ = false;
  write_ = notify_ = nullptr;
}

// True while the BLE connection is active.
bool RideLinkBLE::connected() const {
  return link_ && client_ && client_->isConnected();
}

// True after the service and write characteristic are available.
bool RideLinkBLE::ready() const { return ready_; }
