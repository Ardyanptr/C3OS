# Menyalakan OLED C3OS

C3OS memakai OLED SSD1315 128×64 melalui I2C hardware pada ESP32-C3. Sambungkan SDA ke GPIO4, SCL ke GPIO5, GND ke GND, dan VCC sesuai spesifikasi modul. Gunakan logika 3,3 V. Firmware tidak memakai pin reset OLED atau mengatur alamat I2C secara eksplisit. Lihat [diagram sambungan](PIN.md).

## Kode asli C3OS

[config.h](C3OS/src/config/config.h#L10) mendefinisikan pin dan kelas `C3OSDisplay` yang mewarisi `U8G2_SSD1315_128X64_NONAME_F_HW_I2C`. [main.cpp](C3OS/src/main.cpp#L97) membuat objek layar tanpa rotasi dan tanpa pin reset.

```cpp
#define SDA_PIN 4
#define SCL_PIN 5

C3OSDisplay display(U8G2_R0, U8X8_PIN_NONE);
```

Berikut potongan asli [setup() di main.cpp](C3OS/src/main.cpp#L1756).

```cpp
    delay(50);
    Wire.begin(SDA_PIN, SCL_PIN, 800000);
    Wire.setTimeOut(50);
    Wire.setClock(800000);

    eep.begin();  // Ensure EEPROM is initialized

    display.setBusClock(800000);
    i2cMutex = xSemaphoreCreateMutex();

    display.begin();
    display.setContrast(200);
    display.setFont(u8g2_font_6x10_tr);
    display.setBitmapMode(1);

    display.sendBuffer();

```

`display.begin()` menginisialisasi layar. Kontras awal adalah 200. Blok ini belum menggambar teks sehingga layar bisa tampak kosong setelah `sendBuffer()`.

`eep.begin()` menginisialisasi EEPROM pada bus yang sama. [C3OSDisplay::sendBuffer()](C3OS/src/component/process_manager.cpp#L138) memeriksa apakah tugas sedang aktif di latar depan dan mengambil mutex I2C sebelum mengirim gambar.

## Contoh mandiri untuk menguji layar

Gunakan proyek Arduino ESP32-C3 terpisah dengan dependensi PlatformIO `olikraus/U8g2@2.36.15` sesuai [platformio.ini](C3OS/platformio.ini). Contoh ini memakai driver U8g2 secara langsung tanpa EEPROM dan pengelola tugas C3OS. Teks **C3OS OLED OK** menandakan gambar berhasil dikirim.

```cpp
#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

constexpr int SDA_PIN = 4;
constexpr int SCL_PIN = 5;
constexpr uint32_t I2C_HZ = 400000;

U8G2_SSD1315_128X64_NONAME_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);

void setup() {
    delay(50);
    Wire.begin(SDA_PIN, SCL_PIN, I2C_HZ);
    Wire.setTimeOut(50);
    Wire.setClock(I2C_HZ);
    display.setBusClock(I2C_HZ);
    display.begin();
    display.setContrast(200);
    display.setFont(u8g2_font_6x10_tr);
    display.setBitmapMode(1);

    display.clearBuffer();
    display.drawStr(8, 32, "C3OS OLED OK");
    display.sendBuffer();
}

void loop() {}
```

Kode asli meminta 800 kHz. Contoh uji memakai 400 kHz sesuai [batas I2C ESP32-C3 dari Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/i2c.html). Jika layar tetap kosong, coba `I2C_HZ = 100000`, periksa kabel SDA dan SCL, lalu cocokkan alamat modul dengan hasil pemindaian I2C.
