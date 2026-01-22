#include <WiFi.h>
#include <Arduino.h>

static const char* WIFI_SSID     = "your-ssid";
static const char* WIFI_PASSWORD = "your-wifi-password";
static const char* OTA_PASSWORD  = "your-ota-password";
static const short LED_BUILTIN = 2;



void setup() {
  Serial.begin(115200);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(250);

  setupOTA(OTA_PASSWORD);

  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  handleOTA();
  digitalWrite(LED_BUILTIN, HIGH);  // turn the LED on (HIGH is the voltage level)
  delay(500);                      // wait for a second
  digitalWrite(LED_BUILTIN, LOW);   // turn the LED off by making the voltage LOW
  delay(1000);    
}
