# C3OS Monorepo

[![Lua package checks](https://github.com/Ardyanptr/C3OS/actions/workflows/check-update.yml/badge.svg)](https://github.com/Ardyanptr/C3OS/actions/workflows/check-update.yml)

C3OS is an operating environment for an ESP32-C3 with a 128×64 OLED and four buttons. The host runs the launcher, native apps, and Lua services on Arduino and FreeRTOS. Two optional companion boards provide features over I²C and UART. C3Desk and C3Link extend the device interface over USB serial and Bluetooth LE.

## Components

| Path | Role |
| --- | --- |
| [`C3OS/`](C3OS/README.md) | ESP32-C3 firmware. `src/` contains the launcher, apps, and system services, and `data/` supplies the LittleFS image. |
| [`C3RP2040/`](C3RP2040/) | Raspberry Pi Pico firmware for C3EC, keyboard suggestions, USB HID, and the C3VM and CHIP-8 runtimes. |
| [`ESP8266C3/`](ESP8266C3/) | ESP-12E companion firmware for legacy UART services. |
| [`shared/`](shared/) | Protocol headers shared by the firmware projects. Build the boards from the same repository revision. |
| [`C3VM/`](C3VM/README.md) | RV32I guest programs, guest build tools, and host tests for the Pico VM and ESP32-C3 interface. |
| [`C3Link/`](C3Link/README.md) | Android companion for Phone Link over BLE. |
| [`C3OS/tools/`](C3OS/tools/) | C3Desk, C3Studio, C3Video, the Lua update publisher, and host test scripts. |
| [`.github/workflows/`](.github/workflows/) | GitHub Actions configuration for the Lua publisher and boot checks. |

See the [hardware and wiring guide](C3OS/docs/Hardware.md) for the buses and optional modules, and the [firmware architecture](C3OS/docs/Architecture.md) for the boot flow, task model, and storage layout.

## Build

Install Git and PlatformIO Core. The ESP32-C3 build uses Rust when its PlatformIO configuration enables `build_rust.py`. In that checkout, use Cargo with a Rust toolchain that supports edition 2024 and install the `riscv32imc-unknown-none-elf` target.

Run builds from the repository root.

```sh
pio run -d C3OS -e esp32-c3-devkitc-02
pio run -d C3OS -e esp32-c3-devkitc-02 -t buildfs
pio run -d C3RP2040 -e pico
```

The ESP32-C3 firmware and LittleFS images are separate outputs. For all board targets, first boot, and installation, see the [build guide](C3OS/docs/Build.md). The [C3Link build instructions](C3Link/README.md#build) cover JDK 17 and Android SDK requirements.

## Local checks and tools

```sh
python -B C3OS/tools/update_publisher.py --ci
python -B C3OS/tools/update_publisher.py --preview
python -B C3OS/tools/test_update_publisher.py
python -B C3OS/tools/test_c3desk.py
python -B C3VM/test.py
```

Use Python 3.10 or newer, Git, and GCC/G++ for these checks. The Windows launchers open [C3Desk](C3OS/C3Desk.md) from `C3OS/` and C3Studio, the C3Video LAN server, and the [update publisher](C3OS/docs/Publisher.md) from the root.

The LittleFS manifest is `/cfg/update.json`. The repository also serves a compatibility manifest at `data/cfg/update.json` for firmware that uses the original GitHub URL. Both paths use commit-pinned release content.
