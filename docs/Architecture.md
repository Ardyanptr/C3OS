# C3OS architecture, memory, and security

[Home](../README.md) · [Recovery and updates](Recovery-and-Updates.md)

## Boot flow

```mermaid
flowchart TD
    A["ESP32-C3 reset"] --> B["Serial, I2C, EEPROM, OLED, watchdog"]
    B --> C["Check LittleFS and the update journal"]
    C --> D["C3EC, C3TPM session, crash handling, SecurityKernel"]
    D --> E["BOOT TARGET"]
    E --> F["C3OS"]
    E --> G["OLED Recovery"]
    E --> H["RCPM over Serial"]
    E --> I["RP2040 DFU"]
    H --> F
    F --> J["Normal, Fast Boot, or Safe Boot"]
    J --> K["Category launcher or lock screen"]
```

1. [`setup()`](../src/main.cpp) opens Serial at 115200, initializes the bus and display, and registers the main task with the watchdog. The updater checks for interrupted transactions before the desktop starts. A failed LittleFS mount does not trigger automatic formatting.
2. C3EC reports boot stages and heartbeat if the Pico is present. C3TPM checks its provisioning record. Pending crash reports are handled before SecurityKernel initializes and reads the stored integrity state.
3. **BOOT TARGET** offers C3OS, Recovery, RP2040 DFU, and RCPM. With storage ready, the automatic countdown is normally five seconds. Storage or recovery conditions can require manual selection.
4. [Normal boot](../src/system16/boot/boot.cpp) probes the hardware, loads configuration and Settings, prepares services and the companion UART according to configuration, then runs `/init.lua` when present. Init checks startup modules and loads preferences, UI helpers, and the startup hook. Boot starts registered services before opening the launcher or lock screen.
5. **Fast Boot** uses a shorter path with selected services and skips `/init.lua`. An update trial forces a full normal boot. **Safe Boot** skips Lua init and disables Prism for the session. It keeps a limited set of services and still needs storage accepted by the boot menu.
6. The OLED shows up to ten initial boot log lines, then the C3 logo and stage-based progress. Serial keeps the full stage log. Prompts asking for a decision can show their own instructions. Progress may pause while a device or I/O operation is pending.

## Kernel, processes, and storage

| Layer | Responsibility |
| --- | --- |
| Arduino, ESP-IDF, and FreeRTOS | Scheduling, tasks, drivers, mutexes, radio stacks, timers, resets, and watchdog |
| Process Manager | Launches firmware-registered native apps, tracks tasks, switches foreground ownership, and checks memory before launch |
| Service registry | Starts configured background tasks such as Wi-Fi, timer, monitoring, and pocket detection |
| UI and I/O | Handles launcher focus and buttons. OLED updates use the I2C mutex and send changed display tiles. Pico and modules share the physical bus. |
| LittleFS, NVS, and EEPROM | LittleFS holds files and configuration. NVS holds records such as keyboard preferences, radio credentials, and anchors. AT24C256 holds settings and external records according to the provisioning layout. |
| Lua and Prism | Lua runs init and scripts. Prism provides a permission-limited Lua VM, supported native runtimes, and execution and resource limits. |
| Companion firmware | Pico provides C3EC, temporary cache and archives, HID, and VM features. ESP8266 handles legacy UART commands. |

Native apps run as tasks in a shared address space. The C3EC history ring on the Pico survives an **ESP32-C3-only restart** while the Pico remains powered. The history is lost on Pico reset or power loss because it lives in SRAM. [Process Manager source](../src/component/process_manager.cpp) · [Service registry](../src/component/service.cpp) · [C3EC](C3EC.md) · [Prism](Prism-Admin.md)

## How C3OS reduces memory failures and hangs

- Process Manager checks both **free internal heap** and the **largest contiguous allocation** before starting a native app. Current app descriptors require **20 KiB** of free heap and app tasks request an **8 KiB** stack. A fragmented heap can have enough free bytes without a large enough block for the stack.
- When memory is tight, Process Manager asks a cooperative background app in the *parked* state to release its resources. If that still leaves too little memory, the new launch is refused. Apps decide how and when to save work.
- App heartbeats and stack low-water marks aid diagnosis. When ANR checks are active, the UI can offer **Wait** or **Force** for an unresponsive app. Forcing a task to close can discard unsaved work in RAM. The watchdog handles hangs in the tasks it monitors.
- Prism limits active instances, Lua memory allocation, and instruction execution. It releases the VM on stop or failure. Browser limits body size, lines, and links. Phone Link has bounded notification buffers.
- **MemFusion** stages Lua source. **EC 64K** uses Pico memory for source files up to 64 KiB and checks the transfer against the LittleFS copy. The Lua loader can fall back to LittleFS when the cache is unavailable or the transfer differs. Legacy **32KB/64KB** modes use ESP8266. These caches provide temporary I/O storage. Native allocations still use ESP32-C3 heap. [Lua loader](../src/system16/lua_l/lua_l.cpp) · [Pico memory layout](C3EC.md#pico-sram)

For diagnosis, compare idle and post-close readings in **Dev → Prism Engine → Settings → Diagnostics**, **Dev → Heap Monitor**, or RCPM's `mem info -v`. The tools show different measurements, including free heap, largest block, minimum free heap, and task stack use.

## Security and trust boundaries

| Feature | Scope |
| --- | --- |
| Lock screen and PIN | Controls local UI access when enabled. RCPM is a physical serial administration path with no additional login. |
| SecurityKernel | Checks filesystem accessibility and settings. Backup support covers a limited set of configuration files. |
| Troops | Checks managed files against the manifest and reports differences. The check depends on the trustworthiness of the manifest. |
| C3TPM Development Edition | Uses a software key and authenticated records. NVS holds the anchor and the EEPROM holds provisioned records. Missing EEPROM or invalid metadata can stop a provisioned boot. |
| Lua package updates | Certificate-verified HTTPS, commit-pinned files, sizes, SHA-256 hashes, and Lua syntax checks. Trust depends on the configured repository and CA roots. |
| Prism | Exposes a limited Lua API based on granted permissions and runtime budgets. Use trusted packages, particularly for native code. |
| Phone Link | BLE pairing with one phone at a time, Android permissions for forwarded data, and notification history held in RAM. |

C3TPM uses software protection in this edition. Secure Boot, flash encryption, measured boot and sealed storage are outside its current implementation. The Lua updater has no separate release signature. Physical access to the board, USB, flash, or EEPROM matters to the threat model. [SecurityKernel](../src/system16/security/SecurityKernel.cpp) · [Troops](../src/system16/security/Troops.cpp) · [C3TPM](C3TPM-Boot.md) · [Publisher](Publisher.md)

## Strengths and limitations

| Strength | Limitation |
| --- | --- |
| The launcher, local apps, keyboard, and recovery menu work on the OLED with four buttons. | A small monochrome screen and sequential input make long URLs and dense pages harder to use. |
| Companion boards add HID, diagnostics, VM execution, and temporary storage. | Features depend on compatible firmware and wiring. I2C faults can affect multiple peripherals on the shared bus. |
| Launch checks, cooperative cleanup, and the watchdog help manage resource pressure. | Native tasks share RAM. Allocation and fragmentation problems remain possible, and native faults can reset the host. |
| RCPM, crash records, and Lua rollback help recover when the desktop fails. | Rollback covers recorded package files. Unsaved RAM state and physical flash damage require separate handling and backups. |
| Lua updates can change commands and startup scripts without replacing the application image. | The partition table has one factory app slot. C/C++ changes use USB, and the text browser cannot render JavaScript-dependent content. |
