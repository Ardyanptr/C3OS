# Pin dan diagram sambungan C3OS

ESP32-C3 mengendalikan tombol, layar, memori, sensor jarak, dan dua board pendamping. Nomor GPIO dan GP di bawah mengikuti firmware, bukan urutan kaki fisik pada header. Diagram menunjukkan jalur sinyal. Sambungkan GND semua board dan modul, gunakan logika 3,3 V, dan sesuaikan catu daya dengan spesifikasi setiap modul.

## Diagram sambungan

```text
ESP32-C3                    Tombol sesaat (aktif LOW)
GPIO0  --------------------[ UP     ]---- GND
GPIO1  --------------------[ DOWN   ]---- GND
GPIO2  --------------------[ OK     ]---- GND
GPIO3  --------------------[ ACTION ]---- GND

ESP32-C3                    Bus I2C bersama
GPIO4  SDA <--------------+--- SDA OLED SSD1315
                          +--- SDA EEPROM AT24C256
                          +--- SDA VL53L0X
                          +--- GP18 Raspberry Pi Pico
GPIO5  SCL ---------------+--- SCL OLED SSD1315
                          +--- SCL EEPROM AT24C256
                          +--- SCL VL53L0X
                          +--- GP19 Raspberry Pi Pico

ESP32-C3                    ESP8266 (NodeMCU)       Raspberry Pi Pico
GPIO6  TX  ---------------> GPIO12 D6 RX
GPIO7  RX  <--------------- GPIO13 D7 TX
GPIO10     ---------------> RST
                            GPIO4  D2 ------------> RUN (reset, perlu verifikasi)
                                                    USB <----> komputer
```

**GPIO6 juga ditetapkan untuk buzzer KeyboardCat.** Diagram mengutamakan UART. Jangan gunakan buzzer dan TX pada jalur yang sama secara bersamaan. Untuk memakai keduanya, pindahkan buzzer ke GPIO yang tersedia dan ubah variabel `buzzer` di [play_keyboard.cpp](C3OS/src/app/KeyboardCat/play_keyboard.cpp).

## ESP32-C3 · C3OS

| GPIO | Nama di firmware | Fungsi |
|---|---|---|
| 0 | `BUTTON_UP` | Navigasi atas |
| 1 | `BUTTON_DOWN` | Navigasi bawah |
| 2 | `BUTTON_OK` | Pilih atau konfirmasi |
| 3 | `BUTTON_ACTION` | Aksi dan bangun dari deep sleep saat LOW |
| 4 | `SDA_PIN` | Data I2C dua arah |
| 5 | `SCL_PIN` | Clock I2C dari ESP32-C3 |
| 6 | `ESP8266_TX` / `buzzer` | Keluaran Serial1 ke ESP8266 atau nada KeyboardCat |
| 7 | `ESP8266_RX` | Masukan Serial1 dari ESP8266 |
| 10 | `ESP8266_RST` | Reset ESP8266 dengan pulsa LOW 50 ms lalu HIGH |

OneButton menggunakan pull-up internal. Tombol terbuka terbaca HIGH dan tombol ditekan terbaca LOW. Fitur GPIO dinamis di [WiFiTelnetFunction.h](C3OS/src/app/WiFiApp/WiFiTelnetFunction.h) tidak memiliki alokasi pin tetap.

## ESP8266 · ESP8266C3

| GPIO / pin | Label NodeMCU | Fungsi |
|---|---|---|
| 12 | D6 | RX SoftwareSerial dari GPIO6 ESP32-C3 |
| 13 | D7 | TX SoftwareSerial ke GPIO7 ESP32-C3 |
| 4 | D2 | Kontrol reset Pico. Firmware menarik LOW selama 100 ms lalu melepas pin ke mode input |
| 2 | D4 | LED bawaan aktif LOW pada varian NodeMCU |
| 1 / 3 | TX / RX | Serial debug standar ESP8266, 115200 baud |
| RST | RST | Masukan reset dari GPIO10 ESP32-C3 |

**UART antarboard memakai 115200 baud, 8N1.** Dua baris log di [esp826.cpp](C3OS/src/system16/esp826.cpp) menampilkan RX dan TX terbalik. Tabel mengikuti argumen `Serial1.begin`, konstanta [esp826.h](C3OS/src/system16/esp826.h), dan konstruktor [SoftwareSerial](ESP8266C3/src/main.cpp).

Jalur D2 ke RUN disimpulkan dari [penangan perintah reset](ESP8266C3/src/HandleUartMessage.cpp). Periksa jalur fisik sebelum menyambung. Perintah `holdrp2040` justru mengatur D2 HIGH sehingga tidak menahan RUN pada LOW. Pemetaan D2, D6, D7 dan LED mengikuti [varian NodeMCU Arduino](https://github.com/esp8266/Arduino/blob/master/variants/nodemcu/pins_arduino.h).

## Raspberry Pi Pico · C3RP2040

| Pin | Fungsi |
|---|---|
| GP18 | SDA pada Wire1, terhubung ke GPIO4 ESP32-C3 |
| GP19 | SCL pada Wire1, terhubung ke GPIO5 ESP32-C3 |
| GP25 | LED bawaan Pico untuk status dan kedip |
| RUN | Masukan reset yang diperkirakan terhubung ke D2 ESP8266 |
| USB | Keyboard HID dan serial debug ke komputer |

GP18 dan GP19 berada di **Pico**. Pada ESP32-C3, GPIO18 dan GPIO19 adalah jalur D− dan D+ USB native jika digunakan. [Konfigurasi C3OS](C3OS/platformio.ini) mengaktifkan USB CDC saat boot.

## Perangkat I2C

Semua perangkat dipasang paralel pada SDA dan SCL. Gunakan pull-up ke 3,3 V dan periksa apakah modul sudah menyediakannya.

| Perangkat | Alamat 7-bit | Teknologi dan fungsi |
|---|---|---|
| OLED SSD1315 128×64 | Default U8g2, cek pada modul | Tampilan grafis hardware I2C tanpa GPIO reset khusus |
| AT24C256 | `0x50` | EEPROM eksternal untuk data persisten |
| VL53L0X | `0x29` | Sensor jarak Time-of-Flight untuk penggaris, radar, dan deteksi saku |
| RP2040 | `0x42` | Target I2C untuk perintah keyboard, LED, dan benchmark |

**Perhatikan frekuensi I2C.** [main.cpp](C3OS/src/main.cpp) meminta 800 kHz untuk Wire dan U8g2. [Dokumentasi Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/i2c.html) menetapkan batas 400 kHz untuk ESP32-C3 sebagai master. Untuk pengujian, gunakan 100 kHz atau 400 kHz sesuai kemampuan semua modul. Samakan nilai di `Wire.begin`, `Wire.setClock`, dan `display.setBusClock`.

## Teknologi firmware dan sumber pemetaan

- **C3OS** menggunakan PlatformIO, Arduino C++, FreeRTOS, LittleFS, Wi-Fi, BLE, dan Lua. Lihat [konfigurasi pin dan layar](C3OS/src/config/config.h), [wake-up](C3OS/src/emergency/eme_shutdown.h), [sensor jarak](C3OS/src/app/Essential/Ruler.cpp), dan [tautan Pico](C3OS/src/component/rp2040link.h).
- **ESP8266C3** menggunakan Arduino ESP8266, Wi-Fi, LittleFS, dan SoftwareSerial. Lihat [target esp12e](ESP8266C3/platformio.ini) dan [inisialisasi](ESP8266C3/src/main.cpp).
- **C3RP2040** menggunakan Arduino-Pico Earle Philhower, Wire1, dan USB HID. Lihat [target Pico](C3RP2040/platformio.ini) dan [firmware Pico](C3RP2040/src/main.cpp).

Pemetaan ini berasal dari kode sumber. Sambungan fisik, alamat OLED, dan kecepatan bus aktual belum diuji pada perangkat.
