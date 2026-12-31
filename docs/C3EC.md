# C3EC v1 for ESP32-C3 and Raspberry Pi Pico

The ESP32-C3 is the I2C host on GPIO4/GPIO5. The Pico uses Wire1 on GP18/GP19 at address `0x42`. Its USB port provides the CDC console and existing HID features. C3EC uses the existing bus and reports timeouts without resetting the ESP32-C3 or driving a new EN pin. [Wiring](Hardware.md#pico-and-esp8266)

## Installation

1. Keep `C3OS/`, `C3RP2040/`, and `shared/` in the same parent folder. Both projects include `shared/C3ECProtocol.h`. From that folder, run `pio run -d C3RP2040` and `pio run -d C3OS`.
2. Install the Pico UF2 through BOOTSEL. For C3OS, upload firmware with the `esp32-c3-devkitc-02` environment. Identify the correct port for each board. For an existing installation using the same layout, C3EC needs a firmware update only. [Build and flash](Build.md)
3. Open the Pico USB serial port at 115200 baud. End commands with Enter. Check status and then test MemFusion. Older Pico firmware can still handle legacy commands without enabling the cache.

## Pico USB console

| Command | Output |
| --- | --- |
| `status` | Last stage, heartbeat age, CPU clock, free heap, task count, active Prism instances, C3TPM status, and reset reason |
| `history` | Up to 32 recent events |
| `cache` | Capacity, bytes read and written, and invalid packets |
| `help` | Command list |

The console is read-only and reports boot stages and timeouts automatically. Its history survives an ESP32-C3 restart as long as the Pico stays powered. A Pico reset or power loss clears the SRAM history.

The host sends heartbeats from a separate task once per second. **TIMEOUT** means no valid heartbeat arrived for more than 3.5 seconds. A bus fault or loss of host power can produce the same result. A valid heartbeat establishes host task and bus liveness, while other apps may still be unresponsive. **SLOW BOOT** marks certain non-interactive stages that exceed 30 seconds. Three different host sessions within 60 seconds trigger the rapid-boots indicator. C3EC suppresses timeout reports when the latest heartbeat indicates light sleep or deep sleep and resumes checking when a new heartbeat arrives.

## Pico SRAM

| Range | Allocation |
| --- | --- |
| 0–64 KiB | MemFusion cache for one Lua source file |
| 64–96 KiB | Prism archive with six container banks, one engine bank, and one spare |
| 96–112 KiB | Internal supervisor history ring, read-only to the host |
| 112–128 KiB | Temporary transfer scratch space |

Select **EC 64K** in Settings to use the Pico cache. OFF, 32KB and 64KB are also available. The 32KB and 64KB legacy modes use ESP8266. EC 64K transfers a Lua text file of at most 65,536 bytes from LittleFS and reads it back in blocks. It compares SHA-256 with the local copy before running it. A connection failure, size limit, or hash mismatch falls back to LittleFS. This is temporary I2C storage. Native heap capacity remains on the ESP32-C3. Large transfers can take longer than a direct LittleFS read.

Prism holds its eight newest log entries on the ESP32-C3 and archives up to 128 additional lines per bank when the Pico is available. Scroll down in **Live logs**. Each bank saves at most one line per 100 ms, so bursts can skip entries. Leave PINs and secrets out of logs. CRC detects transfer errors. Device authentication is separate.

## Acceptance checks

- Boot with the Pico connected and check `history` and `status` after the Desktop stage.
- Boot without the Pico and test a local script with EC 64K selected. Reconnect the Pico and allow about five seconds for the next probe.
- Run a script, compare the result with OFF mode, and inspect the cache counters.
- Open Prism logs after more than eight events. Check OLED, buttons, and sensor services.
- Test light sleep, wake, and deep sleep and inspect the timeout reports.
- Run the benchmark twice, exercise HID in an empty editor, and test reset and DFU using the board's procedures.
- For host tests, compile `C3OS/tools/test_c3ec.cpp` and `C3OS/tools/test_c3ec_link.cpp` separately with G++ in C++17 mode. Add `-IC3OS/tools/c3ec_host -IC3RP2040/src -IC3OS/src` to the link test. Run both executables.

The host tests simulate the bus and clock. Verify I2C timing, watchdog behavior, signal quality, and USB enumeration on the actual boards.
