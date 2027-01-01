# Host C3Video online

[Home](../README.md) · [Wi-Fi setup](User-Guide.md#wi-fi) · [Firmware build](Build.md)

Online Player can read a pre-encoded catalog from a public HTTPS host. FFmpeg runs once when you export the videos. During playback, the ESP32-C3 requests the catalog and reads the video one frame at a time. Your home computer can be off, and the ESP32-C3 can connect from another Wi-Fi network with internet access. The existing C3Video LAN server remains an option.

## Publish MP4 files from Windows

1. Open **`C3Video-Publisher.bat`** inside `C3OS/`. The GUI uses Python with Tkinter, FFmpeg, and Git on PATH. Sign in with Git Credential Manager if prompted. The account needs write access to `Ardyanptr/C3OS`.
2. Click **Pilih MP4 & Terbitkan** (Select MP4 and publish) and select one or more videos you want to share publicly. The GUI converts them into silent 128×64 C3Video streams, keeps the existing catalog entries, and pushes the streams and updated catalog to `gh-pages` in one commit.
3. When the GUI reports **Video sudah tayang**, reopen the catalog in Online Player. The firmware uses the C3OS GitHub Pages address by default. The GUI checks the public catalog and video files after pushing, which can take a few minutes.

Only the converted streams go into the repository. Selecting the same encoded clip again keeps a single catalog entry. If a concurrent push changes the catalog, the tool retries with the latest branch. The Git upload limit is 100 MiB per encoded clip. [GitHub file limits](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github)

## Export the catalog

From the parent workspace with Python and FFmpeg on PATH, export the generated demo or a folder of videos you are allowed to publish.

```sh
python -B C3OS/tools/c3video_export.py --demo-only --output C3Video-Demo
python -B C3OS/tools/c3video_export.py --folder C3Videos --output C3Video-Publish
```

Use a new output folder for each export. It contains `catalog.json`, `index.html`, and `v/*.c3v`. The exported streams are 128×64, monochrome, 10 FPS, and silent. The catalog is limited to 8 KiB for the ESP32-C3. Video files are named by their content, so unchanged clips keep the same URL.

For a local preview, run `python -m http.server 8765 --directory C3Video-Demo` and open `http://localhost:8765/index.html`.

## Update the C3OS GitHub Pages catalog

1. Put your publishable source clips in `C3Videos/` and run the export command above. Each export replaces the catalog, so include all clips you want to keep listed.
2. Open the [C3OS `gh-pages` branch](https://github.com/Ardyanptr/C3OS/tree/gh-pages). Choose **Add file → Upload files**.
3. Drag `catalog.json`, `index.html`, and the entire `v` folder from the export into the upload area. The files must land in the branch root with each clip under `v/`. Keep the existing `.nojekyll` file. Commit directly to `gh-pages`.
4. Once Pages redeploys, check the [live catalog](https://ardyanptr.github.io/C3OS/catalog.json) and reopen the catalog in Online Player. The device can keep its existing server URL. By default the exporter includes the generated **OLED test** alongside your clips.

The browser upload limit is 25 MiB per file. Use clips you have permission to make public. [GitHub file upload guide](https://docs.github.com/en/repositories/working-with-files/managing-files/adding-a-file-to-a-repository)

## Put the files on a public HTTPS host

Use static object storage that serves the exported files over HTTPS. Cloudflare R2 with a custom domain is one example. The rate-limited `r2.dev` URL is for development testing. [Cloudflare R2 public buckets](https://developers.cloudflare.com/r2/buckets/public-buckets/)

1. Put `v/*.c3v` in the host's `v/` path, and put `catalog.json` and `index.html` at the root. Upload the video objects first and replace the catalog last. Keep old video objects until clients no longer use the old catalog.
2. Serve the catalog with `Content-Type: application/json` and `Cache-Control: no-cache`. Serve video assets as `application/octet-stream`. Use the final HTTPS URL directly, with no login page or redirect. The catalog and clips in this setup are public by URL. Only upload media you intend to share.
3. Open `https://media.example.com/catalog.json` and `https://media.example.com/index.html` using your real host. Select a video and check the browser preview. Some object stores require the explicit `/index.html` path.

## Connect C3OS

1. Flash the Online Player firmware that supports **Server URL**. For updates to the host address after that, use the on-device setting.
2. Join Wi-Fi and open **Media → Online Player**. It defaults to `https://ardyanptr.github.io/C3OS`. If you use another host, open **Server URL**, enter its base address and hold and release **OK** to save. For a LAN server, include its `http://` scheme and port.
3. Online Player opens the catalog automatically with the ESP32-C3 decoder when Wi-Fi is connected. Use **UP/DOWN** to select a clip and **OK** to play or pause. Press **ACTION** to go back to the decoder and server menu. From there you can choose **RP2040 decoder** if a compatible Pico is connected.
4. Test from a phone hotspot or another network to confirm that the device reaches the host without your home Wi-Fi. HTTPS uses the device clock and the SDK CA bundle. If the player reports **Clock sync failed**, check internet access and whether SNTP is reachable on that network.
