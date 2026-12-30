# Publis-Update.bat

Jalankan dari folder induk yang berisi C3OS, ESP8266C3, C3RP2040 dan
Upload-Semua.bat. Gunakan Python 3.10+, Git dan GCC di PATH. Untuk USB
gunakan PlatformIO. Untuk publikasi gunakan akun Git dengan izin push ke
Ardyanptr/C3OS termasuk izin menulis workflow saat pertama memasang alat.

## Antarmuka desktop

Klik dua kali Publis-Update.bat. GUI menggunakan Tkinter bawaan Python
untuk Windows. Jika Tkinter tidak tersedia, jalankan Publis-Update.bat --cli
di terminal. Angka menu di bawah berlaku untuk mode terminal.

- **Periksa paket** menjalankan pemeriksaan dan simulasi boot tanpa push.
  **Lihat diff lengkap** menampilkan baris tambahan berwarna hijau dan
  penghapusan berwarna merah. Gunakan **Salin log** bila perlu.
- Isi judul maksimal 60 byte, lalu klik **Buat kandidat**. Periksa log
  dan ketik KIRIM di kolom konfirmasi untuk mengirim branch kandidat.
  Gunakan **Buka GitHub** untuk melihat pemeriksaan dan diff final.
  Setelah CI lulus, masukkan frasa RILIS beserta versi untuk memperbarui
  main. **Batal** pada tahap ini mempertahankan kandidat di GitHub.
- **Lanjutkan kandidat** meminta izin mengirim ulang kandidat tersimpan
  dan memeriksa CI. Pastikan autentikasi Git sudah siap sebelum memulai.
- Untuk USB, sambungkan board dan centang ESP32-C3, ESP8266, Pico, atau
  kombinasi ketiganya. Sambungkan Pico sambil menahan BOOTSEL sampai muncul
  drive RPI-RP2. Kosongkan kolom COM untuk deteksi otomatis. Jika kedua ESP
  memakai adaptor serial yang mirip, isi nomor port masing-masing (misalnya
  5 dan 7). Klik **Upload yang dicentang** untuk langsung build dan upload
  tanpa konfirmasi. Log tampil di Publisher. Jika satu tahap gagal, proses
  berhenti. Upload GUI ini melewati review dan riwayat snapshot CLI.

## Alur admin

1. Simpan perubahan di C3OS/data. Jangan edit cfg/update.json. Mulai dari
   main yang sama dengan origin/main, tanpa perubahan staged. File lokal
   belum di-commit boleh masuk apabila berada di daftar yang dikelola.
2. Pilih 1 untuk ringkasan atau 2 untuk membaca diff lengkap. A berarti
   tambahan, M perubahan, D penghapusan, + dan - adalah jumlah baris. Tanda
   seru menandai file boot. Perpindahan dihitung sebagai hapus dan tambah.
   File biner tidak punya jumlah baris. Git menormalkan CRLF sebelum hashing.
3. Pilih 3 untuk simulasi boot, review dan judul rilis. KIRIM mendorong
   dua commit ke branch publish/<id>. Commit pertama menyimpan snapshot
   Lua, metadata versi dan alat admin. Commit kedua menyimpan manifest.
   Periksa juga perubahan workflow, skrip, pengujian dan dokumen di menu 2.
   Branch kandidat terlihat di GitHub. Jangan masukkan rahasia.
4. GitHub Actions memeriksa push dan pull request tanpa izin menulis.
   Publisher memeriksa run untuk workflow, branch dan SHA yang cocok. Untuk
   repo privat atau batas API, sediakan GH_TOKEN dengan akses baca Actions
   di lingkungan lokal. Jangan simpan token di skrip. Jika check gagal,
   perbaiki file lalu buat kandidat baru. Jika waktu tunggu habis, pilih 4
   untuk melanjutkan kandidat terakhir dari refs/c3os/pending-publish.
5. Baca diff final di GitHub dan uji di board cadangan. Hanya ketik
   RILIS diikuti versi seperti yang ditampilkan setelah pemeriksaan lulus.
   Publisher melakukan push fast-forward ke main tanpa force. Branch kandidat
   tetap tersedia untuk audit. Jika main berubah, sinkronkan lalu ulangi.
   Aturan proteksi branch dari GitHub tetap berlaku. Tidak ada auto-merge.

## Batas paket

Manifest tetap di data/cfg/update.json dengan format yang dibaca updater
sekarang. Hanya init.lua, security/troops.lua dan Lua di lib/, commands/
serta systemd/ yang dikelola. Semua dicantumkan dalam manifest agar perangkat
yang tertinggal versi tidak melewatkan dependensi. Versi patch naik satu.
Baseline pertama adalah commit terakhir yang mengubah manifest lama. Setelah
itu gunakan commit yang dipin oleh manifest. URL file serta metadata versi
menunjuk commit yang sama. SHA-256 dan ukuran dihitung dari byte Git.
Batas per file 256 KiB dan perkiraan dokumen ArduinoJson 4096 byte.
Perubahan di luar paket dilaporkan dan perlu dipisahkan sebelum publikasi.
Updater belum mendukung penghapusan. Penghapusan file terkelola
memblokir publikasi. Preferensi pengguna dipakai untuk simulasi saja.

Simulasi menggunakan Lua bawaan C3OS. Semua file dikelola diperiksa sintaksnya.
init.lua dijalankan dengan API tiruan, tanpa pustaka OS, IO, debug, atau
package. Ada batas 1 MiB alokasi Lua, satu juta instruksi, 30 detik delay
virtual dan enam detik waktu proses. Boot yang melewatkan dependensi, gagal
menjalankan kontrak modul, atau melaporkan peringatan menghentikan rilis.
Ini pengujian untuk sumber tepercaya. Jalankan hanya di checkout tepercaya.

Hasil tes tidak menjamin boot fisik. Periksa sisa LittleFS, konfigurasi user,
versi firmware dan daya. Updater perangkat lama masih memakai setInsecure,
tidak memverifikasi tanda tangan, dan belum punya isolasi proses atau rollback
transaksional. Hash membantu mendeteksi kerusakan. Ia tidak mengautentikasi
manifest. Push langsung ke main di luar publisher bisa melewati persetujuan
lokal. Aktifkan aturan branch yang sesuai di GitHub.

## Update dari layar ESP32-C3

Pasang firmware C3 yang berisi updater ini sekali melalui USB. Pertahankan
LittleFS yang sudah berisi /cfg/update.json dan /cfg/user_prefs.lua. Upload
filesystem dapat menimpa data pengguna. Untuk board kosong, siapkan image
LittleFS saat instalasi awal. Publikasi berikutnya hanya memasang Lua dan
manifest lewat HTTPS. Perubahan firmware C++ tetap perlu USB.

1. Simpan koneksi lewat WiFi Connect. Simpan pekerjaan sebelum membuka Update.
2. Tekan OK untuk restart ke mode update. ACTION membatalkan. Mode ini berjalan
   sebelum desktop, Lua, Prism dan layanan aplikasi. RTOS, watchdog, display,
   LittleFS, Wi-Fi dan sinkronisasi waktu tetap diperlukan.
3. C3 menunggu Wi-Fi hingga 20 detik dan waktu jaringan hingga 15 detik.
   Jika muncul "Belum ada Publisher", periksa apakah rilis sudah masuk main.
   Manifest lama hanya didukung sebagai sumber nomor versi lokal.
4. UP dan DOWN menampilkan judul dan file yang berbeda. OK membuka ringkasan
   jumlah file dan byte Lua. OK lagi memasang. ACTION dapat membatalkan
   sebelum pemasangan, dengan jeda saat operasi jaringan sedang berlangsung.
   Versi sama dapat memperbaiki file lokal yang berbeda, termasuk beda CRLF.
   Perubahan lokal di file terkelola akan tertimpa jika disetujui.
5. Jangan putus daya. Tekan OK sesudah pemasangan dan pilih boot normal.
   Boot pertama melewati Fast Boot dan menjalankan init.lua. Safe Boot
   menunda pengujian sampai boot normal.

C3 membaca data/cfg/update.json dari main di Ardyanptr/C3OS. URL paket
dan releases/c3os-version.json harus menunjuk commit yang sama. TLS diperiksa
dengan bundle CA ESP-IDF. Tidak ada tanda tangan rilis terpisah. Perangkat
memercayai pengelola repo dan CA. File baru diperiksa ukuran, SHA-256 dan
sintaks Lua di /.pub. Sisakan ruang untuk staging, jurnal dan margin LittleFS.
Batas 256 KiB per file tidak menjamin Lua akan muat di RAM.

Config lokal diganti terakhir. Jurnal digunakan untuk memulihkan file saat
pemasangan terputus, init gagal atau C3 reset selama uji boot normal.
Cadangan dibuang setelah init dan startup layanan kembali ke desktop atau
layar kunci. Gangguan setelah titik itu dan efek samping skrip di luar file
paket tidak tercakup. Jika jurnal rusak atau LittleFS gagal di-mount, gunakan
RCPM atau Recovery dari boot menu. Jangan menghapus /.pub secara manual.
Updater mengabaikan pending_update.json dari firmware lama.

Uji lokal setelah build PlatformIO dengan python -B tools/test_update_device.py
dan G++ di PATH. Tes memakai manifest Publisher dan simulasi filesystem.
Uji juga HTTPS, tombol, boot dan pemulihan di board cadangan.

## Board lokal tanpa GitHub melalui CLI

Pilih 5, lalu 2 untuk ESP8266, 3 untuk RP2040, atau 23 untuk keduanya.
Review diff dan hasil build sebelum mengetik USB. Ikuti instruksi sambungan
di layar. ESP8266 memakai PlatformIO, RP2040 memakai firmware.uf2 dan BOOTSEL.
Tidak ada firmware board pendamping yang dipush ke GitHub. Riwayat awal
dibandingkan dengan HEAD repo induk, berikutnya dengan snapshot Git lokal
refs/c3os/usb/<proyek> setelah seluruh pilihan berhasil. Lingkup diff meliputi
src, lib, include, platformio.ini dan shared. Pemeriksaan file firmware
hanya mengecek format dasar. Upload memanggil ulang build PlatformIO.

## Perintah lokal dari C3OS

    python -B tools/update_publisher.py --preview
    python -B tools/update_publisher.py --diff
    python -B tools/update_publisher.py --ci
    python -B tools/test_update_publisher.py

Preview dan diff memakai index sementara. CI membaca HEAD. Tes publikasi
menggunakan repo sementara dan remote lokal dengan status CI tiruan.

