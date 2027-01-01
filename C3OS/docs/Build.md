# Build, flash, and first boot

[Monorepo](../../README.md) · [Firmware](../README.md) · [Wiring](Hardware.md) · [Recovery and updates](Recovery-and-Updates.md)

## Prerequisites

- **PlatformIO Core** with `pio` on your PATH, or a PlatformIO terminal in VS Code. Install Git and have an internet connection for the initial toolchain and library downloads.
- USB data cables. If the serial port is missing, check the driver for your board's USB bridge, such as CP210x or CH34x/CH91xx.
- A checkout of the full monorepo. The board projects consume headers from the root [`shared/`](../../shared/) directory, including `C3ECProtocol.h` and `C3Keys.h`.
- If `extra_scripts` enables `build_rust.py`, install Cargo with an edition 2024 toolchain and run `rustup target add riscv32imc-unknown-none-elf`. The hook builds `C3OS/c3rust` in the PlatformIO environment's build directory.

```text
workspace/
├── C3OS/
│   ├── platformio.ini
│   ├── c3partition.csv
│   ├── src/
│   └── data/
├── C3RP2040/
│   └── platformio.ini
├── ESP8266C3/
│   └── platformio.ini
└── shared/
```

| Folder | Environment | Toolchain and outputs |
| --- | --- | --- |
| `C3OS/` | `esp32-c3-devkitc-02` | Arduino ESP32 on `espressif32@7.0.1`, C++17. Separate firmware and LittleFS images. |
| `C3RP2040/` | `pico` | Raspberry Pi platform from the Git URL in the project config, Arduino-Pico by Earle Philhower. Produces `firmware.uf2`. |
| `ESP8266C3/` | `esp12e` | Platform espressif8266 and Arduino. Produces `firmware.bin` for ESP-12E. |

Run these commands from the **repository root**. Inside `C3OS/`, omit `-d C3OS` for ESP32-C3 commands.

```sh
pio --version
pio device list
pio run -d C3OS -e esp32-c3-devkitc-02
pio run -d C3OS -e esp32-c3-devkitc-02 -t buildfs
pio run -d C3RP2040 -e pico
pio run -d ESP8266C3 -e esp12e
```

The `buildfs` target creates a LittleFS image from `C3OS/data/`. By default PlatformIO writes build output under each project's `.pio/build/<environment>/` directory. For a shorter writable path on Windows, set `PLATFORMIO_BUILD_DIR` and `PLATFORMIO_BUILD_CACHE_DIR` in the local shell. [PlatformIO build directory](https://docs.piolabs.com/reference/platformio-ini/platformio/build-dir) · [PlatformIO build cache](https://docs.piolabs.com/reference/platformio-ini/platformio/build-cache-dir)

## Flash the ESP32-C3

1. Connect the ESP32-C3 and identify its port with `pio device list`. Close Serial Monitor and C3Desk before uploading. Replace `COM5` below with the actual port, such as `/dev/ttyUSB0` on Linux.
2. Upload firmware. If automatic reset fails on a DevKitC-02, hold the board's **BOOT** button, press **RESET**, then release **BOOT**. Leave the C3OS **OK** button released during reset. [DevKitC-02 guide](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32c3/hw-reference/esp32c3/user-guide-devkitc-02.html)
3. **For a blank board or an intentional reimage**, upload the filesystem to the same port. This replaces the entire LittleFS partition, including user files and settings stored there. For a board in use, back up files first. Use firmware upload by itself when keeping the same layout and preserving existing filesystem data. [PlatformIO filesystem uploads](https://docs.platformio.org/page/platforms/espressif32.html)

```sh
pio run -d C3OS -e esp32-c3-devkitc-02 -t upload --upload-port COM5
pio run -d C3OS -e esp32-c3-devkitc-02 -t uploadfs --upload-port COM5
```

Keep the layout in [`c3partition.csv`](../c3partition.csv). The 4 MB flash layout allocates **3 MiB** to the factory application and **960 KiB** to the filesystem. The partition label is `spiffs` and the firmware mounts it as **LittleFS**. The initial image includes `init.lua`, configuration, Lua commands, and assets. Avoid full flash erase during routine updates. A full erase clears NVS, including saved credentials and the C3TPM anchor when provisioned.

## Flash the companion boards

**Pico (RP2040).** Build the `pico` environment. Hold **BOOTSEL** while connecting USB, then release it when the `RPI-RP2` drive appears. Copy `C3RP2040/.pio/build/pico/firmware.uf2` onto it. The Pico restarts after the copy. Use physical BOOTSEL for the first installation. C3OS **RP2040 DFU** requires working Pico firmware and an I2C connection. [Raspberry Pi Pico guide](https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html)

**ESP8266 (ESP-12E).** Connect the ESP8266 to USB and select its port. Replace `COM7` with that port.

```sh
pio run -d ESP8266C3 -e esp12e -t upload --upload-port COM7
```

On Windows, [`Upload-Semua.bat`](../../Upload-Semua.bat) in the repository root builds and uploads selected boards. [`Publis-Update.bat`](../../Publis-Update.bat) provides USB upload and a separate Lua package publishing workflow. Follow the ESP32-C3 filesystem steps above for initial LittleFS setup. [Publisher guide](Publisher.md)

## First power-on

1. Check the [wiring](Hardware.md), power the ESP32-C3, and open a serial monitor at **115200 baud** if needed.
2. On a new development unit, let the initial **Not provisioned** or EEPROM warning time out to continue development boot. Provisioning requires the owner's configured PIN and a backup. Keep the original EEPROM connected on a provisioned unit.
3. Select **C3OS** in **BOOT TARGET**, or let the countdown finish. Normal boot shows a short console, logo and progress, then opens the launcher or lock screen.
4. Test **UP/DOWN/OK/ACTION**. Use RCPM if LittleFS fails to mount or a companion board is missing.

```sh
pio device monitor --port COM5 --baud 115200
```

The current ESP32-C3 configuration enables USB CDC at boot. On boards with **native USB** exposed, use the CDC port for logs and RCPM. A USB-to-UART bridge can enumerate as a separate port. To use a bridge-only DevKitC-02 for the C3OS console, build a local configuration that routes `Serial` to UART0 by adjusting `ARDUINO_USB_CDC_ON_BOOT`. The Pico USB port has its own C3EC console. [DevKitC-02 USB and UART reference](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32c3/hw-reference/esp32c3/user-guide-devkitc-02.html)

## Troubleshooting

| Symptom | Check first |
| --- | --- |
| Missing `shared/...h` | Parent workspace layout and matching source revisions |
| Port missing or `Failed to connect` | USB data cable, driver, correct port, open serial monitor, and download mode |
| Serial works, OLED is blank | OLED power, common ground, SDA/SCL, controller type, and I2C address |
| `LittleFS / update error` | Initial filesystem image, mount errors, or a broken update journal. Run `fs info` in RCPM before formatting. |
| Pico does not respond | Pico UF2, power, GP18/GP19, common ground, I2C address `0x42`, and bus speed |
| Reset while the radio starts or during boot | Power supply, reset reason on Serial, and whether GPIO2 was held during reset |
