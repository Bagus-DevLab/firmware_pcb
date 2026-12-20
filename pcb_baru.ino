// ================================================================
// Smart Chicken Box (PCB) — Firmware ESP32 (VERSI LITE 2 RELAY)
// ================================================================
// Sensor : DHT22, MQ-135, LDR
// Output : 2x Relay (Lampu & Pompa Minum)
// Logika relay: ACTIVE-HIGH (HIGH = ON, LOW = OFF)
// Kalau suatu saat kebalik lagi, cukup tukar RELAY_ON dan RELAY_OFF.
// ================================================================

#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEServer.h>
#include <WiFi.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <DHT.h>

// --- KONFIGURASI PIN ---
#define RESET_BTN          0
#define LED_PIN            2
#define DHT_PIN            4
#define LDR_PIN            16
#define RELAY_LAMP         17  // Relay 1 — Lampu
#define RELAY_POMPA_MINUM  5   // Relay 2 — Pompa Air
#define MQ135_PIN          34

// --- LOGIKA RELAY (satu tempat untuk semua relay) ---
#define RELAY_ON   HIGH
#define RELAY_OFF  LOW

// --- KONFIGURASI SENSOR & MQTT ---
#define DHT_TYPE DHT22
DHT dht(DHT_PIN, DHT_TYPE);
float R0 = 5.27;

const char* MQTT_BROKER = "43.156.78.33";
const int   MQTT_PORT   = 1883;
const char* MQTT_USER   = "device_user";
const char* MQTT_PASS   = "pkl_pcb_iot_bagus_2026";

// --- BLE ---
#define DEVICE_NAME_PREFIX  "Kandang Ayam "
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"

// --- TIMING & VARIABEL ---
const long INTERVAL_BACA_LDR     = 2000;
const long INTERVAL_KIRIM_SENSOR = 30000;

String TOPIC_DATA, TOPIC_CONTROL;
Preferences preferences;
WiFiClient espClient;
PubSubClient client(espClient);

bool deviceConnected = false;
bool wifiConnected = false;
bool modeLampuOtomatis = true;
unsigned long lastLdrCheck = 0, lastSensorPublish = 0;

// --- FUNGSI IDENTITAS ---
String getDeviceID() {
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  return mac;
}

void setupTopics() {
  String id = getDeviceID();
  TOPIC_DATA    = "devices/" + id + "/data";
  TOPIC_CONTROL = "devices/" + id + "/control";

  Serial.println("\n=== CEK ALAMAT INI BRO! ===");
  Serial.println("Topic Control : " + TOPIC_CONTROL);
  Serial.println("Pastikan MAC ini SAMA PERSIS dengan yang di Database Web Admin!");
  Serial.println("===========================\n");
}

// --- FUNGSI SENSOR ---
float readTemperature() { float t = dht.readTemperature(); return isnan(t) ? 0.0 : t; }
float readHumidity() { float h = dht.readHumidity(); return isnan(h) ? 0.0 : h; }
float readAmmonia() {
  float v = analogRead(MQ135_PIN) * (3.3 / 4095.0);
  if (v > 0.1 && R0 > 0) {
    float a = 102.2 * pow(10.0 * ((3.3 - v) / v) / R0, -2.473);
    return (a > 500.0) ? 500.0 : (a < 0.0 ? 0.0 : a);
  }
  return 0.0;
}
int readLightLevel() { return digitalRead(LDR_PIN) == HIGH ? 0 : 1; }

String createSensorPayload() {
  StaticJsonDocument<256> doc;
  doc["temperature"] = readTemperature();
  doc["humidity"]    = readHumidity();
  doc["ammonia"]     = readAmmonia();
  doc["light_level"] = readLightLevel();
  char buffer[256];
  serializeJson(doc, buffer);
  return String(buffer);
}

void controlAutoLamp() {
  if (modeLampuOtomatis) {
    // LDR HIGH = gelap -> lampu ON
    digitalWrite(RELAY_LAMP, digitalRead(LDR_PIN) == HIGH ? RELAY_ON : RELAY_OFF);
  }
}

// --- CALLBACK MQTT (KONTROL RELAY) ---
void callback(char* topic, byte* payload, unsigned int length) {
  if (String(topic) != TOPIC_CONTROL) return;

  StaticJsonDocument<200> doc;
  if (deserializeJson(doc, payload, length)) {
    Serial.println("❌ Gagal parsing JSON Control");
    return;
  }

  String component = doc["component"];
  bool turnOn = doc["state"].is<bool>() ? doc["state"].as<bool>() : (doc["state"] == "ON" || doc["state"] == "true");

  Serial.printf("📩 Kontrol Masuk: %s = %s\n", component.c_str(), turnOn ? "ON" : "OFF");

  // CUMA HANDLE LAMPU DAN POMPA
  if (component == "lampu") {
    modeLampuOtomatis = false;
    digitalWrite(RELAY_LAMP, turnOn ? RELAY_ON : RELAY_OFF);
  } else if (component == "pompa") {
    digitalWrite(RELAY_POMPA_MINUM, turnOn ? RELAY_ON : RELAY_OFF);
  } else {
    Serial.println("⚠️ Perintah diabaikan. Hardware cuma punya lampu & pompa.");
  }
}

// --- NETWORK SETUP ---
void reconnectMQTT() {
  if (!client.connected()) {
    Serial.print("🔄 Konek MQTT...");
    if (client.connect(("ESP32-" + getDeviceID()).c_str(), MQTT_USER, MQTT_PASS)) {
      Serial.println(" OK!");
      client.subscribe(TOPIC_CONTROL.c_str());
    } else {
      Serial.println(" Gagal. Retry...");
      delay(2000);
    }
  }
}

void setupWiFi() {
  preferences.begin("wifi-conf", true);
  String ssid = preferences.getString("ssid", "");
  String pass = preferences.getString("pass", "");
  preferences.end();

  if (ssid != "") {
    WiFi.begin(ssid.c_str(), pass.c_str());
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) { delay(500); Serial.print("."); retry++; }
    if (WiFi.status() == WL_CONNECTED) {
      wifiConnected = true;
      Serial.println("\n✅ WiFi OK!");
    }
  }
}

void reconnectWiFi() {
  if (WiFi.status() != WL_CONNECTED) { WiFi.reconnect(); delay(5000); }
}

// --- BLE SETUP (Disederhanakan) ---
class MyCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) {
    String value = pCharacteristic->getValue();
    if (value.length() > 0) {
      StaticJsonDocument<200> doc;
      if (!deserializeJson(doc, value.c_str())) {
        preferences.begin("wifi-conf", false);
        preferences.putString("ssid", doc["ssid"].as<String>());
        preferences.putString("pass", doc["pass"].as<String>());
        preferences.end();
        Serial.println("✅ WiFi disave. Restart...");
        delay(1000); ESP.restart();
      }
    }
  }
};
class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) { deviceConnected = true; }
  void onDisconnect(BLEServer* pServer) { deviceConnected = false; BLEDevice::startAdvertising(); }
};
void setupBLE() {
  Serial.println("⚠️ Mode BLE Aktif.");
  BLEDevice::init((String(DEVICE_NAME_PREFIX) + getDeviceID()).c_str());
  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());
  BLEService *pService = pServer->createService(SERVICE_UUID);
  BLECharacteristic *pCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  pCharacteristic->setCallbacks(new MyCallbacks());
  pService->start();
  BLEDevice::startAdvertising();
}

void handleFactoryReset() {
  if (digitalRead(RESET_BTN) == LOW) {
    long start = millis();
    while (digitalRead(RESET_BTN) == LOW) {
      if (millis() - start > 3000) {
        preferences.begin("wifi-conf", false); preferences.clear(); preferences.end();
        ESP.restart();
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);

  pinMode(RESET_BTN, INPUT_PULLUP); pinMode(LED_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT); pinMode(MQ135_PIN, INPUT);
  pinMode(RELAY_LAMP, OUTPUT); pinMode(RELAY_POMPA_MINUM, OUTPUT);

  // Kondisi awal: kedua relay OFF
  digitalWrite(RELAY_LAMP, RELAY_OFF);
  digitalWrite(RELAY_POMPA_MINUM, RELAY_OFF);

  dht.begin();
  setupWiFi();
  setupTopics();

  if (wifiConnected) { client.setServer(MQTT_BROKER, MQTT_PORT); client.setCallback(callback); }
  else { setupBLE(); }
}

void loop() {
  handleFactoryReset();
  if (wifiConnected) {
    reconnectWiFi();
    if (!client.connected()) reconnectMQTT();
    client.loop();

    unsigned long now = millis();
    if (now - lastLdrCheck > INTERVAL_BACA_LDR) { lastLdrCheck = now; controlAutoLamp(); }
    if (now - lastSensorPublish > INTERVAL_KIRIM_SENSOR) {
      lastSensorPublish = now;
      String payload = createSensorPayload();
      if (client.connected() && client.publish(TOPIC_DATA.c_str(), payload.c_str())) {
        Serial.println("📤 Data: " + payload);
      }
    }
  }
}