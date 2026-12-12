#include <PubSubClient.h>

static WiFiClient wifiClient;
static PubSubClient mqtt(wifiClient);

// Online status + LWT
static char topicOnline[128];
static char payloadClientId[64];

static void buildTopic(char* out, size_t n, const char* kind, const char* item, uint16_t id) {
  // layout/<LAYOUT>/<kind>/<item>/<id>
  snprintf(out, n, "layout/%s/%s/%s/%u", LAYOUT, kind, item, (unsigned)id);
}

static void buildOnlineTopic() {
  // layout/<LAYOUT>/status/online/<DEVICE_NAME>
  snprintf(topicOnline, sizeof(topicOnline), "layout/%s/status/online/%s", LAYOUT, DEVICE_NAME);
}

// Retained layout/<LAYOUT>/status/devices/<DEVICE_NAME>:
//   {"kind":"fet-board","turnouts":[101,102],"decouplers":[101,102,103],"blocks":[],"readers":[]}
// Built from the TURNOUTS / DECOUPLERS maps, so the control app always matches the flashed firmware.
static void publishDevices() {
  char topic[128];
  snprintf(topic, sizeof(topic), "layout/%s/status/devices/%s", LAYOUT, DEVICE_NAME);

  char p[256];
  size_t n = snprintf(p, sizeof(p), "{\"kind\":\"fet-board\",\"turnouts\":[");
  for (size_t i = 0; i < TURNOUT_COUNT && n < sizeof(p); i++) {
    n += snprintf(p + n, sizeof(p) - n, "%s%u", i ? "," : "", (unsigned)TURNOUTS[i].id);
  }
  if (n < sizeof(p)) n += snprintf(p + n, sizeof(p) - n, "],\"decouplers\":[");
  for (size_t i = 0; i < DECOUPLER_COUNT && n < sizeof(p); i++) {
    n += snprintf(p + n, sizeof(p) - n, "%s%u", i ? "," : "", (unsigned)DECOUPLERS[i].id);
  }
  if (n < sizeof(p)) n += snprintf(p + n, sizeof(p) - n, "],\"blocks\":[],\"readers\":[]}");
  if (n >= sizeof(p)) {
    Serial.println("Device announcement too long, not sent");
    return;
  }
  if (!mqtt.publish(topic, p, /*retained=*/true)) {
    Serial.println("Device announcement failed (raise MQTT buffer size?)");
  } else {
    Serial.printf("Announced %s: %s\n", topic, p);
  }
}

static void ensureWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  setupWiFi();
}

static void mqttCallback(char* topic, byte* payload, unsigned int length) {
  // Expect:
  // layout/<LAYOUT>/cmd/turnout/<id>
  // layout/<LAYOUT>/cmd/decoupler/<id>

  char msg[64];
  size_t n = (length < sizeof(msg) - 1) ? length : (sizeof(msg) - 1);
  memcpy(msg, payload, n);
  msg[n] = '\0';

  char prefix[64];
  snprintf(prefix, sizeof(prefix), "layout/%s/cmd/", LAYOUT);

  if (strncmp(topic, prefix, strlen(prefix)) != 0) return;
  const char* tail = topic + strlen(prefix); // turnout/<id> or decoupler/<id>

  // Copy tail for strtok
  char tmp[128];
  strncpy(tmp, tail, sizeof(tmp) - 1);
  tmp[sizeof(tmp) - 1] = '\0';

  char* kind = strtok(tmp, "/");
  char* idStr = strtok(nullptr, "/");
  if (!kind || !idStr) return;

  uint16_t id = (uint16_t)atoi(idStr);

  if (strcmp(kind, "turnout") == 0) {
    // payload: 0/1
    uint8_t dir = (uint8_t)atoi(msg);
    if (dir > 1) dir = 1;

    if (!requestTurnoutPulse(id, dir)) {
      Serial.println("Turnout request failed (unknown id or queue full)");
    }
    return;
  }

  if (strcmp(kind, "decoupler") == 0) {
    // payload: 1 to pulse (treat any non-zero as pulse)
    uint8_t v = (uint8_t)atoi(msg);
    if (v == 0) return;

    if (!requestDecouplerPulse(id)) {
      Serial.println("Decoupler request failed (unknown id or queue full)");
    }
    return;
  }
}

void publishTurnoutStatus(uint16_t id, uint8_t value, bool retained) {
  char t[128];
  buildTopic(t, sizeof(t), "status", "turnout", id);
  char p[2] = { (char)('0' + (value ? 1 : 0)), '\0' };
  mqtt.publish(t, p, retained);
}

void publishDecouplerPulse(uint16_t id) {
  char t[128];
  buildTopic(t, sizeof(t), "status", "decoupler", id);
  mqtt.publish(t, "1", /*retained=*/false);
}

static void publishOnline(bool online) {
  mqtt.publish(topicOnline, online ? "1" : "0", /*retained=*/true);
}

static void subscribeCmd() {
  char sub[128];
  snprintf(sub, sizeof(sub), "layout/%s/cmd/#", LAYOUT);
  mqtt.subscribe(sub);
}

static void ensureMQTT() {
  if (mqtt.connected()) return;

  // Unique client id (the MQTT session); the board's name on the topics is DEVICE_NAME
  snprintf(payloadClientId, sizeof(payloadClientId), "acc-%08lx", (unsigned long)(ESP.getEfuseMac() & 0xFFFFFFFF));
  buildOnlineTopic();

  // LWT: publish offline if we drop
  bool ok;
  if (strlen(MQTT_USER) > 0) {
    ok = mqtt.connect(payloadClientId, MQTT_USER, MQTT_PASS, topicOnline, 1, true, "0");
  } else {
    ok = mqtt.connect(payloadClientId, nullptr, nullptr, topicOnline, 1, true, "0");
  }

  if (ok) {
    Serial.printf("MQTT connected to %s as %s, topic root layout/%s\n", MQTT_HOST, DEVICE_NAME, LAYOUT);
    subscribeCmd();
    publishOnline(true);
    publishDevices();

    // Optional: on connect, re-publish retained turnout statuses if you keep state.
    // Since we publish status after every pulse, retained topics will already be set.
    // If you want "boot defaults", do it here.
  } else {
    Serial.printf("MQTT connect to %s failed, state %d; retrying\n", MQTT_HOST, mqtt.state());
    delay(500);
  }
}

void setupMQTT() {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  ensureMQTT();
}

void handleMQTT() {
  ensureWiFi();
  ensureMQTT();
  mqtt.loop();
}

void setupWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("WiFi: connecting to %s", WIFI_SSID);
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.print("\nWiFi connected, IP ");
  Serial.println(WiFi.localIP());
}