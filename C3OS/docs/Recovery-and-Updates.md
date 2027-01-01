# Recovery, crashes, and updates

[Home](../README.md) · [Build and flash](Build.md) · [RCPM command reference](RCPM.md)

## Choose a recovery path

| Situation | First step |
| --- | --- |
| An app hangs but C3OS still responds | Note the app name. If ANR appears, use **Wait** or **Force** as appropriate. Use **Tasks** from the launcher to inspect processes. |
| **KERNEL PANIC** appears after restart | Press **OK** for details, **UP/DOWN** to scroll, and **OK** for actions. Hold **OK** on the first screen to jump to actions. **ACTION** can request the manual boot menu on the next restart. |
| Startup or the desktop fails, or LittleFS is unavailable | Use **RCPM / C3-DOS** from **BOOT TARGET**. Press **ACTION** to highlight it, then **OK**. Diagnose over Serial. |
| Need a basic check without a terminal | Select **Recovery**. **Quick Check** checks the mount and EEPROM ACK. **Test Buttons/Screen** checks the display and buttons. |
| Need a reduced startup | Use **Safe boot** on the crash screen, **SAFE MODE** in BIOS, or `boot --mode safe` in RCPM. |
| Pico needs new firmware | Use **RP2040 DFU** if I2C works, or use physical BOOTSEL on the Pico. |
| The host fails before any menu appears | Check Serial, power, and wiring. If needed, enter ESP32-C3 download mode and flash over USB. |

**Factory Reset** in OLED Recovery and **Format FS** on the crash screen can erase LittleFS after confirmation. **Clean Junk Files** targets specific cache entries. **Quick Check** is a basic diagnostic. Back up readable files before choosing an erase option.

Safe Boot skips Lua startup and Prism, and starts a smaller set of services. It still applies saved Settings, which can turn radios back on. Storage and C3TPM checks can also block it. If `LittleFS / update error` persists, use RCPM or OLED Recovery to diagnose. BIOS is an in-firmware diagnostic menu with an I2C scan, EEPROM and filesystem checks, safe boot, and reset options. [OLED recovery source](../src/system16/recovery/SystemRescue.cpp) · [BIOS source](../src/system16/BIOS.cpp)

## Diagnose through RCPM

Use the ESP32-C3 serial port at **115200 baud**, with LF, CR or CRLF line endings. The OLED shows status while the terminal displays command output.

```text
help
bootlog --limit 10
hwinfo -v
selftest --verbose
fs info
fs check
i2c scan
ec status
crash list
```

Run `exit` to return to the menu or `boot --mode safe` and enter `YES` when prompted. RCPM applies a read-only shell policy by default. Explicitly enabled writes are limited to `/recovery-data`. Its `backup` command copies eligible files to a directory on the **same volume**. Keep copies on a computer or separate storage to protect against flash failure. [RCPM syntax and scope](RCPM.md)

## What survives a crash

- The watchdog and CrashEngine can leave **compact metadata in RTC memory** when the reset type allows it. The next boot handles panic and watchdog reset reasons or a pending application report. With logging enabled and LittleFS writable, the recovery screen appends a summary to `/cfg/crash.log`. Invalid reports can be set aside. The crash handler consumes pending markers so the same report can be handled once.
- Files already saved usually remain available after an ordinary restart if the filesystem is healthy. Basic boot and recovery attempt to mount without automatic formatting. State Manager can remember the last menu and app indices. An app index cannot restore a form, document buffer, or other unsaved RAM state.
- SecurityKernel has backup support for a subset of configuration files. C3TPM has a separate provisioning backup and resume procedure. Backups stored only on the device share the risk of partition erase and flash failure.
- Lua packages use **staging, a journal and per-file backups**. If installation or a normal boot trial is interrupted, the next preboot attempts to restore the original package files. User files outside that transaction and script side effects fall outside the rollback boundary.

The **Core Dump** option in Crash Manager controls compact C3OS diagnostic records. It cannot restore all RAM. Back up important data before formatting, using `uploadfs`, or erasing flash. [CrashEngine](../src/app/CrashApp/CrashEngine.cpp) · [Crash handler](../src/system16/crash_handler.h) · [Updater](../src/system16/update.cpp)

## Choose the right update method

| What changed | Installation method | Storage impact |
| --- | --- | --- |
| Publisher-managed Lua scripts and release metadata | **System → Update** | Replaces the approved package files, including local edits to them. |
| Kernel, drivers, Browser, keyboard, and other C/C++ firmware | **PlatformIO upload** over ESP32-C3 USB | With the same layout, normal firmware upload leaves the filesystem image in place. |
| Unmanaged filesystem assets or a blank board | Transfer individual files, or use **uploadfs** for a new image. | Uploadfs replaces the entire LittleFS partition. |
| Pico or ESP8266 firmware | Pico UF2 through BOOTSEL/DFU, or PlatformIO upload to ESP8266 | Each board has its own target, port, and image. |

### Update from the OLED

1. Use ESP32-C3 firmware that supports the Publisher updater. LittleFS must mount and contain the initial local files, including `/cfg/update.json` and `/cfg/user_prefs.lua`. Save your work and make sure the saved Wi-Fi connection is usable.
2. Open **System → Update**. Press **OK** to restart into the updater, or **ACTION** to cancel. The updater runs before the desktop and uses Wi-Fi and network time for HTTPS.
3. Review the release and file list with **UP/DOWN**. Press **OK** for the summary, then **OK** again to install. Leave space for staging, backups, and the journal. Reinstalling the same version can repair modified managed files.
4. Keep power connected through installation. Follow the restart prompt and choose normal **C3OS** boot. The trial skips Fast Boot so it can test `init.lua`. Safe Boot defers the normal trial.
5. After init and the covered startup stages succeed, the updater removes the trial marker and cleans up backups. If the trial fails or resets while active, preboot attempts rollback on the next boot. If the journal or filesystem fails validation, use RCPM or Recovery and preserve `/.pub` for diagnosis.

### Publish a package from the workspace

Use **`Publis-Update.bat`** in the parent workspace when available, or the [Publisher CLI](Publisher.md#local-commands-from-c3os). Review the diff, test the candidate, and check GitHub Actions before promoting it to `main`. The Publisher generates the manifest. Install C/C++ and companion firmware using the [USB build and flash guide](Build.md).
