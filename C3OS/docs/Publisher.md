# C3OS Publisher

Run [`Publis-Update.bat`](../../Publis-Update.bat) from the monorepo root. Use Python 3.10 or newer, Git, and GCC on PATH. USB uploads also require PlatformIO. Publishing requires Git push access to `Ardyanptr/C3OS` and permission to write workflows when first installing the Publisher tooling.

## Desktop interface

Open `Publis-Update.bat` on Windows. The desktop GUI uses Tkinter. If Tkinter is unavailable, run `Publis-Update.bat --cli`. The numeric choices below refer to the terminal interface. The tool keeps its Indonesian labels and confirmation phrases.

- **Periksa paket** checks the package and simulates boot without pushing. **Lihat diff lengkap** displays additions in green and deletions in red. **Salin log** copies the log.
- Enter a title of at most 60 bytes and click **Buat kandidat**. Review the log and type `KIRIM` in the confirmation field to push the candidate branch. Use **Buka GitHub** to inspect checks and the final diff. Once CI passes, enter the displayed `RILIS` phrase with the version to update `main`. **Batal** at that stage leaves the candidate branch available on GitHub.
- **Lanjutkan kandidat** asks permission to push a saved candidate again and check CI. Make sure Git authentication works first.
- For USB upload, tick ESP32-C3, ESP8266, Pico, or any combination. Hold Pico BOOTSEL while connecting USB until `RPI-RP2` appears. Leave COM fields blank for auto-detection. If both ESP boards use similar adapters, specify their ports individually, such as 5 and 7. **Upload yang dicentang** immediately builds and uploads the selection, with log output in the Publisher. A failed stage stops the sequence. This GUI path skips the CLI's snapshot and review steps.

## Release workflow

1. Make changes in `C3OS/data`. The Publisher writes `cfg/update.json`. Start with `main` matching `origin/main` and an empty staging area. Local uncommitted changes can be included when they are in the managed scope.
2. Choose **1** for a summary or **2** for a full diff. A, M, and D mean added, modified, and deleted. `+` and `-` count lines. An exclamation mark identifies a boot-critical file. Moves count as a deletion and addition. Git normalizes CRLF before hashing, and binary files have no line counts.
3. Choose **3** for boot simulation, review, and a release title. `KIRIM` pushes two commits to `publish/<id>`. The first contains the Lua snapshot, version metadata, admin tools, and the payload copies for the legacy channel. The second contains both manifests. Review the workflow, scripts, tests, and documentation in the full diff.
4. GitHub Actions checks pushes and pull requests with read-only repository permissions. Publisher checks the run for the expected workflow, branch and SHA. Set `GH_TOKEN` locally with Actions read permission if needed for private repository access or rate limits. If checks fail, fix the source and create another candidate. If waiting times out, choose **4** to resume from `refs/c3os/pending-publish`.
5. Review the final GitHub diff and test on a spare board. Enter the exact displayed `RILIS` phrase after checks pass. Publisher pushes a fast-forward update to `main` and retains the candidate for audit. If `main` changed, synchronize and repeat. GitHub branch protection still applies.

## Package scope and validation

The device reads `data/cfg/update.json`. Managed content is `init.lua`, `security/troops.lua`, and Lua in `lib/`, `commands/`, and `systemd/`. The manifest lists all managed files so older devices receive required dependencies. The patch version advances by one. The first baseline is the last commit that changed the old manifest. Later comparisons use the commit pinned by the manifest. Package URLs and release metadata reference the same commit. Size and SHA-256 are computed from Git bytes.

The limit is 256 KiB per file, with a 4096-byte ArduinoJson document budget estimate. Unmanaged changes are reported separately. Removing a managed file blocks publication because the updater currently supports additions and replacements. User preferences are a simulation input.

The simulator checks all managed Lua syntax and runs `init.lua` against stub APIs with the bundled Lua library. The harness omits OS, IO, debug and package modules. It limits Lua allocations to 1 MiB, execution to one million instructions, virtual delays to 30 seconds, and process time to six seconds. A missing dependency, failed module contract, or startup warning blocks release. Run tests from a checkout you trust.

The simulator covers host-side package and startup behavior. Verify free LittleFS space, configuration, firmware version, and stable power on a test board. Upgrade older firmware over USB before depending on HTTPS verification and journal rollback. Hashes verify files against the manifest. The manifest depends on a trusted repository and TLS. Direct changes to `main` can bypass the local review process.

## Update from the ESP32-C3 OLED

Install compatible updater firmware over USB first. Keep the existing LittleFS with `/cfg/update.json` and `/cfg/user_prefs.lua`. Use a filesystem image for a blank board only or when intentionally replacing the existing contents. Future device updates install Lua and release metadata over HTTPS. C++ changes still use USB.

1. Save a Wi-Fi connection, for example with **Browser → Join Wi-Fi** or a saved driver profile from **WiFi Connect**. Save your work and open **System → Update**. [Wi-Fi setup](User-Guide.md#wi-fi)
2. Press **OK** to restart into update mode or **ACTION** to cancel. The updater runs before the desktop, Lua, Prism and application services. It uses the RTOS, watchdog, display, LittleFS, Wi-Fi and network time.
3. C3 allows up to 20 seconds for Wi-Fi and up to 15 seconds for network time. If **Belum ada Publisher** appears, check that the release reached `main`. Older manifests can provide the current local version number.
4. Use **UP/DOWN** to review the release and changed files. Press **OK** to view counts and package size, then **OK** again to install. **ACTION** can cancel before installation, with a delay during some network operations. Reapplying the same version can repair managed changes, including CRLF differences. Approved changes replace local edits to managed files.
5. Maintain power. Follow the restart prompt and choose normal C3OS boot. Trial boot skips Fast Boot and runs `init.lua`. Safe Boot defers the test.

C3 fetches [`data/cfg/update.json`](../../data/cfg/update.json) from `main`. At migration this file carries the last legacy release's manifest and pinned commit. New releases generate the compatibility manifest alongside [`C3OS/data/cfg/update.json`](../data/cfg/update.json) and put the corresponding payloads and version metadata in the pinned commit. The compatibility manifest uses root-level Git paths so existing firmware accepts its URLs. The LittleFS paths stay the same. TLS uses the ESP-IDF CA bundle. The device validates file sizes, SHA-256 and Lua syntax in `/.pub`. Leave LittleFS space for staging, the journal and its margin. A file that meets the size limit can still exceed the available Lua memory.

The local config is replaced last. The journal can recover package files after interrupted installation, failed init, or reset during a normal boot trial. Backups are removed after init and covered service startup reach the desktop or lock screen. Later faults and script side effects outside the package are outside rollback coverage. When the journal or LittleFS fails, enter RCPM or Recovery and preserve `/.pub`. The current updater ignores `pending_update.json` from older firmware.

After building with PlatformIO, run `python -B tools/test_update_device.py` with G++ on PATH. It uses the Publisher manifest and a simulated filesystem. Test HTTPS, buttons, boot, and recovery separately on a spare board. [User recovery guide](Recovery-and-Updates.md)

## Local companion boards through the CLI

Choose **5**, then **2** for ESP8266, **3** for RP2040, or **23** for both. Review the diff and build results before typing `USB`. Follow the connection steps shown by the tool. ESP8266 uses PlatformIO and the Pico uses `firmware.uf2` and BOOTSEL. Companion firmware stays local. The first diff uses the parent repository's HEAD. Later runs compare against local snapshots at `refs/c3os/usb/<project>`, updated after every selected upload succeeds. The diff includes source, libraries, headers, PlatformIO config and `shared/`. Image verification checks basic format, and upload invokes the PlatformIO build again.

## Local commands from C3OS

```sh
python -B tools/update_publisher.py --preview
python -B tools/update_publisher.py --diff
python -B tools/update_publisher.py --ci
python -B tools/test_update_publisher.py
```

Preview and diff use a temporary Git index. CI reads HEAD. Publisher tests use a temporary repository and local remote with simulated CI results.
