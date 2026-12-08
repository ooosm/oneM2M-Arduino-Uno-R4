#pragma once

// Copy this file to arduino_secrets.h next to the sketch and edit the copy.
#define SECRET_SSID "YOUR_WIFI_SSID"
#define SECRET_PASS "YOUR_WIFI_PASSWORD"
#define LAB_CSE_HOST "192.0.2.1"
#define LAB_CSE_PORT 7599
#define LAB_M2M_ORIGIN "YOUR_HTTP_ORIGINATOR"
#define LAB_MQTT_HOST "192.0.2.1"
#define LAB_MQTT_PORT 1883
#define LAB_MQTT_CLIENT_ID "arduino-lab-01"
#define LAB_MQTT_TOPIC "/oneM2M/req/CSE_ID/RECEIVER_ID/json"
#define LAB_MQTT_RESPONSE_TOPIC "/oneM2M/resp/CSE_ID/RECEIVER_ID/json"
// Replace this with the exact sur emitted by the CSE.
#define LAB_SUBSCRIPTION_REFERENCE "/Mobius/Arduino/buz_cmd/arduino-notify"
