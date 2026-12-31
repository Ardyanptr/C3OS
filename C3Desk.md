# C3Desk

C3Desk is the Windows companion for the ESP32-C3 running C3OS. Use it from a trusted PC. In the launcher, the USB display and LittleFS read/write interfaces have no extra authentication. Serial logs can contain personal data.

## Getting started

1. From the C3OS folder, build and upload the ESP32-C3 firmware with PlatformIO. Use the firmware **Upload** target. For CHIP-8 rendering measurements, also install current C3RP2040 firmware on the Pico. C3Desk itself does not require rewriting ESP8266 firmware or LittleFS. [Build and flash](docs/Build.md)
2. Close other serial monitors. Run `C3Desk.bat`, choose the ESP32-C3 COM port, and select **Hubungkan** (Connect). Wait until normal boot reaches the launcher.
3. Disconnect C3Desk before the next firmware upload.

C3Desk uses Python 3 with Tk and pyserial. It can also look for pyserial in the local PlatformIO environment. If the module is missing, run `python -m pip install pyserial`.

## USB connection

An open port means Windows accepted the connection. Wait for the C3OS-connected status before using the OLED or file browser. C3Desk retries its handshake during boot and reloads folders after interrupted responses. It displays an empty directory only after the firmware finishes listing it.

- **E_HELLO** means it did not receive a recognized reply. Check the port and confirm that C3OS reached the launcher. If necessary, disconnect, reconnect the cable, and try again after boot.
- **E_LS** means a LittleFS listing did not finish. **E_DATA** means OLED or statistics updates stalled. C3Desk tries to recover the connection automatically.
- In boot-time RCPM, use Serial Monitor for commands like `ver` and `fs info`. Return to normal boot to use OLED mirroring and the file browser.

## Features

- **OLED** reads the last frame committed through `sendBuffer` or `sendChangedBuffer` about six times per second. Use the arrow keys for Up and Down, Enter for OK, or Esc for ACTION. Hold an on-screen button with the mouse to send a long press. ACTION can shut down the device while the power menu is open. Remote buttons work in the launcher, power menu, and shortcuts. Some apps with independent button loops, plus login, recovery, and boot screens, still require physical controls.
- **LittleFS** lists names, types, and sizes. Double-click a directory to open it. **Upload file** sends a file to the open folder under an unused name. Hidden paths and `/init.lua` are protected. Uploading a file only transfers it. The protocol uses 144-byte blocks, a size and CRC32 check, and a final rename from `/.c3desk-upload.part`. Partial acknowledgments resume at the confirmed byte. Serial logs `[PUT]` error codes, paths and sizes. You can cancel before verification starts. If the connection drops during verification, refresh the directory to check the result.
- **RCPM** runs commands in C3OS after normal boot. Use `help` for the active session's command list. Try `ver`, `hwinfo`, `mem info`, `fs info`, `dir`, `cd /`, or `pwd`. `exit` resets the session. For boot mode changes, filesystem unmounting or service changes, use RCPM from the boot menu. File upload and desktop RCPM require Desk protocol v2. [Boot RCPM reference](docs/RCPM.md)
- **Serial Monitor** shows logs and sends a line when you press Enter. Try `help`. Firmware can forward unknown commands to ESP8266.
- **Antarboard** (Inter-board) shows totals since boot and per-second changes while its tab is visible. The 60-second graph divides the change in TX by actual time between samples. Requests per second is a TX estimate including background messages. RX is displayed separately, so replies do not count as new requests. Gaps longer than three seconds break the line. Resetting the counters clears the history. Counters cover UART through `sendCommand` and received lines in `esp8266CommunicationTask`, as well as successful C3EC I2C transactions. Other Serial1 and Wire calls are only partly represented.

## Task Manager

Open the Task Manager tab after C3OS connects. The active tab updates about once per second and keeps 45 samples. A dash indicates unavailable data. If **E_TASKS** appears, check your ESP32-C3 firmware version.

- **ESP32-C3 CPU** estimates usage from the fraction of FreeRTOS tick samples outside the idle task. Each task's share is proportional to its samples. Short-lived tasks may be missed. Interrupt time is not measured independently.
- **C3 heap** shows heap use and capacity, with temperature from the chip sensor.
- **Pico GPU** shows CHIP-8 OLED raster and transfer time, including I2C wait. Its update rate counts pixel writes, including partial updates. Older Pico firmware can show C3EC status only.
- **ESP8266** shows UART activity, free heap, and uptime. Requests alternate when the launcher is active and UART receives data. Samples older than 15 seconds expire. The ESP8266 firmware needs `avr32:get-heap` and `avr32:get-uptime`.

Click a column header to sort. Double-click a row for **Properties**. **A** denotes a C3OS app, **T** a FreeRTOS task, and **P** a Prism instance. App uptime starts at launch, while task duration starts at first observation. The list shows up to 48 OS tasks and six Prism instances. For A and T, memory is peak stack use in bytes. The view cannot assign shared heap to individual native tasks. Prism shows runtime allocation and the fraction of time spent in scheduler steps, already included in the Prism task. Location is the firmware function, task name, Prism image path, or LittleFS ROM/script path where available.

**End Task** is available for native C3OS apps, active Prism instances, registered noncritical services, queue workers, benchmark workers, and ESP8266 communication workers. Select a row, inspect Properties, and confirm. Firmware checks the ID, start time, and shutdown method. Select the updated row if the task changed. Workers have their own IDs even when their displayed names match.

- **End Task** requests cooperative exit. Workers finish active work first. Stopping a benchmark worker cancels its result. Stopped services may stay offline until restart, including companion communication and monitoring.
- **Force End Task** uses launcher process control for older apps without a cooperative exit path. Unsaved changes can be lost and resources can remain locked. Restart the device if needed.
- Internal FreeRTOS, USB, launcher, Prism scheduler, and critical services cannot be ended through this menu. Use a **P** row to stop a Prism instance. Properties shows when a task has no supported stop method.

End Task needs matching ESP32-C3 firmware and C3Desk software. It does not require new companion firmware or a filesystem image.

## Local verification

Run `python -B tools/test_c3desk.py` to test pixel conversion, the protocol, and the interface against simulated serial. On hardware, compare OLED selections with the PC view, open a known directory, send a ping in Serial Monitor, and check the inter-board counters.
