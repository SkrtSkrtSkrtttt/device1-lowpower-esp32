/*
 * ESE 481 - Lab 11, Design Task 2
 * device_1: Low-Power Environmental Monitor 
 // Naafiul & Muhammad
 *
 * Key Features:
 *   - Wakes every 20 seconds from deep sleep
 *   - Reads BME680 (temp, pressure, humidity)
 *   - Computes dewpoint
 *   - Sends JSON payload to AWS IoT Core
 *   - Immediately returns to deep sleep
 *

#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Adafruit_BME680.h>

#include "wifi-creds.h"
#include "amazon-creds.h"

// Constants / AWS Settings
constexpr uint32_t   uS_PER_SEC   = 1'000'000ULL;
constexpr uint32_t   WAKE_PERIOD  = 20;                   // seconds
constexpr uint32_t   SERIAL_DELAY = 800;

const char* WIFI_NAME   = WIFI_SSID;
const char* WIFI_PASS   = WIFI_PASS;
const char* AWS_HOST    = AWS_ENDPOINT;
const int   AWS_MQTT_PORT = AWS_PORT;

const char* TOPIC_OUT = "iot/outTopic";
const char* TOPIC_IN  = "iot/inTopic";

// BME680 object
Adafruit_BME680 envSensor(&Wire);

// Compute dew point using Magnus approximation
float calcDewpoint(float celsius, float rh) {
  const float A = 17.62;
  const float B = 243.12;     // Celsius
  float gamma  = log(rh / 100.0f) + (A * celsius) / (B + celsius);
  return (B * gamma) / (A - gamma);
}

// Initialize WiFi and return true on success
bool initializeWireless() {
  WiFi.begin(WIFI_NAME, WIFI_PASS);

  uint32_t startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - startAttempt > 6000) {   // 6-second timeout
      return false;
    }
    delay(150);
  }
  return true;
}

// Wrap the MQTT publish process
void pushToAWS(PubSubClient& mqtt, const char* payload) {
  if (!mqtt.connected()) {
    mqtt.connect("device_1_node");  // custom client ID
    mqtt.subscribe(TOPIC_IN);
  }
  mqtt.publish(TOPIC_OUT, payload);
}

// Deep sleep wrapper
void enterSleepCycle() {
  esp_sleep_enable_timer_wakeup(WAKE_PERIOD * uS_PER_SEC);
  esp_deep_sleep_start();
}

// setup(): executes exactly one full wake cycle
void setup() {
  Serial.begin(115200);
  delay(SERIAL_DELAY);
  Serial.println("\nDevice_1 Wake Cycle Starting...");

  // ----- Initialize Sensor -----
  Wire.begin();

  if (!envSensor.begin()) {
    Serial.println("BME680 not detected. Sleeping...");
    enterSleepCycle();
  }

  // Configure BME680 in minimal-power mode
  envSensor.setTemperatureOversampling(BME680_OS_1X);
  envSensor.setHumidityOversampling(BME680_OS_1X);
  envSensor.setPressureOversampling(BME680_OS_1X);
  envSensor.setIIRFilterSize(BME680_FILTER_SIZE_0);
  envSensor.setGasHeater(0, 0);

  // Perform forced reading
  if (!envSensor.performReading()) {
    Serial.println("Sensor reading error. Sleeping...");
    enterSleepCycle();
  }

  float tempC     = envSensor.temperature;
  float press_hPa = envSensor.pressure / 100.0f;   // convert Pa → hPa
  float humidity  = envSensor.humidity;
  float dewPoint  = calcDewpoint(tempC, humidity);

  Serial.printf("T=%.2f°C, P=%.2fhPa, RH=%.2f%%, DP=%.2f°C\n",
                tempC, press_hPa, humidity, dewPoint);

  // ----- Prepare Wi-Fi and AWS MQTT -----
  if (!initializeWireless()) {
    Serial.println("WiFi failed. Sleeping...");
    enterSleepCycle();
  }

  WiFiClientSecure tlsClient;
  tlsClient.setCACert(ROOTCA);
  tlsClient.setCertificate(CERTIFICATE);
  tlsClient.setPrivateKey(PRIVATE_KEY);

  PubSubClient mqttClient(AWS_HOST, AWS_MQTT_PORT, nullptr, tlsClient);

  // ----- Build JSON Payload -----
  StaticJsonDocument<256> jsonDoc;
  char buffer[256];

  jsonDoc["device_id"] = "device_1";
  jsonDoc["temp"]      = tempC;
  jsonDoc["press"]     = press_hPa;
  jsonDoc["humidity"]  = humidity;
  jsonDoc["dewpoint"]  = dewPoint;

  serializeJson(jsonDoc, buffer);

  // ----- Publish -----
  pushToAWS(mqttClient, buffer);
  Serial.println("Payload published.");
 
  // ----- Turn Wi-Fi off -----
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  Serial.println("Entering deep sleep.");
  enterSleepCycle();
}

void loop() {
  // unused by design
}