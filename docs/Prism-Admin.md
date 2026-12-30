# Prism Engine • Uji admin ESP32-C3

Versi ini mencakup Phase 1–6. Gunakan papan uji dan paket lokal tepercaya.
Firmware dan LittleFS dibangun untuk environment `esp32-c3-devkitc-02` dengan
`c3partition.csv` dari proyek ini. Jangan gunakan layout partisi yang berbeda.

## Persiapan

1. Cadangkan konfigurasi dan file pengguna di perangkat. Upload filesystem
   mengganti isi partisi LittleFS, termasuk pengaturan yang hanya ada di papan.
2. Dari root proyek, jalankan `pio run` dan `pio run -t buildfs`.
   Untuk papan uji, target PlatformIO `upload` memasang firmware dan
   `uploadfs` memasang image filesystem. Firmware saja tidak memasang paket uji.
   Bila ingin mempertahankan filesystem lama dengan layout yang sama, salin hanya
   paket yang diperlukan dari `data/prism/import` ke `/prism/import` melalui sarana transfer
   file yang sudah tersedia pada perangkat.
3. Pilih **Prism Engine**. Gunakan UP/DOWN untuk memilih, OK untuk membuka,
   dan tekan singkat ACTION untuk kembali. Tahan ACTION mengikuti perilaku
   Process Manager C3OS. Dashboard menampilkan RAM dan filesystem seluruh perangkat.
4. Buka **Images → Scan packages**. Jumlah paket lokal diperbarui otomatis di
   dashboard. Memindai paket tidak memasang atau menjalankan kode.
   File Manager juga dapat membuka paket di Internal Flash.
5. Pilih **Probe.prism**, periksa ID, runtime, dan semua izin, lalu pilih
   **Allow & install**. Pilih **Cancel** untuk membatalkan.
6. Pilih **Images → test.probe → Create container → Start → Open**.
   Tekan OK untuk menyimpan nilai ke volume. ACTION kembali ke inspector.
   **Live logs** menampilkan delapan entri terbaru, dengan entri baru di atas.

## Aplikasi bawaan dan integrasi

Setujui izin dan buat container untuk setiap paket yang ingin diuji. Keempat
aplikasi tersedia bersama tiga paket admin sebelumnya. Hanya ada enam slot
konfigurasi. Hapus container uji yang sudah berhenti jika slot penuh.

| Paket | Cara uji |
|---|---|
| Counter | UP/DOWN mengubah nilai. OK menyimpan dan mengirim notifikasi ke launcher. Uji pemulihan setelah Stop/Start. |
| SystemMonitor | Bandingkan heap, penggunaan LittleFS, dan uptime dengan dashboard. |
| SensorDashboard | Aktifkan layanan Pocket Detection. OK menahan tampilan. Sampel lebih tua dari tiga detik dianggap tidak tersedia. |
| HTTPServer | Hubungkan Wi-Fi, mulai satu instance, cek Live logs, lalu buka `http://<IP-ESP32>:8080/` dari jaringan lokal. |

HTTP Server mendengarkan semua antarmuka IPv4 aktif, tanpa autentikasi atau
TLS. Gunakan jaringan tepercaya. GET / hanya menampilkan uptime dan heap bebas.
Stop menutup listener. Server tidak membuka access point sendiri.

- **Task Manager** dibuka dari launcher dengan menekan ACTION sekali,
  lalu memilih Tasks dengan OK di Shortcuts. OK membuka inspector container. ACTION
  menghentikan container terpilih. Tahan ACTION untuk keluar.
- **Shortcut** muncul di akhir launcher. Pin shortcut atau Unpin shortcut
  di inspector mengubah setelan per instance dan bertahan setelah restart.
  Memilih shortcut memulai atau melanjutkan instance dan membuka GUI jika tersedia.
- **Sleep** menjeda instance yang aktif dan melanjutkannya setelah wake.
  Instance yang dijeda manual tetap Paused. Deep sleep menghentikan semua
  instance. Wi-Fi mungkin perlu diaktifkan kembali setelah wake.
- **Restart** mendukung `restart.policy` berupa `never` (default), `on-failure`
  atau `always`. Hanya always yang mengulang exit normal melalui `prism.exit()`.
  Batas `max_retries` tiga. Nilai `delay_ms` berkisar 250–60000 dan dikalikan
  nomor percobaan. Setelah 60 detik berjalan, hitungan kembali nol. Stop manual
  membatalkan retry. Kegagalan pemeriksaan integritas atau kapasitas saat Start
  tidak diulang secara otomatis.
- Untuk menguji retry, salin Budget.prism dengan ID baru. Tambahkan
  `"restart": {"policy":"on-failure","max_retries":3,"delay_ms":2000}`
  ke manifest salinan sebelum memasang. Setelah tiga percobaan tambahan,
  status harus tetap Failed. Ulangi dan tekan Stop saat Retrying.

## Verifikasi di papan sebelum rilis

1. Catat **Settings → Diagnostics** saat idle, ketika beberapa instance aktif,
   dan setelah 50 siklus Start/Stop. Periksa heap bebas, blok terbesar,
   sisa stack minimum scheduler, durasi langkah terlama, dan umur tick terakhir.
   Akumulasi VM residual setelah penutupan diharapkan nol.
2. Jalankan beberapa container bersama selama 30 menit. Coba pindah aplikasi,
   notifikasi, Task Manager, dan HTTP. Periksa Serial untuk reset WDT dan
   bandingkan tren heap dalam kondisi yang sama.
3. Jeda satu container manual. Uji light sleep dan wake dengan container lain
   yang masih aktif. Uji deep sleep, boot normal tanpa autostart, dan Safe Boot.
4. Catat hasil di papan. Simulasi host tidak mengukur fragmentasi heap ESP32,
   beban Wi-Fi, waktu OLED, atau watchdog perangkat fisik.

## Skenario penerimaan

| Langkah | Hasil yang diharapkan |
|---|---|
| Batalkan instalasi | Image baru tidak muncul |
| Instal ulang ID sama | Muncul Already installed |
| Tekan UP/DOWN di Probe | Label tombol dan log berubah |
| Stop lalu Start Probe sesudah OK | Label Saved tetap ada |
| Jalankan Pulse.prism dari File Manager | Setelah instalasi, buat dan mulai test.pulse di Prism. Angka pulse bertambah saat Open |
| Pause lalu Resume Pulse | Hitungan berhenti selama pause, lalu berlanjut |
| Jalankan Budget.prism | test.budget menjadi Failed. Live logs memuat Instruction limit dan Probe tetap berjalan |
| Settings → Active limit menjadi 1 | Saat satu container aktif, Start kedua gagal dengan Resource limit. Kembalikan batas setelah uji |
| Hapus image yang masih memiliki container | Penghapusan ditolak |
| Stop lalu Remove container | Volume tetap tersedia sampai dihapus sendiri melalui Volumes |
| Restart papan dan buka Prism | Konfigurasi container dimuat dalam keadaan Stopped |
| Settings → WASM feasibility | Informasi RAM atau ketiadaan interpreter, tanpa eksekusi modul |

Catat ID, versi firmware, sisa heap dan pesan Live logs saat melaporkan masalah.
Jika hanya terlihat Failed, gulir ke entri sebelumnya untuk melihat penyebab.

## Batas versi uji

- Enam slot konfigurasi. Start memeriksa batas aktif, heap bebas, sisa kuota
  VM lain, blok terbesar dan cadangan 64 KiB. Ini pemeriksaan awal, bukan jaminan
  bahwa aplikasi C3OS lain akan selalu memiliki RAM yang cukup.
- Scheduler menggunakan task 16 KiB. Jika direktori container sudah ada, launcher
  memuat konfigurasi untuk memulihkan shortcut. Semua instance mulai dalam
  keadaan Stopped. Safe Boot menonaktifkan Prism selama sesi tersebut.
- Lua menjalankan source teks dalam VM per instance. Callback yang tersedia
  adalah `onStart`, `onTick`, `onDraw`, `onInput`, `onPause`, `onResume`,
  dan `onStop`. Error dicatat lalu VM dilepas. API dasar terbatas pada
  `tostring` dan `prism.log`. Izin display memberikan `prism.display.clear/text`,
  input memberi UP/DOWN/OK, system.info memberi `prism.heap()`, dan
  storage memberi `prism.save(string)` serta `prism.load()` untuk satu nilai
  hingga 256 byte per volume. Izin sensor memberi `prism.distance()`, notification
  memberi `prism.notify(teks)`, dan system.info juga memberi `prism.disk()` serta
  `prism.uptime()`. Lua tidak dapat membuka socket, file OS atau GPIO langsung.
- Runtime native mengenali `builtin.pulse` dan `builtin.http` yang dikompilasi bersama
  firmware. Tidak memuat executable dari LittleFS. Tampilan RAM native
  menunjukkan alokasi stack. WASM hanya melalui pemeriksaan awal RAM,
  tanpa interpreter atau benchmark eksekusi.
- Gunakan paket tepercaya saja. Batas instruksi berlaku pada eksekusi Lua,
  bukan keseluruhan waktu parsing atau operasi host. CRC32 membantu mendeteksi
  kerusakan transfer. SHA-256 lokal memeriksa perubahan pada manifest dan
  entrypoint Lua. Keduanya tidak memberikan autentikasi penerbit.
- Folder paket datar dengan maksimal 16 file, 64 KiB per file, total 96 KiB,
  manifest 3 KiB, script 16 KiB. Maksimal 32 entri per daftar. Paket `.prism`
  biner memakai PRSM v1, satu byte versi dan satu byte jumlah file.
  Setiap file memakai panjang nama 1 byte, ukuran dan CRC32 masing-masing
  4 byte little-endian, nama ASCII, lalu isi file.

## Utilitas host

Jalankan dari root proyek menggunakan Python 3.

```sh
python tools/prism_pack.py data/prism/import/Probe.prism Probe.prism
python tools/prism_pack.py Probe.prism
python -B tools/test_prism_pack.py
python -B tools/test_prism_runtime.py
```

Packer menolak penimpaan file. Perangkat memeriksa ulang kompatibilitas
manifest dan izin saat instalasi.

Uji runtime memerlukan GCC dan G++ dengan C++17. Uji mengompilasi source Lua
di `lib/lua/src` dan memakai engine proyek dengan clock, filesystem, dan
scheduler simulasi. Empat skrip masing-masing menjalani 50 kali start dan
10.000 tick. Pemeriksaan meliputi batas memori, error Lua, retry, sleep dan
penutupan VM.
