#pragma once
#include <ArduinoOTA.h>

static void setupOTA(const char *password) {
  // Hostname will show up in Arduino IDE network ports
  String host = String("turnouts-") + String((uint32_t)ESP.getEfuseMac(), HEX);
  ArduinoOTA.setHostname(host.c_str());

  // Password auth (simple but useful)
  ArduinoOTA.setPassword(password);

  ArduinoOTA
    .onStart([]() {
      // Safety: make sure outputs are OFF during update
      // (call your "allOutputsOff()" if you have one)
      Serial.println("OTA start");
    })
    .onEnd([]() {
      Serial.println("OTA end");
    })
    .onError([](ota_error_t error) {
      Serial.printf("OTA error[%u]\n", error);
    });

  ArduinoOTA.begin();
  Serial.print("OTA ready, hostname: ");
  Serial.println(host);
}

void handleOTA() {
  ArduinoOTA.handle();
}