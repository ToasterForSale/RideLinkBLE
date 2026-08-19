#include <RideLinkBLE.h>

// Change this to the GPIO used by your push-button.
constexpr uint8_t BUTTON_PIN = 4;
constexpr float MIN_SPEED_FOR_ENABLE = 20.0f;
constexpr uint32_t HOLD_TIME_MS = 10000;

RideLinkBLE bike;
float currentSpeedKph = 0.0f;
bool buttonDown = false;
bool holdActionDone = false;
uint32_t pressStarted = 0;

void telemetry(const RideLinkTelemetry& value) {
  currentSpeedKph = value.currentSpeedKph;
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP); // button connects GPIO to GND
  bike.onTelemetry(telemetry);
  bike.begin("xx:xx:xx:xx:xx:xx");
}

void loop() {
  bike.update();
  static uint32_t lastPoll = 0;
  if (bike.ready() && millis() - lastPoll >= 500) {
    lastPoll = millis();
    bike.requestTelemetry();
  }

  // Debounce the mechanical button before applying the click/hold rules.
  static bool rawPressed = false;
  static bool stablePressed = false;
  static uint32_t rawChangedAt = 0;
  const bool raw = digitalRead(BUTTON_PIN) == LOW;
  if (raw != rawPressed) {
    rawPressed = raw;
    rawChangedAt = millis();
  }
  if (millis() - rawChangedAt >= 30) stablePressed = rawPressed;
  const bool pressed = stablePressed;
  if (pressed && !buttonDown) {
    buttonDown = true;
    holdActionDone = false;
    pressStarted = millis();
  }

  if (pressed && buttonDown && !holdActionDone &&
      millis() - pressStarted >= HOLD_TIME_MS &&
      currentSpeedKph >= MIN_SPEED_FOR_ENABLE) {
    if (bike.setRocketOverride(true)) Serial.println("Rocket mode ON");
    holdActionDone = true;
  }

  if (!pressed && buttonDown) {
    // A short click turns rocket mode off. A completed hold does not send
    // the off command when the button is released.
    if (!holdActionDone) {
      if (bike.setRocketOverride(false)) Serial.println("Rocket mode OFF");
    }
    buttonDown = false;
  }
  delay(10);
}
