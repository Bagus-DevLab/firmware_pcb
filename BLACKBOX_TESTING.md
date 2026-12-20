# Blackbox Testing — Smart Chicken Box (PCB) IoT

> **Nama:** Bagus
> **Peran:** IoT Developer (Firmware ESP32)
> **Tanggal:** 27 Mei 2026
> **Perangkat:** ESP32 DevKit V1
> **Firmware:** `pcb_baru.ino` (Versi LITE — 2 Relay)
> **Diperbarui:** 2026-12-20 — broker `43.156.78.33`, relay Active HIGH, QoS 0

---

## Metode Pengujian

Blackbox testing dilakukan dengan menguji **input dan output yang terlihat dari luar** tanpa melihat isi kode. Pengujian dibagi menjadi 5 kelompok:

1. Pengiriman Data Sensor
2. Penerimaan Control Command
3. Mode Lampu Otomatis vs Manual
4. Konektivitas & Recovery
5. BLE Provisioning & Factory Reset

**Tools yang digunakan:**
- Arduino IDE Serial Monitor
- `mosquitto_pub` / `mosquitto_sub` (simulasi backend)
- Postman / `curl` (cek API)
- Flutter App / BLE Scanner

---

## A. Pengiriman Data Sensor

| ID | Skenario | Input | Expected Output | Hasil | Keterangan |
|----|----------|-------|-----------------|-------|------------|
| TC-01 | Sensor normal | DHT22 & MQ-135 terpasang, WiFi & MQTT terhubung | Serial Monitor tampil JSON, data muncul di API `/logs` | | |
| TC-02 | Sensor DHT22 dicabut | Kabel DHT22 dilepas | Nilai `temperature` & `humidity` = 0, data tetap terkirim | | |
| TC-03 | Interval publish | Amati Serial Monitor selama 2 menit | Data terkirim setiap ±30 detik | | |
| TC-04 | MAC tidak terdaftar | Flash ESP32 baru (belum diregister ke backend) | Backend log: `"Unknown MAC"`, data tidak tersimpan di DB | | |

---

## B. Penerimaan Control Command

| ID | Skenario | Input | Expected Output | Hasil | Keterangan |
|----|----------|-------|-----------------|-------|------------|
| TC-05 | Nyalakan lampu (string) | `mosquitto_pub` kirim `{"component":"lampu","state":"ON"}` | Relay lampu menyala (bunyi klik), LED relay ON | | |
| TC-06 | Matikan lampu (string) | Kirim `{"component":"lampu","state":"OFF"}` | Relay lampu mati | | |
| TC-07 | Nyalakan pompa (boolean) | Kirim `{"component":"pompa","state":true}` | Relay pompa menyala | | |
| TC-08 | Matikan pompa (boolean) | Kirim `{"component":"pompa","state":false}` | Relay pompa mati | | |
| TC-09 | Komponen tidak ada di hardware | Kirim `{"component":"kipas","state":"ON"}` | Serial Monitor: `"Perintah diabaikan"`, tidak ada relay berubah | | |
| TC-10 | JSON tidak valid | Kirim string `"bukan json"` ke topic control | Serial Monitor: `"Gagal parsing JSON"`, tidak ada relay berubah | | |
| TC-11 | Topic salah | Kirim ke topic `devices/{MAC}/data` (bukan `/control`) | ESP32 mengabaikan pesan, tidak ada relay berubah | | |

---

## C. Mode Lampu Otomatis vs Manual

| ID | Skenario | Input | Expected Output | Hasil | Keterangan |
|----|----------|-------|-----------------|-------|------------|
| TC-12 | Lampu otomatis — kondisi gelap | Tutup/halangi LDR dari cahaya | Lampu menyala otomatis dalam ±2 detik | | |
| TC-13 | Lampu otomatis — kondisi terang | Buka LDR (kena cahaya langsung) | Lampu mati otomatis dalam ±2 detik | | |
| TC-14 | Override ke mode manual | Kirim control command `{"component":"lampu","state":"ON"}` saat mode otomatis aktif | Mode otomatis berhenti, lampu menyala mengikuti perintah manual | | |
| TC-15 | Manual tidak terpengaruh LDR | Setelah TC-14, halangi LDR | Lampu tetap ON, tidak berubah mengikuti LDR | | |
| TC-16 | Kembali ke mode otomatis | Restart ESP32 setelah TC-14 | Mode otomatis aktif kembali, lampu mengikuti LDR | | |

---

## D. Konektivitas & Recovery

| ID | Skenario | Input | Expected Output | Hasil | Keterangan |
|----|----------|-------|-----------------|-------|------------|
| TC-17 | WiFi putus lalu nyambung kembali | Matikan router, tunggu 30 detik, nyalakan lagi | ESP32 reconnect otomatis, publish data sensor kembali berjalan | | |
| TC-18 | MQTT broker restart | Restart Mosquitto di VPS (`docker compose restart mosquitto`) | ESP32 reconnect ke MQTT + subscribe ulang ke topic control | | |
| TC-19 | Control command setelah reconnect MQTT | Kirim control command setelah TC-18 | Relay merespons perintah dengan normal | | |
| TC-20 | Boot tanpa konfigurasi WiFi | Flash bersih / factory reset lalu restart | ESP32 masuk mode BLE, nama `"Kandang Ayam {MAC}"` muncul saat scan BLE | | |

---

## E. BLE Provisioning & Factory Reset

| ID | Skenario | Input | Expected Output | Hasil | Keterangan |
|----|----------|-------|-----------------|-------|------------|
| TC-21 | Kirim konfigurasi WiFi via BLE | Kirim `{"ssid":"NamaWiFi","pass":"PasswordWiFi"}` dari Flutter/BLE app | ESP32 restart otomatis, berhasil connect ke WiFi yang dikirim | | |
| TC-22 | Kirim JSON tidak valid via BLE | Kirim string `"salah format"` via BLE | ESP32 tidak restart, tidak ada perubahan | | |
| TC-23 | Factory reset penuh | Tahan tombol GPIO 0 selama **lebih dari 3 detik** | ESP32 restart, masuk mode BLE (konfigurasi WiFi terhapus dari NVS) | | |
| TC-24 | Tombol ditekan kurang dari 3 detik | Tahan tombol GPIO 0 lalu lepas sebelum 3 detik | Tidak ada yang terjadi, ESP32 tetap berjalan normal | | |

---

## Keterangan Kolom Hasil

| Simbol | Arti |
|--------|------|
| ✅ Pass | Output sesuai dengan expected output |
| ❌ Fail | Output tidak sesuai, dicatat di kolom Keterangan |

---

## Perintah Pengujian MQTT

```bash
# Publish data sensor (simulasi ESP32)
mosquitto_pub -h 43.156.78.33 -p 1883 -u "device_user" -P "pkl_pcb_iot_bagus_2026" \
  -t "devices/AABBCCDDEEFF/data" \
  -m '{"temperature":28.5,"humidity":72.0,"ammonia":15.0,"light_level":1}'

# Nyalakan lampu
mosquitto_pub -h 43.156.78.33 -p 1883 -u "device_user" -P "pkl_pcb_iot_bagus_2026" \
  -t "devices/AABBCCDDEEFF/control" \
  -m '{"component":"lampu","state":"ON"}'

# Nyalakan pompa (boolean)
mosquitto_pub -h 43.156.78.33 -p 1883 -u "device_user" -P "pkl_pcb_iot_bagus_2026" \
  -t "devices/AABBCCDDEEFF/control" \
  -m '{"component":"pompa","state":true}'

# Monitor semua topic (untuk verifikasi)
mosquitto_sub -h 43.156.78.33 -p 1883 -u "device_user" -P "pkl_pcb_iot_bagus_2026" \
  -t "devices/#" -v
```

> Ganti `AABBCCDDEEFF` dengan MAC address ESP32 yang sebenarnya.
