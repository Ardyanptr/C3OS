# C3OS hardware and wiring

[Home](../README.md) · [Build and flash](Build.md)

## Choose your boards

| Component | Role | Requirement |
| --- | --- | --- |
| ESP32-C3 with 4 MB flash | C3OS host, FreeRTOS, LittleFS, Wi-Fi, BLE, display, and buttons | PlatformIO target `esp32-c3-devkitc-02`. For a mini board with the same chip, check its header pinout and USB interface. |
| SSD1315 128×64 I2C OLED and four momentary buttons | Local controls | Required to operate the local menu and apps. |
| Raspberry Pi Pico with RP2040 | C3EC, USB HID, keyboard suggestions, C3VM, and other Pico features | Target `pico`. Required for Pico-dependent features. |
| ESP8266 ESP-12E, such as NodeMCU | UART coprocessor for legacy networking and legacy MemFusion | Target `esp12e`. Host Wi-Fi and Phone Link use the ESP32-C3 radio. |
| AT24C256 32 KiB | External EEPROM for C3TPM, settings, and some recovery records | Optional for unprovisioned development boot. Keep the original EEPROM connected after provisioning. |
| VL53L0X | Distance sensor for Ruler, Radar Maker, and pocket detection | Optional. Distance features require it. |

Use **USB data cables** for flashing and diagnostics. Disconnect power before changing the wiring. Connect the grounds and use **3.3 V logic**. Keep 5 V away from GPIO pins. Power each board according to its specifications, especially when multiple boards are connected to USB. Avoid tying together regulator outputs or 5 V USB rails from different power sources. [ESP32-C3-DevKitC-02 power options](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32c3/hw-reference/esp32c3/user-guide-devkitc-02.html) · [Pico datasheet](https://datasheets.raspberrypi.org/pico/pico_datasheet.pdf)

## ESP32-C3, OLED, EEPROM, sensor, and buttons

Use the **GPIO numbers** printed on your board or specified in its pinout. Check physical header positions against the pinout for your board.

| ESP32-C3 | Connect to | Notes |
| --- | --- | --- |
| GPIO0 | **UP** button to GND | Active low, internal pull-up |
| GPIO1 | **DOWN** button to GND | Active low |
| GPIO2 | **OK** button to GND | Active low. GPIO2 is a strapping pin. Release OK at power-on, reset, and while entering download mode. |
| GPIO3 | **ACTION** button to GND | Active low. Also used to wake from deep sleep. |
| GPIO4 | SDA on OLED, EEPROM, and VL53L0X, plus Pico GP18 | Shared I2C data |
| GPIO5 | SCL on OLED, EEPROM, and VL53L0X, plus Pico GP19 | Shared I2C clock |
| GPIO6 | ESP8266 GPIO12 RX (NodeMCU D6) | ESP32-C3 TX |
| GPIO7 | ESP8266 GPIO13 TX (NodeMCU D7) | ESP32-C3 RX |
| GPIO10 | ESP8266 RST | Active-low reset from the host |
| GND | GND on all devices | Common ground |

Connect I2C SDA and SCL in parallel. Connect VCC to a regulated **3.3 V** supply where the module is rated for it and connect each module's GND to host GND. For a breakout requiring a different supply voltage, check its regulator and level shifter. On the host side, pull SDA and SCL up to **3.3 V**. Check which breakouts already include pull-ups before wiring several in parallel.

| I2C device | 7-bit address | Notes |
| --- | --- | --- |
| SSD1315 | Usually `0x3C`. Check the actual module. | U8g2 SSD1315 128×64 driver with its default address. No dedicated OLED reset GPIO is assigned. |
| AT24C256 | `0x50` | Set the module's address pins for `0x50`. |
| VL53L0X | `0x29` | Use SDA, SCL, GND, and module power. The base wiring leaves XSHUT and interrupt unassigned. |
| Pico | `0x42` | Wire1 in I2C target mode on GP18 and GP19. |

The host currently requests **800 kHz** when it initializes Wire. Espressif documents up to **400 kHz** for ESP32-C3 I2C master operation. If the OLED flickers or peripherals fail to acknowledge, test short wiring and a **100 kHz** bus first. In a local build, check Wire, U8g2 and any code that changes the bus clock so the whole bus stays within the attached devices' limits. [I2C initialization](../src/main.cpp) · [ESP32-C3 I2C specification](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/i2c.html)

## Pico and ESP8266

```text
ESP32-C3                         Raspberry Pi Pico (RP2040)
GPIO4 SDA  <-------------------> GP18 / SDA / Wire1
GPIO5 SCL  --------------------> GP19 / SCL / Wire1
GND        --------------------- GND
                                 USB to computer for CDC, HID, or BOOTSEL

ESP32-C3                         NodeMCU ESP8266 (ESP-12E)
GPIO6 TX1  --------------------> GPIO12 / D6 / SoftwareSerial RX
GPIO7 RX1  <-------------------- GPIO13 / D7 / SoftwareSerial TX
GPIO10     --------------------> RST
GND        --------------------- GND
```

- The board-to-board UART uses **115200 baud, 8N1**. The ESP8266's USB-to-serial interface for flashing is separate from this SoftwareSerial link. [C3OS UART definitions](../src/system16/esp826.h) · [NodeMCU pin mapping](https://github.com/esp8266/Arduino/blob/master/variants/nodemcu/pins_arduino.h)
- Pico GP25 drives the onboard status LED on the standard Pico. The ESP32-C3 uses its own GPIO18/19 for native USB D−/D+. [Pico pinout](https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html) · [ESP32-C3 GPIO](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/gpio.html)
- The ESP8266 firmware uses **GPIO4/D2** for a Pico reset request. The physical **D2 → RUN** route is unverified. Leave it disconnected for initial setup and use the Pico's documented BOOTSEL or RUN controls.
- **GPIO6 is also assigned to the Keyboard Cat buzzer.** Leave the buzzer disconnected while using the ESP8266 UART. To use both, choose a free, suitable GPIO and adjust the buzzer definition. [Keyboard Cat source](../src/app/KeyboardCat/play_keyboard.cpp)
- IR Blaster sends coprocessor commands. A verified IR transmitter pin is unavailable in this three-board wiring. The host battery indicator is currently an uptime-based estimate. The base wiring has no battery sensing GPIO.

## First wiring check

1. Power the ESP32-C3 with the OLED and buttons first. Use the serial console to distinguish a boot failure from a blank OLED.
2. Select **RCPM** from the boot menu and run `i2c scan`. Check the addresses of installed devices. If results vary, check pull-ups, wiring length, and bus speed.
3. With power off, add each companion board one at a time. Use `ec status` in RCPM for the Pico. If the ESP8266 fails to respond, check that TX and RX cross between boards.
4. For a provisioned C3TPM, keep the original EEPROM. See [C3TPM provisioning and recovery](C3TPM-Boot.md) if the EEPROM is missing or its metadata is rejected.
