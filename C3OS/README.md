# C3OS

[![C3OS Update Checks](https://github.com/Ardyanptr/C3OS/actions/workflows/check-update.yml/badge.svg?branch=main)](https://github.com/Ardyanptr/C3OS/actions/workflows/check-update.yml)
[![Latest Commit On Main](https://img.shields.io/github/last-commit/Ardyanptr/C3OS/main?style=flat-square&logo=github)](https://github.com/Ardyanptr/C3OS/commits/main/)
[![ESP32-C3](https://img.shields.io/badge/host-ESP32--C3-E7352C?style=flat-square&logo=espressif&logoColor=white)](docs/Hardware.md)
[![PlatformIO](https://img.shields.io/badge/build-PlatformIO-F5822A?style=flat-square&logo=platformio&logoColor=white)](docs/Build.md)

C3OS is an operating environment for microcontrollers. Its launcher, apps, and recovery tools run on a 128×64 OLED with four buttons. The **ESP32-C3** runs the main firmware on Arduino and FreeRTOS. The **Raspberry Pi Pico (RP2040)** and **ESP8266** run separate companion firmware for features that use those boards.

## Start here

1. [Choose your boards and wire the OLED, buttons, and modules](docs/Hardware.md).
2. [Build and flash the firmware and prepare LittleFS for the first boot](docs/Build.md).
3. Power on and select **C3OS** with **OK**, or wait for the countdown. In the launcher, **UP/DOWN** moves the selection, **OK** opens a category or app, and **ACTION** returns to the category grid.
4. [Learn the keyboard, Wi-Fi, Browser, and Bluetooth controls](docs/User-Guide.md).

## Everyday features

| To do this | Open |
| --- | --- |
| Change display, power, or radio settings | **System → Settings** |
| Browse files or start a timer | **Tools → File Manager**, **Stopwatch**, or **Timer** |
| Join Wi-Fi and browse the web | **WiFi → WiFi Connect**, or **Media → Browser → Join Wi-Fi**. Browser accepts URLs and search terms. |
| Pair an Android phone over BLE | Hold and release **ACTION** in the launcher, then open **Pairing & guide** in Phone Link. |
| Inspect running apps | From the category grid, press **ACTION → Tasks**. |
| Play a game or try a runtime | **Games** for games, **Dev → C3VM Lite** for the Pico VM, or **Dev → Prism Engine** for containers. |
| Install an updated Lua package | **System → Update**. Firmware changes are installed over USB. |

## Documentation

| Guide | Covers |
| --- | --- |
| [User guide](docs/User-Guide.md) | Launcher, keyboard, Wi-Fi, Browser, Bluetooth, and common apps |
| [Hardware and wiring](docs/Hardware.md) | ESP32-C3, Pico, ESP8266, OLED, buttons, EEPROM, sensor, and power |
| [Build and flash](docs/Build.md) | Prerequisites, PlatformIO targets, first boot, LittleFS, and Serial |
| [Architecture and memory](docs/Architecture.md) | Boot flow, kernel, tasks, storage, MemFusion, security, strengths, and limitations |
| [Recovery and updates](docs/Recovery-and-Updates.md) | Crashes, Safe Boot, RCPM, Lua package rollback, and USB firmware updates |
| Component references | [C3EC](docs/C3EC.md), [C3TPM](docs/C3TPM-Boot.md), [RCPM](docs/RCPM.md), [Prism](docs/Prism-Admin.md), [Phone Link](docs/Phone-Link.md), [C3Desk](C3Desk.md), [Publisher](docs/Publisher.md) |

The **C3OS update checks** badge reports Lua package checks and a simulated boot in GitHub Actions. Hardware bring-up and firmware builds are covered in the [build guide](docs/Build.md).
