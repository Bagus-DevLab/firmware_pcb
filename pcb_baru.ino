#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h> 
#include <Preferences.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <DHT.h>

// ========================================================
// 1. KONFIGURASI 
// ========================================================

// --- HARDWARE PINS ---
#define RESET_BTN 0         
#define LED_PIN 2           
#define DHT_PIN 4
#define LDR_PIN 16
#define RELAY_LAMP 17
#define RELAY_POMPA_MINUM 5
#define RELAY_POMPA_SIRAM 18

// Pin analog untuk MQ135 (Pastikan pin mendukung ADC, misal GPIO 34, 35, 32, atau 33)
#define MQ135_PIN 34 

// --- SENSOR SETUP ---
#define DHT_TYPE DHT22
DHT dht(DHT_PIN, DHT_TYPE);

// --- MQTT SETTINGS ---
const char* MQTT_BROKER    = "api.pcb.my.id"; 
const int   MQTT_PORT      = 1883; 
const char* MQTT_USER      = "device_user";
const char* MQTT_PASS      = "pkl_pcb_iot_bagus_2026";

// --- BLE SETTINGS ---
#define DEVICE_NAME_PREFIX  "kandang AYam" 
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"

// ========================================================
// 2. VARIABEL TOPIK (DINAMIS SESUAI BACKEND)
// ========================================================
String TOPIC_DATA;
String TOPIC_CONTROL;

// ========================================================
// 3. OBJEK & VARIABEL GLOBAL
// ========================================================
Preferences preferences;
WiFiClient espClient; 
PubSubClient client(espClient);

bool deviceConnected = false;
bool wifiConnected = false;

// Variabel Logika Sensor
bool modeLampuOtomatis = true;
unsigned long previousMillis = 0;
unsigned long previousStatusMillis = 0;
const long INTERVAL_BACA_SENSOR  = 2000;
const long INTERVAL_KIRIM_STATUS = 5000;

// Variabel Kalibrasi MQ135
// Catatan: R0 harus dikalibrasi di udara bersih agar akurat.
float R0 = 97.2; 

// ========================================================
// 4. FUNGSI BANTUAN
// ========================================================

String getDeviceID() {
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  return mac;
}

void setupTopics() {
  String id = getDeviceID();
  TOPIC_DATA    = "devices/" + id + "/data";
  TOPIC_CONTROL = "devices/" + id + "/control";

  Serial.println("--- DYNAMIC TOPICS SET ---");
  Serial.println("Publish Topic : " + TOPIC_DATA);
  Serial.println("Control Topic : " + TOPIC_CONTROL);
}

void publishState(String topic, String payload) {
  if (client.connected()) {
    client.publish(topic.c_str(), payload.c_str(), true); 
  }
}

// ========================================================
// 5. MQTT CALLBACK (LOGIKA KONTROL)
// ========================================================
void callback(char* topic, byte* payload, unsigned int length) {
  String t = String(topic);
  
  if (t == TOPIC_CONTROL) {
    StaticJsonDocument<200> doc;
    DeserializationError error = deserializeJson(doc, payload, length);

    if (!error) {
      String component = doc["component"];
      String state = doc["state"];
      bool turnOn = (state == "ON");

      Serial.printf("📩 MQTT Kontrol: Komponen=%s, State=%s\n", component.c_str(), state.c_str());

      if (component == "lampu") {
        modeLampuOtomatis = false;
        digitalWrite(RELAY_LAMP, turnOn ? LOW : HIGH);
      } 
      else if (component == "pompa") {
        digitalWrite(RELAY_POMPA_MINUM, turnOn ? LOW : HIGH);
      }
      else if (component == "kipas") {
        digitalWrite(RELAY_POMPA_SIRAM, turnOn ? LOW : HIGH);
      } 
      else if (component == "pakan_otomatis") {
        Serial.println("Pakan otomatis tidak tersedia di hardware ini.");
      }
    } else {
      Serial.println("❌ Gagal parsing JSON dari Control Topic!");
    }
  }
}

void setupMQTT() {
  client.setServer(MQTT_BROKER, MQTT_PORT);
  client.setCallback(callback);
}

void reconnect() {
  if (!client.connected()) {
    String clientId = "ESP32-" + getDeviceID();
    Serial.print("Menghubungkan MQTT ...");
    
    if (client.connect(clientId.c_str(), MQTT_USER, MQTT_PASS)) {
      Serial.println("Berhasil!");
      client.subscribe(TOPIC_CONTROL.c_str());
      Serial.println("Listening Control Topic...");
    } else {
      Serial.print("Gagal, rc=");
      Serial.println(client.state());
      delay(2000);
    }
  }
}

// ========================================================
// 6. BLE LOGIC
// ========================================================
class MyCallbacks: public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pCharacteristic) {
      String value = pCharacteristic->getValue(); 
      if (value.length() > 0) {
        Serial.println("📨 Terima Data BLE...");
        StaticJsonDocument<200> doc;
        DeserializationError error = deserializeJson(doc, value.c_str());

        if (!error) {
          String ssid = doc["ssid"];
          String pass = doc["pass"];
          Serial.println("Menyimpan Config: " + ssid);
          preferences.begin("wifi-conf", false);
          preferences.putString("ssid", ssid);
          preferences.putString("pass", pass);
          preferences.end();
          Serial.println("Restarting...");
          delay(1000);
          ESP.restart();
        } else {
          Serial.println("❌ JSON Error!");
        }
      }
    }
};

class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) { deviceConnected = true; Serial.println("📱 HP Terkoneksi!"); };
    void onDisconnect(BLEServer* pServer) { deviceConnected = false; Serial.println("📱 HP Putus."); BLEDevice::startAdvertising(); }
};

// ========================================================
// 7. SETUP UTAMA
// ========================================================
void setup() {
  Serial.begin(115200);
  
  WiFi.mode(WIFI_STA);
  delay(100); 

  pinMode(RESET_BTN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(MQ135_PIN, INPUT); 
  pinMode(RELAY_LAMP, OUTPUT);
  pinMode(RELAY_POMPA_MINUM, OUTPUT);
  pinMode(RELAY_POMPA_SIRAM, OUTPUT);

  digitalWrite(RELAY_LAMP, HIGH);
  digitalWrite(RELAY_POMPA_MINUM, HIGH);
  digitalWrite(RELAY_POMPA_SIRAM, HIGH);

  dht.begin();
  
  Serial.println("\n=================================");
  Serial.print("🆔 DEVICE ID: ");
  Serial.println(getDeviceID());
  Serial.println("=================================\n");

  setupTopics(); 

  preferences.begin("wifi-conf", true);
  String ssid = preferences.getString("ssid", "");
  String pass = preferences.getString("pass", "");
  preferences.end();

  if (ssid != "") {
    Serial.println("🚀 Config Ditemukan: " + ssid);
    WiFi.begin(ssid.c_str(), pass.c_str());

    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
      delay(500); Serial.print(".");
      digitalWrite(LED_PIN, !digitalRead(LED_PIN)); 
      retry++;
    }
    Serial.println("");

    if (WiFi.status() == WL_CONNECTED) {
      wifiConnected = true;
      digitalWrite(LED_PIN, HIGH);
      Serial.println("✅ WiFi Connected!");
      setupMQTT();               
    }
  }

  if (!wifiConnected) {
    Serial.println("⚠️ WiFi Gagal/Kosong. Masuk Mode BLE.");
    digitalWrite(LED_PIN, LOW);
    
    String devName = String(DEVICE_NAME_PREFIX) + getDeviceID();
    BLEDevice::init(devName.c_str());
    BLEServer *pServer = BLEDevice::createServer();
    pServer->setCallbacks(new MyServerCallbacks());
    BLEService *pService = pServer->createService(SERVICE_UUID);
    BLECharacteristic *pCharacteristic = pService->createCharacteristic(
                                               CHARACTERISTIC_UUID,
                                               BLECharacteristic::PROPERTY_WRITE |
                                               BLECharacteristic::PROPERTY_WRITE_NR
                                             );
    pCharacteristic->setCallbacks(new MyCallbacks());
    pService->start();
    BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(SERVICE_UUID);
    pAdvertising->setScanResponse(true);
    pAdvertising->setMinPreferred(0x06);
    BLEDevice::startAdvertising();
    Serial.println("🦷 BLE Aktif: " + devName);
  }
}

// ========================================================
// 8. LOOP UTAMA
// ========================================================
void loop() {
  if (digitalRead(RESET_BTN) == LOW) {
    long start = millis();
    while (digitalRead(RESET_BTN) == LOW) {
      if (millis() - start > 3000) {
        Serial.println("\n♻️ RESET PABRIK!");
        for(int i=0; i<5; i++) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(100); }
        preferences.begin("wifi-conf", false);
        preferences.clear();
        preferences.end();
        ESP.restart();
      }
    }
  }

  if (wifiConnected) {
    if (!client.connected()) reconnect();
    client.loop();

    unsigned long now = millis();

    // 1. OTOMATISASI LAMPU (Tiap 2 detik)
    if (now - previousMillis > INTERVAL_BACA_SENSOR) {
      previousMillis = now;
      int cahaya = digitalRead(LDR_PIN); 

      if (modeLampuOtomatis) {
        if (cahaya == HIGH) { 
           digitalWrite(RELAY_LAMP, LOW); 
        } else { 
           digitalWrite(RELAY_LAMP, HIGH); 
        }
      }
    }

    // 2. KIRIM DATA SENSOR KE BACKEND DALAM 1 JSON (Tiap 5 detik)
    if (now - previousStatusMillis > INTERVAL_KIRIM_STATUS) {
      previousStatusMillis = now;
      
      // BACA DHT22 DENGAN JEDA 
      float hum  = dht.readHumidity();
      delay(250); 
      float suhu = dht.readTemperature();

      // BACA MQ135 (PERBAIKAN LOGIKA)
      int mq_adc = analogRead(MQ135_PIN);
      float voltage = mq_adc * (3.3 / 4095.0); 
      float ammonia = 0;
      
      // Cegah perhitungan infinity (e23) dengan memastikan voltage cukup
      if (voltage > 0.1) {
        float Rs = 10.0 * ((3.3 - voltage) / voltage); 
        
        // Hindari pembagian dengan nol jika R0 belum tersetting benar
        if (R0 > 0) {
          float ratio = Rs / R0;
          ammonia = 102.2 * pow(ratio, -2.473);
        }
        
        // BATASI NILAI AMONIA: Biar database FastAPI gak jebol (Maks 1000 PPM)
        if (ammonia > 1000.0) {
          ammonia = 1000.0;
        } else if (ammonia < 0.0) {
          ammonia = 0.0;
        }
      }

      StaticJsonDocument<200> doc;
      
      // CEK ERROR DHT
      if (isnan(suhu) || isnan(hum)) {
        Serial.println("❌ Gagal membaca dari sensor DHT!");
        doc["temperature"] = 0; // WAJIB "temperature"
        doc["humidity"] = 0;    // WAJIB "humidity"
      } else {
        doc["temperature"] = suhu; 
        doc["humidity"] = hum;
      }

      doc["ammonia"] = isnan(ammonia) ? 0 : ammonia; // WAJIB "ammonia"

      char jsonBuffer[200];
      serializeJson(doc, jsonBuffer);

      publishState(TOPIC_DATA, jsonBuffer);
      Serial.println("📤 Data Sensor Dikirim: " + String(jsonBuffer));
    }
  }
  
  delay(10);
}