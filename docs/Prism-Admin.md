# Prism Engine administration and testing

This guide covers phases 1–6. Use a spare ESP32-C3 and trusted local packages. Build firmware and LittleFS for `esp32-c3-devkitc-02` using the C3OS partition layout. [Build guide](Build.md)

## Install and open a test container

1. Back up device files and settings. Uploading a filesystem image replaces the LittleFS partition.
2. From the C3OS project root, run `pio run` and `pio run -t buildfs`. Use `upload` for firmware and `uploadfs` for a test filesystem image. To keep an existing filesystem, copy only the required packages from `data/prism/import` to `/prism/import` using an available file transfer method.
3. Open **Dev → Prism Engine**. **UP/DOWN** selects, **OK** opens, and a short **ACTION** press goes back. A long ACTION press follows C3OS Process Manager behavior. The dashboard reports RAM and filesystem use for the whole device.
4. Open **Images → Scan packages** to refresh the local package count. Scanning only discovers packages. File Manager can also open packages under **Internal Flash**.
5. Select **Probe.prism**, review its ID, runtime, and permissions, then choose **Allow & install**, or **Cancel** to back out.
6. Go to **Images → test.probe → Create container → Start → Open**. **OK** saves the value to the volume. **ACTION** returns to the inspector. **Live logs** shows the newest eight entries with the latest first.

## Built-in packages and integration

Approve permissions and create a container for each test package. These four apps are provided alongside the three admin samples. There are six configuration slots. If all are occupied, remove an unneeded stopped test container before creating another.

| Package | Test |
| --- | --- |
| Counter | Adjust the value with UP/DOWN. OK saves and notifies the launcher. Check the value after Stop and Start. |
| SystemMonitor | Compare heap, LittleFS usage, and uptime against the dashboard. |
| SensorDashboard | Enable Pocket Detection. OK holds the display. Samples older than three seconds are treated as unavailable. |
| HTTPServer | Join Wi-Fi, start one instance, check Live logs, and open `http://<ESP32-IP>:8080/` from the local network. |

HTTP Server listens on active IPv4 interfaces without authentication or TLS. Use a trusted network. `GET /` returns uptime and free heap. Stop closes the listener. The server uses the existing network connection.

- From the category grid, press **ACTION → Tasks**. Use **OK** to inspect a Prism container, **ACTION** to stop the selected container, and hold **ACTION** to exit Task Manager.
- In an instance inspector, **Pin shortcut** or **Unpin shortcut** controls its entry in the launcher category **Pinned**. The setting survives restart. Opening the shortcut starts or resumes the instance and shows its GUI if available.
- Light sleep pauses active instances and wake resumes them. Manually paused instances stay paused. Deep sleep stops instances. Wi-Fi may need to reconnect on wake.
- `restart.policy` accepts `never` (default), `on-failure`, or `always`. Only `always` restarts after a normal `prism.exit()`. `max_retries` is at most three. `delay_ms` ranges from 250 to 60000 and is multiplied by the attempt number. After 60 seconds of runtime, the counter resets. Manual Stop cancels retries. Failed integrity or capacity checks at Start do not retry automatically.
- To test retry, copy Budget.prism with a new ID and put `"restart": {"policy":"on-failure","max_retries":3,"delay_ms":2000}` in the copy before installing. After three additional attempts, expect **Failed**. Repeat and press **Stop** while it is **Retrying**.

## Verify on the board before release

1. Record **Settings → Diagnostics** while idle, with several instances running, and after 50 Start/Stop cycles. Check free heap, largest block, minimum scheduler stack, longest step, and time since the latest tick. Expect residual VM allocations to return to zero after stopping.
2. Run several containers for 30 minutes. Switch apps and check notifications, Task Manager, and HTTP. Compare heap trends under the same load and check Serial for watchdog resets.
3. Pause one container manually. Test light sleep and wake while another instance runs. Test deep sleep, normal boot without autostart, and Safe Boot.
4. Record physical results. Host tests use simulated storage and scheduling and cannot measure real ESP32 heap fragmentation, radio load, OLED timing, or watchdog behavior.

## Acceptance scenarios

| Test | Expected result |
| --- | --- |
| Cancel installation | No new image appears |
| Install the same ID again | **Already installed** |
| Press UP/DOWN in Probe | Button label and logs update |
| Press OK in Probe, then Stop and Start | The saved value remains |
| Open Pulse.prism from File Manager | Install it, create and start `test.pulse`, then open it and watch its count increase |
| Pause and Resume Pulse | The count pauses and resumes |
| Run Budget.prism | `test.budget` becomes **Failed** with **Instruction limit** in Live logs. Probe keeps running. |
| Set **Settings → Active limit** to 1 | While one instance runs, the next Start reports **Resource limit**. Restore the old setting afterward. |
| Remove an image with a container | Removal is refused |
| Stop and remove a container | The volume stays until explicitly removed in **Volumes** |
| Restart the board and open Prism | Container configurations load as **Stopped** |
| Open **Settings → WASM feasibility** | Reports memory feasibility or interpreter availability without executing a module |

When reporting a problem, include the ID, firmware revision, free heap, and Live logs. If the inspector shows only **Failed**, scroll back through the logs to find the cause.

## Resource and runtime limits

- Six configuration slots. Start checks the active limit, free heap, other VM quotas, the largest contiguous block, and a 64 KiB reserve. Other C3OS applications can still encounter memory pressure.
- The scheduler uses a 16 KiB task. If a container directory exists, the launcher reads configuration to recover shortcuts. Instances start **Stopped**. Safe Boot disables Prism for the session.
- Each Lua instance executes text source in its own VM. Callbacks are `onStart`, `onTick`, `onDraw`, `onInput`, `onPause`, `onResume`, and `onStop`. Errors are logged and the VM is released. The base API is limited to `tostring` and `prism.log`.
- The display permission unlocks `prism.display.clear/text`. Input supplies UP/DOWN/OK. System info provides `prism.heap()`, `prism.disk()`, and `prism.uptime()`. Storage provides `prism.save(string)` and `prism.load()` for one value up to 256 bytes per volume. Sensor and notification permissions expose `prism.distance()` and `prism.notify(text)`. Lua has no direct access to sockets, OS files, or GPIO through these APIs.
- The native runtime recognizes `builtin.pulse` and `builtin.http` compiled into firmware. Native RAM reporting reflects stack allocations. WASM currently has a memory feasibility check only.
- Use trusted packages. The instruction limit applies to Lua execution. Parsing and host operations have separate costs. CRC32 detects transfer errors. SHA-256 checks local manifest and Lua entrypoint integrity. Publisher identity requires a separate trust decision.
- Packages have a flat layout with up to 16 files, 64 KiB per file, 96 KiB total, a 3 KiB manifest, and a 16 KiB script. Lists are capped at 32 entries. Binary `.prism` packages use PRSM v1 with one byte each for version and file count. Each file starts with one byte of name length, four bytes each for little-endian size and CRC32, then the ASCII name and contents.

## Host utilities

Run from the C3OS root with Python 3.

```sh
python tools/prism_pack.py data/prism/import/Probe.prism Probe.prism
python tools/prism_pack.py Probe.prism
python -B tools/test_prism_pack.py
python -B tools/test_prism_runtime.py
```

The packer refuses to overwrite an existing output. The device rechecks manifest compatibility and permissions during installation.

The runtime test needs GCC and G++ with C++17. It compiles the Lua source in `lib/lua/src` and uses simulated time, filesystem and scheduling. Each of four scripts goes through 50 starts and 10,000 ticks. Checks cover memory limits, Lua errors, retries, sleep and VM cleanup.
