# Smart Chicken Box (PCB) — Firmware ESP32

Firmware untuk kandang ayam pintar berbasis **ESP32 DevKit V1**. Perangkat membaca
suhu/kelembaban, kadar amonia, dan kondisi cahaya, lalu mengirimkannya ke backend
lewat **MQTT**. Dua relay mengendalikan **lampu** dan **pompa air minum**.

Versi saat ini: **LITE 2 Relay**. Kode sumber utama ada di [`pcb_baru.ino`](pcb_baru.ino).

---

## Ringkasan

| Item | Keterangan |
|------|------------|
| Mikrokontroler | ESP32 DevKit V1 (ESP32-WROOM-32) |
| Sensor | DHT22 (suhu/RH), MQ-135 (amonia), LDR (gelap/terang) |
| Aktuator | 2 relay: lampu (GPIO 17), pompa minum (GPIO 5) |
| Logika relay | **Active HIGH** — `HIGH` = ON, `LOW` = OFF |
| Konektivitas | WiFi 2.4 GHz + MQTT (port 1883) |
| Provisioning WiFi | BLE + simpan ke NVS (`Preferences`) |
| Interval publish | 30 detik |
| Cek LDR (lampu otomatis) | 2 detik |
| Bahasa | C++ (Arduino framework) |

---

## Arsitektur

```
+----------------------+   WiFi + MQTT     +---------------------------+
| ESP32 (kandang)      | ----------------->| VPS (Docker Compose)      |
|                      |  devices/{MAC}/   | Mosquitto (broker :1883)  |
| DHT22    GPIO 4      |  data             |         |                 |
| MQ-135   GPIO 34     | <-----------------|         v                 |
| LDR      GPIO 16     |  devices/{MAC}/   | MQTT Worker (Python)      |
| Relay 1  GPIO 17     |  control          |  - validasi payload       |
| Relay 2  GPIO 5      |                   |  - simpan sensor_logs     |
| Tombol   GPIO 0      |                   |  - alert + FCM push       |
+----------+-----------+                   |         |                 |
           | BLE provisioning              |         v                 |
+----------v-----------+   HTTPS/REST/WS   | FastAPI + PostgreSQL      |
| Flutter App          | <---------------->|                           |
+----------------------+                   +---------------------------+
```

Alur singkat:

1. ESP32 boot → baca SSID/password dari NVS.
2. Belum ada konfigurasi → aktifkan **BLE** (`Kandang Ayam <MAC>`), tunggu dikirim WiFi.
3. Sudah ada konfigurasi → connect WiFi → connect MQTT → subscribe topic control.
4. Setiap 30 detik publish JSON sensor; setiap 2 detik cek LDR untuk lampu otomatis.
5. Perintah dari app/backend masuk lewat topic control → relay diubah.

Detail protokol lengkap: [`HARDWARE_INTEGRATION.md`](HARDWARE_INTEGRATION.md).
Kontrak API backend: [`API_CONTRACT.md`](API_CONTRACT.md).

---

## Fitur

- **Publish data sensor** tiap 30 detik: `temperature`, `humidity`, `ammonia`, `light_level`.
- **Lampu otomatis** berdasarkan LDR (gelap → lampu ON), bisa di-override manual dari app.
- **Kontrol pompa minum** manual dari app/backend.
- **BLE provisioning**: kirim SSID/password tanpa upload ulang firmware.
- **Factory reset** lewat tombol GPIO 0 (tahan > 3 detik) — menghapus konfigurasi WiFi.
- **Auto-reconnect** WiFi dan MQTT, termasuk subscribe ulang topic control.
- **Kalibrasi amonia** lewat konstanta `R0` (default `5.27`), hasil dibatasi 0–500 ppm.

---

## Hardware & Pinout

| GPIO | Komponen | Mode | Catatan |
|:----:|----------|------|---------|
| 0 | Tombol reset | Input pull-up | Tahan > 3 detik = factory reset |
| 2 | LED status (built-in) | Output | Dideklarasikan, belum dipakai di logika |
| 4 | DHT22 data | Input | Butuh pull-up 10K ke 3.3V |
| 16 | LDR (digital) | Input | `HIGH` = gelap, `LOW` = terang |
| 17 | Relay 1 — lampu | Output | Active HIGH |
| 5 | Relay 2 — pompa minum | Output | Active HIGH |
| 34 | MQ-135 (analog) | Input-only | ADC1_CH6, tidak bisa jadi output |

> **GPIO 34 input-only.** Jangan dipakai untuk output.
>
> **Logika relay ada di satu tempat:** `RELAY_ON` / `RELAY_OFF` di bagian atas
> `pcb_baru.ino`. Modul relay yang active-LOW cukup menukar kedua define itu —
> tidak perlu mengubah kode lain. Saat boot kedua relay dipaksa OFF.

---

## Struktur Repo

| File | Isi |
|------|-----|
| `pcb_baru.ino` | Firmware utama (satu file, ~250 baris) |
| `README.md` | Dokumen ini — mulai dari sini |
| `HARDWARE_INTEGRATION.md` | Panduan integrasi hardware end-to-end: wiring, MQTT, kalibrasi, BLE, troubleshooting |
| `API_CONTRACT.md` | Kontrak REST/WebSocket backend untuk developer Flutter |
| `BLACKBOX_TESTING.md` | Rencana & hasil blackbox testing (TC-01 s/d TC-24) |

---

## Mulai Cepat

### 1. Prasyarat

- Arduino IDE 2.x
- Board package **ESP32 by Espressif Systems** (Boards Manager URL:
  `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`)
- Library dari Library Manager:
  - `DHT sensor library` (Adafruit) + `Adafruit Unified Sensor`
  - `PubSubClient` (Nick O'Leary)
  - `ArduinoJson` (Benoit Blanchon)
- `WiFi.h`, `BLEDevice.h`, `Preferences.h` sudah termasuk di board package ESP32.

### 2. Konfigurasi

Semua konstanta ada di bagian atas `pcb_baru.ino`:

```cpp
const char* MQTT_BROKER = "43.156.78.33";   // IP publik VPS
const int   MQTT_PORT   = 1883;
const char* MQTT_USER   = "device_user";
const char* MQTT_PASS   = "pkl_pcb_iot_bagus_2026";

const long INTERVAL_BACA_LDR     = 2000;    // 2 detik
const long INTERVAL_KIRIM_SENSOR = 30000;   // 30 detik

#define RELAY_ON   HIGH                     // tukar jadi LOW bila modul active-LOW
#define RELAY_OFF  LOW
```

### 3. Upload

1. Buka `pcb_baru.ino` di Arduino IDE.
2. Pilih **Tools → Board → ESP32 Dev Module** dan port COM yang benar.
3. Upload. Buka Serial Monitor **115200 baud**.

Saat boot, firmware mencetak topic MQTT yang dipakai:

```
=== CEK ALAMAT INI BRO! ===
Topic Control : devices/AABBCCDDEEFF/control
```

Catat MAC tersebut — dipakai untuk registrasi device di backend.

### 4. Provisioning WiFi (BLE)

Jika NVS kosong, ESP32 masuk mode BLE:

1. Scan BLE dari Flutter app / BLE scanner → pilih `Kandang Ayam AABBCCDDEEFF`.
2. Tulis JSON ke characteristic:
   ```json
   {"ssid": "NamaWiFi", "pass": "PasswordWiFi"}
   ```
3. ESP32 menyimpan ke NVS lalu **restart otomatis** dan connect ke WiFi.

| Parameter BLE | Nilai |
|---------------|-------|
| Nama device | `Kandang Ayam <MAC tanpa colon>` |
| Service UUID | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` |
| Characteristic UUID | `beb5483e-36e1-4688-b7f5-ea07361b26a8` |
| Property | Write / Write Without Response |

### 5. Registrasi ke Backend

Data hanya disimpan bila MAC sudah **register** dan **claim**:

```bash
curl -X POST {{BASE_URL}}/api/devices/register \
  -H "Authorization: Bearer <token>" \
  -H "Content-Type: application/json" \
  -d '{"mac_address": "AA:BB:CC:DD:EE:FF", "name": "Kandang Utara"}'
```

Format MAC di API pakai titik dua; format di topic MQTT tanpa titik dua.

### 6. Verifikasi

```bash
# Lihat semua pesan device
mosquitto_sub -h 43.156.78.33 -p 1883 \
  -u device_user -P pkl_pcb_iot_bagus_2026 -t "devices/#" -v
```

---

## Protokol MQTT

### Topic

```
Publish  : devices/{MAC}/data       (JSON sensor, tiap 30 detik)
Subscribe: devices/{MAC}/control    (perintah relay)
```

`{MAC}` = MAC address tanpa `:` (contoh `AABBCCDDEEFF`). QoS default PubSubClient
= 0; pesan tidak di-retain.

### Payload data (ESP32 → backend)

```json
{"temperature": 30.5, "humidity": 75.0, "ammonia": 12.5, "light_level": 1}
```

| Field | Tipe | Range | Catatan |
|-------|------|-------|---------|
| `temperature` | float | -40 … 80 | °C; `0.0` bila DHT22 gagal baca |
| `humidity` | float | 0 … 100 | %; `0.0` bila DHT22 gagal baca |
| `ammonia` | float | 0 … 500 | ppm, hasil formula MQ-135 (R0 = 5.27) |
| `light_level` | int | 0 / 1 | `0` = gelap, `1` = terang |

### Payload control (backend → ESP32)

```json
{"component": "lampu", "state": "ON"}
{"component": "pompa", "state": true}
```

- `state` menerima string `"ON"`/`"OFF"` maupun boolean `true`/`false`.
- `component` yang dikenali firmware: **`lampu`** dan **`pompa`**.
- Komponen lain (`kipas`, `exhaust_fan`, `pakan_otomatis`) **diabaikan** dan
  dicatat di Serial Monitor — hardware LITE tidak memilikinya.
- JSON tidak valid → diabaikan, tidak ada relay berubah.

---

## Mode Lampu

```
Boot ESP32
   │
   ▼
[Otomatis] ── LDR HIGH (gelap)  → lampu ON
   │           LDR LOW  (terang) → lampu OFF
   │
   │  terima control {"component":"lampu", ...}
   ▼
[Manual]   ── lampu mengikuti perintah app, LDR diabaikan
   │
   │  restart ESP32
   ▼
[Otomatis] (kembali default)
```

Mode manual **tidak tersimpan** — restart mengembalikan ke mode otomatis.

---

## Factory Reset

Tahan tombol di **GPIO 0** lebih dari **3 detik**:

1. Namespace NVS `wifi-conf` dihapus (`preferences.clear()`).
2. ESP32 restart dan masuk mode BLE.
3. Kirim ulang kredensial WiFi lewat BLE.

---

## Konfigurasi Penting

| Konstanta | Default | Fungsi |
|-----------|---------|--------|
| `MQTT_BROKER` / `MQTT_PORT` | `43.156.78.33` / `1883` | Alamat broker Mosquitto |
| `INTERVAL_KIRIM_SENSOR` | `30000` ms | Interval publish sensor |
| `INTERVAL_BACA_LDR` | `2000` ms | Interval cek lampu otomatis |
| `R0` | `5.27` | Resistansi referensi MQ-135 (hasil kalibrasi) |
| `RELAY_ON` / `RELAY_OFF` | `HIGH` / `LOW` | Polaritas modul relay |
| `DEVICE_NAME_PREFIX` | `"Kandang Ayam "` | Prefix nama BLE |

Prosedur kalibrasi MQ-135 ada di `HARDWARE_INTEGRATION.md` bagian 7.2.

---

## Testing

Rencana pengujian blackbox lengkap (TC-01 s/d TC-24) ada di
[`BLACKBOX_TESTING.md`](BLACKBOX_TESTING.md), mencakup:

- pengiriman data sensor dan penanganan sensor gagal,
- penerimaan control command (string & boolean),
- mode lampu otomatis vs manual,
- reconnect WiFi/MQTT,
- BLE provisioning dan factory reset.

Contoh perintah manual:

```bash
# Nyalakan lampu
mosquitto_pub -h 43.156.78.33 -p 1883 \
  -u device_user -P pkl_pcb_iot_bagus_2026 \
  -t "devices/AABBCCDDEEFF/control" -m '{"component":"lampu","state":"ON"}'

# Nyalakan pompa
mosquitto_pub -h 43.156.78.33 -p 1883 \
  -u device_user -P pkl_pcb_iot_bagus_2026 \
  -t "devices/AABBCCDDEEFF/control" -m '{"component":"pompa","state":true}'
```

---

## Troubleshooting Singkat

| Gejala | Cek |
|--------|-----|
| Tidak muncul di scan BLE | Ada WiFi tersimpan di NVS — lakukan factory reset |
| WiFi gagal connect saat boot | SSID/password salah atau sinyal lemah; kirim ulang via BLE |
| MQTT gagal (`rc=-2` / `rc=5`) | Broker tidak terjangkau atau kredensial salah; cek port 1883 |
| Data tidak masuk DB | MAC belum register/claim, atau topic salah format |
| Relay tidak merespons | Polaritas relay terbalik (`RELAY_ON`/`RELAY_OFF`), wiring IN/VCC/GND |
| Amonia selalu 0 | Sensor belum burn-in 24–48 jam, atau `R0` belum dikalibrasi |
| Suhu/RH selalu 0 | DHT22 gagal baca — cek wiring dan pull-up 10K |

Tabel lengkap: `HARDWARE_INTEGRATION.md` bagian 9.

---

## Batasan & Rencana Lanjutan

- Kredensial MQTT masih **hardcoded** di firmware — sebaiknya dipindah ke
  provisioning/NVS sebelum produksi.
- Belum ada **OTA update**, watchdog timer, dan deep sleep.
- BLE hanya aktif saat boot jika WiFi gagal; tidak ada fallback ke BLE saat runtime.
- Komponen backend `kipas`, `exhaust_fan`, `pakan_otomatis` belum ada hardware-nya.
- `light_level` saat ini biner (gelap/terang), belum lux.
- Rekomendasi pengembangan: auto-exhaust berbasis amonia, OTA, heartbeat eksplisit.

---

## Dokumentasi Terkait

| Dokumen | Untuk siapa |
|---------|-------------|
| [`HARDWARE_INTEGRATION.md`](HARDWARE_INTEGRATION.md) | Hardware/embedded engineer — wiring, MQTT, kalibrasi, BLE |
| [`API_CONTRACT.md`](API_CONTRACT.md) | Developer Flutter/mobile — REST, WebSocket, RBAC |
| [`BLACKBOX_TESTING.md`](BLACKBOX_TESTING.md) | QA — skenario uji dan format hasil |

Repo: `git@github.com:Bagus-DevLab/firmware_pcb.git`
