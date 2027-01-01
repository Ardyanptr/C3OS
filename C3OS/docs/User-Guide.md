# C3OS user guide

[Home](../README.md) · [Installation](Build.md) · [Recovery](Recovery-and-Updates.md)

## Launcher and four buttons

On **BOOT TARGET**, select **C3OS** with **OK**, or wait five seconds when automatic boot is enabled. Pressing a button stops the countdown. If login is enabled, enter your PIN on the lock screen first.

1. In the category grid, use **UP/DOWN** to move through the tiles in display order. Press **OK** to open a category.
2. In a category, use **UP/DOWN** to choose an app, **OK** to open it, and **ACTION** to return to the grid.
3. From the grid, tap **ACTION** for **Shortcuts**, which contains **Tasks**, **Lock Screen**, and **Pico DFU**.
4. In the launcher, hold and release **OK** for the power menu. Hold and release **ACTION** for **Phone Link**.
5. Inside an app, follow its on-screen controls. In many native apps, holding **ACTION** for more than a second returns focus to the launcher while the app waits in the background. Opening the app again can resume that task. CHIP-8, Online Player, and the keyboard have their own controls.

| Category | Examples |
| --- | --- |
| WiFi | WiFi Scan, WiFi Connect, Hotspot |
| Wireless | Radio diagnostics and IR Blaster |
| Games | Pong, Flappy Bird, CHIP-8, and game clients |
| Media | Browser (C3 Web), Online Story, Online Player |
| Tools | File Manager, Store Manager, Timer, Stopwatch, Ruler, Radar Maker, Keyboard Emu |
| Dev | Heap Monitor, Prism Engine, C3VM Lite, C3 Mind |
| System | Settings, Check Integrity, Update, Crash Manager, Troops |
| Pinned | Prism instances pinned from their inspector |

Use radio monitoring and diagnostic tools only on networks and devices you have permission to test.

## OLED keyboard

| Input | Result |
| --- | --- |
| **UP/DOWN** | Move left or right. Hold to repeat. |
| **ACTION + UP/DOWN** | Move between rows. Hold ACTION first. |
| **OK** | Select a character or tool. |
| **ACTION + OK** | Insert a space. |
| Tap **ACTION** | Delete one character. |
| Hold and release **OK** | Finish. Browser and password input also offer **DONE**. |
| **MODE** | Switch between lowercase, uppercase, and symbols such as `:`, `/`, and `?`. |

The standard editor can show Pico-powered suggestions and recent input. Local typing still works with the Pico disconnected. C3Desk and C3Link can send text to an open editor that accepts remote input. Confirm the final text on the OLED. Password mode masks characters and accepts only local button input. Browser address and search input stay out of keyboard history.

**Keyboard Emu** sends USB HID input from the **Pico** to a computer. Connect the Pico's USB port to the computer to use it.

## Wi-Fi

1. In **System → Settings**, enable **Wi-Fi**. Turn **Super Saver** off if the radio is unavailable.
2. To join a network with the four buttons, open **Media → Browser → Join Wi-Fi**. Enter the exact SSID, then the password. Leave the password blank for an open network. Hold and release **OK** after each entry.
3. **WiFi → WiFi Connect → Manual Setup / Auto Connect** can open a setup portal on a phone or computer when the saved connection is unavailable. **Network Status** shows the SSID, IP address, and RSSI. For serial setup, see [RCPM network commands](RCPM.md#c3net).

The ESP32-C3 uses 2.4 GHz Wi-Fi. Use an explicit `http://` prefix for a local server that serves HTTP. If Wi-Fi is connected but HTTPS fails after a cold boot, check internet access, DNS, and time synchronization.

## C3 Web browser

Select **Open URL or search**, type an address such as `example.org` or a search term, then hold and release **OK**. A domain without a scheme defaults to HTTPS. The default search uses DuckDuckGo Lite. **Search Google** is also available as a separate option. [DuckDuckGo Lite documentation](https://safe.duckduckgo.com/duckduckgo-help-pages/features/non-javascript)

Use **UP/DOWN** to scroll and **OK** to follow a line marked with `>`. **ACTION** opens the menu for **Back in history** and **Reload page**. Press **ACTION** again to return to the loaded page. During a request, **ACTION** cancels loading from the UI. C3 Web renders a limited amount of HTML and plain text. JavaScript-heavy pages can appear incomplete or empty. If a server rejects a request, the browser shows its HTTP status when available.

## Bluetooth and Phone Link

Phone Link uses **Bluetooth Low Energy** on the ESP32-C3 with **C3Link for Android 8.0 or later**.

1. Install a C3Link APK from a source you trust. Enable Bluetooth on Android and in C3OS Settings, and turn off **Super Saver**.
2. Open **Phone Link** from Settings, or hold and release **ACTION** in the launcher. Select **Pairing & guide**. Pairing stays open for about 90 seconds.
3. Choose **C3OS-Link** in Android Bluetooth settings. If both devices show a six-digit code, compare them, confirm on Android, and press **OK** on the OLED. If Android requests a passkey, enter the code shown on the OLED. Press **ACTION** to reject a mismatch.
4. Open C3Link, tap **Sambungkan** (Connect), grant the nearby devices permission if asked, and choose the paired C3OS-Link device. Use **Kirim toast uji** (Send test toast) to check the connection.
5. Android notification access is optional. Select which apps can forward notifications. Media commands depend on the player's Android media session. Phone Link can also show phone and battery information and request a short vibration if allowed.

To pair a different phone, use **Forget phone** on C3OS and remove the old pairing in Android Bluetooth settings. Turning Bluetooth off, enabling Super Saver, or entering deep sleep can disconnect BLE. [Phone Link reference](Phone-Link.md)

## Common apps and tools

- **File Manager**. Open **Tools → File Manager → Internal Flash** to browse LittleFS. **OK** opens a directory or a supported file, and **ACTION** goes back. The app can hand recognized packages and scripts to their matching runtimes.
- **Timer**. In **Tools → Timer**, use **UP/DOWN** to change the duration in ten-second steps, **OK** to start, and hold **OK** to exit.
- **Prism shortcuts**. Open the inspector for an instance in **Dev → Prism Engine** and select **Pin shortcut**. Open the shortcut from **Pinned** in the launcher. [Prism reference](Prism-Admin.md)
- **Online Player**. In **Media → Online Player → Server URL**, enter your LAN server address or a public HTTPS catalog host. [Host C3Video online](Online-Player.md)

## Online co-op in the C3OS block game

Choose **Games → Minecraft → Online Co-op** on both devices. Enter the same relay base URL and room key. **UP/DOWN** move, **OK** jumps, and holding **OK + ACTION** opens the exit prompt. Other players appear as outlined figures. The current mode shares player positions on the existing generated terrain. Block edits, inventories, mobs, and saved worlds are outside this mode's scope.

For a local test, set `C3COOP_ROOM_KEY` in the server process environment and run `python -B C3OS/tools/c3coop_server.py --bind 0.0.0.0` from the parent workspace. Enter the server's private LAN URL on both devices, for example `http://192.168.1.10:8766`. The local server defaults to loopback when `--bind` is omitted. Use a room key of 8–64 letters, digits, underscores, or hyphens. Share it only with the players you want to invite.

For internet play, deploy `C3OS/tools/c3coop_server.py` as a persistent WSGI application using the `create_app()` factory and an HTTPS endpoint. Set the same room key in the host's environment. Use one worker process so all players share the same in-memory room, and allow concurrent requests through threads. The relay supports up to eight players. GitHub Pages can serve the video catalog and a persistent application host is required for multiplayer.
- **C3Desk**. The Windows companion can show the OLED, accept input, use Serial, transfer files, and display diagnostics depending on firmware support. Disconnect it before using the same port from PlatformIO. [C3Desk guide](../C3Desk.md)
