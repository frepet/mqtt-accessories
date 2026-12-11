#include <WiFi.h>
#include <Arduino.h>

// ---------- USER CONFIG ----------
// Credentials live in secrets.h (not in git). Copy secrets.example.h to secrets.h and fill it in.
#include "secrets.h"

static const uint16_t MQTT_PORT = 1883;

static const char* LAYOUT = "inglenook";

// Name of this board on MQTT: layout/<LAYOUT>/status/online/<DEVICE_NAME> and the retained device
// announcement layout/<LAYOUT>/status/devices/<DEVICE_NAME>, which the control app reads to learn which
// turnouts and decouplers exist. Give every board its own name.
static const char* DEVICE_NAME = "fet";

// Pulse timing (you can override per type if you want)
static const uint32_t TURNOUT_PULSE_MS   = 100;
static const uint32_t DECOUPLER_PULSE_MS = 100;

// ---------- "MAPS" (arbitrary numbers) ----------
struct TurnoutCfg {
  uint16_t id;
  uint8_t pinStraight; // coil for payload 0
  uint8_t pinTurn;     // coil for payload 1
};

struct DecouplerCfg {
  uint16_t id;
  uint8_t pin;
};

static TurnoutCfg TURNOUTS[] = {
  { 101, 23, 18 },
  // TODO(verify): pins for 102 are a placeholder choice, not yet checked
  // against the FET board. GPIO 25/26 are free here, not strapping pins and
  // not the default I2C pins (21/22, kept free for a future servo board).
  { 102, 25, 26 },
};

static DecouplerCfg DECOUPLERS[] = {
  { 101, 17 },
  { 102, 16 },
  { 103, 13 },
};

static const size_t TURNOUT_COUNT   = sizeof(TURNOUTS)   / sizeof(TURNOUTS[0]);
static const size_t DECOUPLER_COUNT = sizeof(DECOUPLERS) / sizeof(DECOUPLERS[0]);
static const short LED_BUILTIN = 22;

// ---------- Forward declarations (implemented in other tabs) ----------
void setupWiFi();
void setupOutputs();
void handleOutputs();
bool requestTurnoutPulse(uint16_t, uint8_t);
bool requestDecouplerPulse(uint16_t);

void setupMQTT();
void handleMQTT();

void setupOTA(const char*);
void handleOTA();

// Optional: outputs safety hook used by OTA start, etc.
void allOutputsOff();

void setup() {
  Serial.begin(115200);

  setupOutputs();
  setupWiFi();
  setupOTA(OTA_PASSWORD);
  setupMQTT();
}

void loop() {
  handleOTA();
  handleMQTT();
  handleOutputs();
}
