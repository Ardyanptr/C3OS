# Phone Link on C3OS

[Home](../README.md) · [Bluetooth setup](User-Guide.md#bluetooth-and-phone-link)

Phone Link uses ESP32-C3 BLE to display selected notifications, phone and battery information, and media controls. **C3Link** is the companion app for **Android 8.0 or later**. Pairing runs on the ESP32-C3 alone.

## Open and pair

1. Enable **Bluetooth** and turn off **Super Saver** in C3OS Settings. Open **Phone Link** from Settings or hold and release **ACTION** in the launcher.
2. Select **Pairing & guide** with **OK**. Pairing stays open for about 90 seconds.
3. Choose **C3OS-Link** in Android Bluetooth settings. When both screens show a code, compare them and confirm in Android and with **OK** on the OLED. **ACTION** rejects the comparison. If Android asks for a passkey, enter the one on the OLED.
4. Open C3Link, tap **Sambungkan** (Connect), grant the nearby devices permission if prompted, choose the paired **C3OS-Link** device, then use **Kirim toast uji** (Send test toast).
5. To switch phones, choose **Forget phone** and confirm with **OK** in C3OS. Remove the pairing in Android settings as well.

Use **UP/DOWN** to change the selection, **OK** to confirm, and **ACTION** to go back. A short ACTION press opens Shortcuts from the category grid and returns to the grid from an app list.

## Features and permissions

| OLED menu | Function |
| --- | --- |
| Pairing & guide | Start pairing, compare codes, and see BLE diagnostics |
| Notifications | View forwarded senders and message details when previews are permitted |
| Phone & battery | View the connected phone model and battery state |
| Now playing | Previous, Play/Pause, Next, or Stop, depending on the Android media session |
| Max notifications | Limit the in-memory list to 1 through 12 entries |
| Toast / Test toast | Toggle and test the local toast |
| Find phone | Request vibration when enabled in C3Link |
| Forget phone | Remove the pairing on C3OS |

Android notification access is broad and optional. In C3Link, select individual apps to forward. Preview settings control what content is sent. C3OS keeps notifications in RAM and clears them on disconnect. The Bluetooth pairing is saved for later use. Serial debug logs can contain pairing codes. Check them before sharing.

The Android service can keep a connection while the C3Link window is closed. Android can delay the service, and reconnecting may require opening C3Link after a restart or force stop. Disabling Bluetooth, using Super Saver, or entering deep sleep can disconnect BLE.

## Build the Android app

From a workspace containing `C3Link/`, run `python C3Link/build.py` on Windows. The script uses **JDK 17** (`JAVA_HOME`), **Android SDK Platform 35** and **Build Tools 35.0.0** (`ANDROID_HOME`), and signs the APK locally. Keep a private backup of the signing key in `.local` for future APK updates. Install C3OS firmware separately with [PlatformIO](Build.md).
