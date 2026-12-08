# oneM2M on Arduino UNO R4 WiFi

Open the sketch whose name matches its folder in Arduino IDE.

| Sketch | Use |
| --- | --- |
| `oneM2M_Arduino_R4_r2_student` | Complete TODOs 1–7 for DHT11 and TODO 8 for the buzzer. The starter already parses MQTT notifications and prints their command. |
| `oneM2M_Arduino_R4_r2_complete` | See the finished implementation and compare your work. |

Install **Arduino UNO R4 Boards**, select **Arduino UNO R4 WiFi**, and install **ArduinoJson 7**, **PubSubClient**, and **DHT sensor library by Adafruit** (including **Adafruit Unified Sensor**). WiFiS3 comes with the board package.

| Component | Pin |
| --- | --- |
| DHT11 module data | D2 |
| HC-SR501 PIR output | D4 |
| Passive piezo buzzer signal | D6 |
| LED with 680 Ω series resistor | D8 |

Connect grounds together and follow the markings on your sensor modules. For the DHT11 module shown in class, connect VCC to 5 V and GND to GND. Use the 9600-baud Serial Monitor and allow about one minute for PIR warm-up during setup.

## Configure your lab

1. Copy `arduino_secrets.example.h` to `arduino_secrets.h` inside your chosen sketch folder. Enter your Wi-Fi settings, CSE host and HTTP originator, broker address, and exact MQTT notification topic. Use a unique MQTT client ID for each active device. Use the example's request/response topic pattern only if it matches your classroom CSE. Set the response topic to an empty string for a bridge that handles acknowledgments itself. Leave your private header out of Git.
2. On the classroom CSE, the sketch ensures `/Mobius/Arduino` and its `pir_sensor`, `led`, `buz`, and `buz_cmd` containers exist. The complete sketch also ensures `temperature` and `humidity` exist and posts a CIN to each about every five seconds. Confirm your originator has permission to retrieve and create these resources.
3. Upload and start the board. After the MQTT listening log appears, create a oneM2M subscription under `/Mobius/Arduino/buz_cmd`. Use direct-child creation events (`enc.net = [3]`) and whole-resource notification content (`nct = 1`). Set `nu` to the MQTT destination required by your CSE. Use the exact provisioned `sur` in `LAB_SUBSCRIPTION_REFERENCE` before creating the subscription if the CSE verifies it. Ask the instructor for the CSE-specific topic, destination URI, and reference values.
4. Create a contentInstance (`ty=4`) under `/Mobius/Arduino/buz_cmd` with `{"m2m:cin":{"con":"on"}}`. Verify the Serial Monitor logs `Received command: on`. With TODO 8 complete, the passive buzzer sounds for 250 ms. Repeat with `off` and expect a log entry with no MQTT-triggered tone. Keep the PIR still during this test to distinguish the local motion alert.

The MQTT handler looks for `pc → m2m:sgn → nev → rep → m2m:cin → con` in the JSON request and accepts the configured subscription reference. The `buz` container remains the status stream. The `buz_cmd` container carries commands. This lab uses plain HTTP and MQTT on the classroom network. The resource paths shown assume a CSEBase named `Mobius` and an AE named `Arduino`.

Optional exercise: change the pitch or duration in TODO 8 and repeat the `on` / `off` test.
