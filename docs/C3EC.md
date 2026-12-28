# C3EC v1 • ESP32-C3 dan Raspberry Pi Pico

Firmware memakai sambungan yang sudah ada di PIN.md. ESP32-C3 adalah master I²C
GPIO4/GPIO5 dan Pico adalah slave Wire1 GP18/GP19 di alamat 0x42. USB Pico
menyediakan console CDC dan fungsi HID yang sudah ada. Tidak ada pin kontrol
EN baru. C3EC tidak mereset ESP32-C3 saat mendeteksi timeout.

## Pemasangan

1. Pertahankan struktur folder C3OS, C3RP2040 dan shared dalam satu direktori.
   Kedua proyek memakai shared/C3ECProtocol.h. Dari root jalankan
   `pio run -d C3RP2040` dan `pio run -d C3OS`.
2. Pasang firmware Pico untuk board pico dengan BOOTSEL dan firmware.uf2.
   Gunakan target esp32-c3-devkitc-02 di PlatformIO untuk firmware C3OS.
   Pastikan memilih port yang tepat untuk masing-masing board. Tidak perlu
   uploadfs, erase flash, atau provisioning ulang C3TPM.
3. Buka port USB Pico di 115200 baud, akhiri perintah dengan Enter.
   Periksa status dahulu, kemudian uji MemFusion. Jika hanya Pico lama
   terpasang, perintah legacy tetap tersedia tanpa mengaktifkan cache.

## Console USB Pico

| Perintah | Keluaran |
|---|---|
| status | Tahap terakhir, umur heartbeat, CPU MHz, heap bebas, jumlah task, Prism aktif, C3TPM, alasan reset |
| history | Putar ulang paling banyak 32 peristiwa terbaru |
| cache | Kapasitas, total byte yang dibaca dan ditulis, paket tidak valid |
| help | Daftar perintah |

Console hanya membaca informasi. Log tahap boot dan timeout dikirim otomatis.
Selama Pico tetap menyala, history masih ada jika ESP32-C3 restart. Isi SRAM
hilang jika Pico restart atau kehilangan daya.

ESP32-C3 mengirim laporan melalui task tersendiri setiap satu detik. TIMEOUT
berarti tidak ada heartbeat valid selama lebih dari 3,5 detik. Hal ini juga
dapat terjadi jika bus macet atau host kehilangan daya. Heartbeat aktif tidak
menjamin UI maupun seluruh task aplikasi responsif. SLOW BOOT menandai tahap
noninteraktif tertentu yang melebihi 30 detik. Tiga sesi host berbeda dalam
satu jendela 60 detik mengaktifkan indikator rapid boots. C3EC mengabaikan
timeout ketika laporan terakhir menyatakan light sleep atau deep sleep.
Pico melakukan pemeriksaan kembali setelah menerima heartbeat baru.

## SRAM Pico

| Rentang | Alokasi |
|---|---|
| 0–64 KiB | MemFusion untuk satu source Lua |
| 64–96 KiB | Arsip Prism, enam bank container dan satu bank engine, satu bank cadangan |
| 96–112 KiB | Ring internal riwayat supervisor, tidak bisa ditulis oleh host |
| 112–128 KiB | Scratch untuk transfer sementara |

MemFusion **EC 64K** dipilih melalui Settings. Mode OFF, 32KB dan 64KB tetap
tersedia. Dua mode terakhir menggunakan ESP8266. Untuk EC 64K, file Lua teks
hingga 65536 byte disalin dari LittleFS dan dibaca kembali per blok. SHA-256
hasil baca dibandingkan dengan file lokal sebelum menjalankan script.
Jika koneksi gagal, file terlalu besar, atau hash tidak cocok, pemuatan
diulang langsung dari LittleFS. Ini penyimpanan sementara lewat I²C.
Tidak ada ekspansi heap yang dapat diakses dengan malloc. Transfer file besar
bisa lebih lambat dibandingkan pemuatan lokal.

Prism menyimpan delapan log terbaru di ESP32-C3 dan mengarsipkan hingga
128 baris tambahan per bank saat Pico tersedia. Gulir ke bawah di Live logs.
Pengarsipan dibatasi satu baris per 100 ms per bank. Pesan yang sangat cepat
dapat terlewat. Jangan masukkan PIN atau rahasia ke log. CRC mendeteksi kesalahan
transfer dan tidak mengautentikasi perangkat.

## Uji penerimaan

- Boot dengan Pico terhubung, lalu periksa history dan status setelah Desktop.
- Boot tanpa Pico dan uji script lokal pada mode EC 64K. Pasang kembali Pico,
  tunggu sekitar lima detik untuk probe berikutnya.
- Jalankan script, bandingkan hasil dengan mode OFF, lalu periksa penghitung cache.
- Buka log Prism setelah lebih dari delapan event. Cek OLED, input dan layanan sensor.
- Uji light sleep, wake dan deep sleep. Pastikan tidak muncul timeout palsu.
- Uji benchmark dua kali, HID di editor kosong, serta reset dan DFU sesuai prosedur board.
- Uji host dari root dengan G++17. Kompilasi C3OS/tools/test_c3ec.cpp dan
  C3OS/tools/test_c3ec_link.cpp secara terpisah. Untuk tes link tambahkan
  `-IC3OS/tools/c3ec_host -IC3RP2040/src -IC3OS/src`. Jalankan kedua executable.

Uji host menyimulasikan bus dan clock. Periksa timing I²C, watchdog, kualitas
sinyal, dan enumerasi USB di perangkat sebelum penggunaan rutin.
