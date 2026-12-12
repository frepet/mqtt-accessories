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

// The FET board has 5 IRLZ44N channels, on the five GPIOs the first firmware
// used: 23, 18, 17, 16, 13. Two turnouts take two coils each (4 channels).
static TurnoutCfg TURNOUTS[] = {
  { 101, 23, 18 },
  { 102, 17, 16 },
};

// All three decouplers are wired in parallel on the 5th channel, so they share
// a pin and always fire together. Each keeps its own id, so the control app's
// U1/U2/U3 buttons work unchanged; any one of them fires all three, and the
// board reports all three as fired (see outputs.ino). Give one its own channel
// later by changing its pin here, nothing else needs to change.
static DecouplerCfg DECOUPLERS[] = {
  { 101, 13 },
  { 102, 13 },
  { 103, 13 },
};

static const size_t TURNOUT_COUNT   = sizeof(TURNOUTS)   / sizeof(TURNOUTS[0]);
static const size_t DECOUPLER_COUNT = sizeof(DECOUPLERS) / sizeof(DECOUPLERS[0]);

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
  Serial.println("\nmqtt-accessories (FET board) starting");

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
