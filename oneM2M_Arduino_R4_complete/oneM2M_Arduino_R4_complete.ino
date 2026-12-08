#include <WiFiS3.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <DHT.h>

#if __has_include("arduino_secrets.h")
#include "arduino_secrets.h"
#else
#include "arduino_secrets.example.h"
#endif
#include "pitches.h"

// =========================================================================
// =========================================================================

// Hardware pins and sensor type
const uint8_t PIN_EXTERNAL_LED = 8;
const uint8_t PIN_PIR = 4;
const uint8_t PIN_BUZ = 6;
const uint8_t PIN_DHT = 2;
const uint8_t DHT_TYPE = DHT11;

// Startup and motion detection
const unsigned long PIR_THRESHOLD_MS = 2500;
const unsigned long SETUP_WAIT_MS = 60000;
const int MAX_WIFI_RETRY = 5;

// oneM2M HTTP endpoint and originator
const char* const CSE_HOST = "192.0.2.1";
const int CSE_PORT = 7599;
const char* const M2M_ORIGIN = "YOUR_HTTP_ORIGINATOR";

// oneM2M resource paths
const char* CSE_RES_ID  = "Mobius";
const char* AE_NAME     = "Arduino";
const char* AE_RES_ID   = "Mobius/Arduino";
const char* PIR_RES_ID  = "Mobius/Arduino/pir_sensor";
const char* LED_RES_ID  = "Mobius/Arduino/led";
const char* BUZ_RES_ID  = "Mobius/Arduino/buz";
const char* TEMP_RES_ID = "Mobius/Arduino/temperature";
const char* HUM_RES_ID  = "Mobius/Arduino/humidity";

// MQTT notification reception
const char* const MQTT_HOST = "192.0.2.1";
const uint16_t MQTT_PORT = 1883;
const char* const MQTT_CLIENT_ID = "arduino-lab-01";
// Use the exact topic published by the CSE for the HTTP-created subscription.
const char* const MQTT_NOTIFICATION_TOPIC = "arduino-noti/json";
// Match the exact sur emitted by the CSE.
const char* const LAB_SUBSCRIPTION_REFERENCE = "Mobius/Arduino/buz_cmd/arduino-notify";
const unsigned long MQTT_RECONNECT_INTERVAL_MS = 5000;
const uint16_t MQTT_SOCKET_TIMEOUT_S = 2;
const uint16_t MQTT_BUFFER_SIZE = 2048;

enum HttpResult {
  HTTP_OK = 1,
  HTTP_NOT_FOUND = 0,
  HTTP_BAD_REQUEST = -1,
  HTTP_CONN_FAILED = -2,
  HTTP_WIFI_DOWN = -3
};

const int MELODY[] = {
  NOTE_C4, NOTE_G3, NOTE_G3, NOTE_A3, NOTE_G3, 0, NOTE_B3, NOTE_C4
};
const int NOTE_DURATIONS[] = {
  4, 8, 8, 4, 4, 4, 4, 4
};
const int MELODY_LENGTH = sizeof(MELODY) / sizeof(MELODY[0]);

// =========================================================================
// =========================================================================
DHT dht(PIN_DHT, DHT_TYPE);
WiFiClient wifi;
WiFiClient mqttTransport;
PubSubClient mqttClient(mqttTransport);
unsigned long lastMqttAttempt = 0;
bool mqttAttempted = false;
bool mqttReady = false;


char ssid[] = SECRET_SSID;
char pass[] = SECRET_PASS;

bool isPirActive = false;
bool isAlertTriggered = false;
unsigned long motionStartTime = 0;

// =========================================================================
// =========================================================================
void setup() {
  Serial.begin(9600);
  while (!Serial);

  pinMode(PIN_EXTERNAL_LED, OUTPUT);
  pinMode(PIN_BUZ, OUTPUT);
  pinMode(PIN_PIR, INPUT);
  digitalWrite(PIN_EXTERNAL_LED, LOW);

  dht.begin();

  connectWiFi();
  printWifiStatus();
  setupOneM2MResources();

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setSocketTimeout(MQTT_SOCKET_TIMEOUT_S);
  mqttClient.setCallback(handleMqttMessage);
  mqttReady = mqttClient.setBufferSize(MQTT_BUFFER_SIZE);
  if (!mqttReady) Serial.println(F("[MQTT] Could not allocate receive buffer."));
}

// =========================================================================
// =========================================================================
void loop() {
  serviceMqtt();
  handlePirSensor();
  const unsigned long SENSOR_SEND_INTERVAL_MS = 5000;
  static unsigned long lastSensorSend = 0;
  if (millis() - lastSensorSend >= SENSOR_SEND_INTERVAL_MS) {
    lastSensorSend = millis();
    handleDhtSensor();
  }
}

// =========================================================================
// =========================================================================

void handlePirSensor() {
  int pirVal = digitalRead(PIN_PIR);

  if (pirVal == HIGH && !isPirActive) {
    isPirActive = true;
    motionStartTime = millis();
    Serial.println(F("[PIR] Motion detected (HIGH)"));

    playMelody();
    digitalWrite(PIN_EXTERNAL_LED, HIGH);
  }

  if (pirVal == LOW && isPirActive) {
    isPirActive = false;
    isAlertTriggered = false;
    Serial.println(F("[PIR] Motion ended (LOW)"));

    digitalWrite(PIN_EXTERNAL_LED, LOW);
    updateActuatorStates("0");
  }

  if (isPirActive && !isAlertTriggered) {
    if (millis() - motionStartTime >= PIR_THRESHOLD_MS) {
      isAlertTriggered = true;
      digitalWrite(PIN_EXTERNAL_LED, HIGH);
      tone(PIN_BUZ, 262, 200);
      Serial.println(F("[PIR] Threshold exceeded! Triggering alert."));

      updateActuatorStates("1");
    }
  }
}

void updateActuatorStates(const String& stateValue) {
  sendPostRequest(PIR_RES_ID, "CIN", "", stateValue);
  sendPostRequest(LED_RES_ID, "CIN", "", stateValue);
  sendPostRequest(BUZ_RES_ID, "CIN", "", stateValue);
}

void handleDhtSensor() {
  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  if (isnan(humidity) || isnan(temperature)) {
    Serial.println(F("[ERROR][DHT11] Failed to read from sensor!"));
    return;
  }

  Serial.println(F("----------------------"));
  Serial.print(F("TEM: ")); Serial.print(temperature); Serial.println(F(" °C"));
  Serial.print(F("HUM: ")); Serial.print(humidity); Serial.println(F(" %"));
  Serial.println(F("----------------------"));

  Serial.println(F("[oneM2M] Sending temperature & humidity CIN..."));
  sendPostRequest(TEMP_RES_ID, "CIN", "", String(temperature));
  sendPostRequest(HUM_RES_ID, "CIN", "", String(humidity));
}

// =========================================================================
// =========================================================================

void connectWiFi() {
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println(F("[FATAL][WiFi] Communication with WiFi module failed! Please reset device."));
    while (true);
  }

  int status = WL_IDLE_STATUS;
  int retryCount = 0;

  while (status != WL_CONNECTED) {
    if (retryCount > MAX_WIFI_RETRY) {
      Serial.println(F("[ERROR][WiFi] Max connection retries reached. Proceeding without WiFi."));
      break;
    }
    Serial.print(F("[WiFi] Attempting to connect to WPA SSID: "));
    Serial.println(ssid);

    status = WiFi.begin(ssid, pass);
    delay(10000);
    retryCount++;
  }
}

void setupOneM2MResources() {
  Serial.println(F("[Setup] Started!"));
  playMelody();

  int status = sendGetRequest(AE_RES_ID);

  if (status == HTTP_OK) {
    Serial.print(F("[oneM2M] AE already exists: "));
    Serial.println(AE_RES_ID);
  }
  else if (status == HTTP_NOT_FOUND) {
    Serial.println(F("[oneM2M] AE not found (HTTP 404). Creating AE..."));

    int createStatus = sendPostRequest(CSE_RES_ID, "AE", AE_NAME, "");
    if (createStatus == HTTP_OK) {
      Serial.println(F("[oneM2M] Successfully created AE. Creating CNTs..."));
      status = HTTP_OK;
    } else {
      Serial.print(F("[ERROR][oneM2M] Failed to create AE. Reason: "));
      printHttpResultReason(createStatus);
    }
  }
  else {
    Serial.print(F("[ERROR][oneM2M] Failed to retrieve AE. Reason: "));
    printHttpResultReason(status);
  }

  if (status == HTTP_OK) {
    ensureContainer("pir_sensor");
    ensureContainer("led");
    ensureContainer("buz");
    ensureContainer("buz_cmd");
    ensureContainer("temperature");
    ensureContainer("humidity");
  }

  delay(SETUP_WAIT_MS);
  playMelody();
  Serial.println(F("[Setup] Completed!"));
}

void ensureContainer(const String& cntName) {
  if (sendGetRequest(String(AE_RES_ID) + "/" + cntName) != HTTP_NOT_FOUND) return;
  int res = sendPostRequest(AE_RES_ID, "CNT", cntName, "");
  if (res == HTTP_OK) {
    Serial.print(F("[oneM2M] Successfully created CNT: "));
    Serial.println(cntName);
  } else {
    Serial.print(F("[ERROR][oneM2M] Failed to create CNT ("));
    Serial.print(cntName);
    Serial.print(F("). Reason: "));
    printHttpResultReason(res);
  }
}

// =========================================================================
// =========================================================================

int sendGetRequest(const String& resourceId) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[ERROR][GET] Wi-Fi is not connected!"));
    return HTTP_WIFI_DOWN;
  }

  String request = "GET /" + resourceId + " HTTP/1.1\r\n";
  request += "Host: " + String(CSE_HOST) + ":" + String(CSE_PORT) + "\r\n";
  request += "X-M2M-RI: retrieve\r\n";
  request += "X-M2M-Rvi: 2a\r\n";
  request += "X-M2M-Origin: " + String(M2M_ORIGIN) + "\r\n";
  request += "Accept: application/json\r\n";
  request += "Connection: close\r\n\r\n";

  return executeHttpRequest(request, "GET /" + resourceId);
}

int sendPostRequest(const String& resourceId, const String& contentType, const String& name, const String& content) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[ERROR][POST] Wi-Fi is not connected!"));
    return HTTP_WIFI_DOWN;
  }

  String tyHeader;
  if (contentType == "AE") {
    tyHeader = "Content-Type: application/json;ty=2\r\n";
  } else if (contentType == "CNT") {
    tyHeader = "Content-Type: application/json;ty=3\r\n";
  } else if (contentType == "CIN") {
    tyHeader = "Content-Type: application/json;ty=4\r\n";
  } else {
    Serial.print(F("[ERROR][POST] Invalid resource type: "));
    Serial.println(contentType);
    return HTTP_BAD_REQUEST;
  }

  String body = serializeJsonBody(contentType, name, content);

  String request = "POST /" + resourceId + " HTTP/1.1\r\n";
  request += "Host: " + String(CSE_HOST) + ":" + String(CSE_PORT) + "\r\n";
  request += "X-M2M-RI: create\r\n";
  request += "X-M2M-Rvi: 4\r\n";
  request += "X-M2M-Origin: " + String(M2M_ORIGIN) + "\r\n";
  request += tyHeader;
  request += "Content-Length: " + String(body.length()) + "\r\n";
  request += "Accept: application/json\r\n";
  request += "Connection: close\r\n\r\n";

  return executeHttpRequest(request + body, "POST (" + contentType + ") /" + resourceId);
}

int executeHttpRequest(const String& payload, const String& actionTag) {
  if (!wifi.connect(CSE_HOST, CSE_PORT)) {
    Serial.print(F("[ERROR][HTTP] TCP connection to CSE failed ("));
    Serial.print(CSE_HOST);
    Serial.print(F(":"));
    Serial.print(CSE_PORT);
    Serial.println(F(") - Check if Mobius/TinyIoT is running or firewall settings."));
    return HTTP_CONN_FAILED;
  }

  wifi.print(payload);
  Serial.print(F("[HTTP] Sent: "));
  Serial.println(actionTag);
  const unsigned long started = millis();
  int httpStatusCode = -1;
  String statusLine;
  while (millis() - started < 1500 && (wifi.connected() || wifi.available())) {
    if (!wifi.available()) {
      delay(1);
      continue;
    }
    const char nextByte = wifi.read();
    if (nextByte == '\n') {
      if (statusLine.startsWith("HTTP/1.")) httpStatusCode = statusLine.substring(9, 12).toInt();
      break;
    }
    if (statusLine.length() >= 120) break;
    statusLine += nextByte;
  }
  wifi.stop();

  Serial.print(F("[HTTP] Status Code: "));
  Serial.println(httpStatusCode);

  if (httpStatusCode == 200 || httpStatusCode == 201) {
    return HTTP_OK;
  } else if (httpStatusCode == 404) {
    return HTTP_NOT_FOUND;
  } else {
    Serial.print(F("[ERROR][HTTP] Unexpected response from CSE (HTTP "));
    Serial.print(httpStatusCode);
    Serial.println(F(") - Check URI, Origin, or Header format."));
    return HTTP_BAD_REQUEST;
  }
}

String serializeJsonBody(const String& contentType, const String& name, const String& content) {
  String body;
  JsonDocument doc;

  if (contentType == "AE") {
    JsonObject m2m_ae = doc["m2m:ae"].to<JsonObject>();
    m2m_ae["rn"] = name;
    m2m_ae["api"] = "NArduino";
    JsonArray lbl = m2m_ae["lbl"].to<JsonArray>();
    lbl.add("ae_" + name);
    m2m_ae["srv"].to<JsonArray>().add("3");
    m2m_ae["rr"] = true;
  } else if (contentType == "CNT") {
    JsonObject m2m_cnt = doc["m2m:cnt"].to<JsonObject>();
    m2m_cnt["rn"] = name;
    JsonArray lbl = m2m_cnt["lbl"].to<JsonArray>();
    lbl.add("cnt_" + name);
    m2m_cnt["mbs"] = 16384;
  } else if (contentType == "CIN") {
    JsonObject m2m_cin = doc["m2m:cin"].to<JsonObject>();
    m2m_cin["con"] = content;
  }

  doc.shrinkToFit();
  serializeJson(doc, body);
  return body;
}

// =========================================================================
// =========================================================================

void printHttpResultReason(int result) {
  switch (result) {
    case HTTP_WIFI_DOWN:
      Serial.println(F("Wi-Fi is disconnected."));
      break;
    case HTTP_CONN_FAILED:
      Serial.println(F("Cannot reach CSE server (TCP connect failed)."));
      break;
    case HTTP_NOT_FOUND:
      Serial.println(F("Target resource does not exist (HTTP 404)."));
      break;
    case HTTP_BAD_REQUEST:
      Serial.println(F("Invalid request/header or CSE rejected the request (HTTP 4xx/5xx)."));
      break;
    default:
      Serial.println(F("Unknown error."));
      break;
  }
}

void printWifiStatus() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[WiFi] Status: Not connected!"));
    return;
  }

  Serial.print(F("[WiFi] SSID: "));
  Serial.println(WiFi.SSID());
  Serial.print(F("[WiFi] IP Address: "));
  Serial.println(WiFi.localIP());
  Serial.print(F("[WiFi] Signal Strength (RSSI): "));
  Serial.print(WiFi.RSSI());
  Serial.println(F(" dBm"));
}

void playMelody() {
  for (int i = 0; i < MELODY_LENGTH; i++) {
    int noteDuration = 1000 / NOTE_DURATIONS[i];
    tone(PIN_BUZ, MELODY[i], noteDuration);

    int pauseBetweenNotes = noteDuration * 1.30;
    delay(pauseBetweenNotes);
    noTone(PIN_BUZ);
  }
}
// Use a separate TCP connection so HTTP requests cannot disconnect MQTT.
void serviceMqtt() {
  if (!mqttReady || WiFi.status() != WL_CONNECTED) return;
  if (mqttClient.connected()) {
    mqttClient.loop();
    return;
  }

  const unsigned long now = millis();
  if (mqttAttempted && now - lastMqttAttempt < MQTT_RECONNECT_INTERVAL_MS) return;
  mqttAttempted = true;
  lastMqttAttempt = now;

  if (!mqttClient.connect(MQTT_CLIENT_ID)) {
    Serial.print(F("[MQTT] Connect failed, state "));
    Serial.println(mqttClient.state());
    return;
  }
  if (!mqttClient.subscribe(MQTT_NOTIFICATION_TOPIC, 1)) {
    Serial.println(F("[MQTT] Could not send subscription."));
    mqttClient.disconnect();
    return;
  }
  Serial.print(F("[MQTT] Listening on "));
  Serial.println(MQTT_NOTIFICATION_TOPIC);
}

void handleMqttMessage(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, MQTT_NOTIFICATION_TOPIC) != 0) return;

  JsonDocument request;
  if (deserializeJson(request, static_cast<const byte*>(payload), length)) {
    Serial.println(F("[MQTT] Invalid JSON."));
    return;
  }

  JsonObjectConst signal = request["pc"]["m2m:sgn"];
  const char* subscription = signal["sur"] | "";
  if (signal.isNull() || strcmp(subscription, LAB_SUBSCRIPTION_REFERENCE) != 0) return;

  if ((signal["vrq"] | false) || (signal["sud"] | false)) return;
  const char* command = signal["nev"]["rep"]["m2m:cin"]["con"];
  if (!command) return;
  Serial.print(F("[MQTT] Received command: "));
  Serial.println(command);

  if (strcmp(command, "on") == 0) {
    tone(PIN_BUZ, 1000, 250);
  }
}
