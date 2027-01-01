# CHIP-8 di C3OS

Upload firmware C3RP2040 lebih dulu, kemudian firmware C3OS ke ESP32-C3.
Gunakan upload firmware biasa. Isi LittleFS tetap dipakai. ESP8266 tidak berubah.
Bus yang dipakai sesuai PIN.md, GPIO4/5 ESP32-C3 ke GP18/19 Pico dan OLED SSD1315.

## Bermain

1. Buka CHIP-8 dari launcher. Aplikasi membaca file .ch8 di /Game, /chip8, /roms
   dan direktori root tanpa menelusuri subfolder. File Manager tetap bisa membuka ROM.
2. Pilih dengan UP/DOWN lalu OK. Layar berikutnya menunjukkan kode heksadesimal
   untuk UP, DOWN, OK, ACTION. Tekan OK pada baris utama untuk bermain.
3. Untuk mengubah tombol, tekan DOWN untuk memilih kolom dan OK untuk
   mengganti nilai 0 sampai F. ACTION kembali ke pilihan Play. Pengaturan
   berlaku selama sesi ini. OK dan ACTION bersamaan mengirim tombol 5.
4. Tahan ACTION sekitar 0,75 detik untuk keluar dari permainan. Di pemilih
   ROM, ACTION kembali ke launcher.

Jika belum ada ROM, gunakan tab LittleFS C3 Desk untuk mengunggah file .ch8
milikmu ke /Game atau root. Gunakan ROM CHIP-8 klasik 64x32 berukuran 2-3584 byte.
C3 Desk dapat mengirim tombol. Frame permainan tersedia di buffer ESP32-C3.

## Cara kerja dan pengujian

ESP32-C3 membaca ROM sekali, memeriksa offset tiap blok yang diterima, lalu
mengirim mask keypad dan membaca status setiap Play. RP2040 menjalankan core
dengan target 720 instruksi per detik dan timer 60 Hz.

ChipLink versi 3 membutuhkan firmware yang sesuai di kedua board. Pico tetap
menjadi target I2C 0x42. ESP32-C3 membaca 16 blok berukuran 16 byte untuk
frame awal, lalu hanya blok yang berubah. Setiap gambar diperiksa dengan CRC16
sebelum ditampilkan pada OLED dengan skala 2x2. Jika CRC gagal, gambar terakhir
tetap tampil. ESP32-C3 membaca ulang seluruh frame pada Play berikutnya atau
jika nomor urut frame terlewat.
ESP32-C3 memegang i2cMutex selama pertukaran data dengan Pico. Jangan
menambahkan pengguna bus lain yang mengabaikan i2cMutex.

### Jika permainan berhenti

ESP32-C3 mencoba membaca ulang respons hingga tiga kali per permintaan.
Jika tidak ada frame atau status permainan valid selama 1,2 detik, sesi
berakhir dan layar menampilkan penyebab terakhir.

- `Pico busy` atau `Pico I2C timeout` berarti respons belum siap atau tidak terbaca.
- `Frame CRC failed` berarti data gambar gagal diverifikasi.
- `Pico session lost` berarti Pico melaporkan sesi sudah tidak aktif.
- `CHIP-8 CPU fault` berarti emulator masuk status error saat bermain.
- `Need Pico ChipLink v3` berarti versi protokol berbeda.
- `ROM offset mismatch` berarti jumlah byte yang dikonfirmasi Pico saat upload tidak sesuai.

### Tes lokal

Uji core di PC dari root proyek dengan PowerShell dan g++.

    g++ -std=c++17 C3RP2040/test/chip8_host.cpp -o "$env:TEMP/chip8_host.exe"
    $roms = (Get-ChildItem C3OS/data/Game/*.ch8).FullName
    & "$env:TEMP/chip8_host.exe" @roms

Uji fisik dengan memilih BRIX, lalu coba UP dan DOWN untuk menggerakkan
paddle. Coba tahan ACTION, pilih ROM lain, lalu kembali ke launcher.
Periksa OLED dan komunikasi C3EC setelah keluar. Untuk mengukur latensi
gunakan waktu dari perubahan GPIO tombol sampai perubahan piksel di OLED.
