#include <ArduinoOTA.h>

static bool otaActive = false;

void setupOTA(const char* password) {
  String host = String("acc-") + String((uint32_t)(ESP.getEfuseMac() & 0xFFFFFFFF), HEX);
  ArduinoOTA.setHostname(host.c_str());
  ArduinoOTA.setPassword(password);

  ArduinoOTA
    .onStart([]() {
      otaActive = true;
      allOutputsOff();  // important: never hold a coil during OTA
      Serial.println("OTA start");
    })
    .onEnd([]() {
      Serial.println("OTA end");
      otaActive = false;
    })
    .onError([](ota_error_t error) {
      Serial.printf("OTA error[%u]\n", error);
      otaActive = false;
    });

  ArduinoOTA.begin();
}

void handleOTA() {
  ArduinoOTA.handle();
}