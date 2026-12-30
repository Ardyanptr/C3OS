# C3 Desk

Aplikasi pendamping Windows untuk ESP32-C3 dengan firmware C3OS di folder ini.
Gunakan hanya dengan PC tepercaya. Setelah masuk ke menu, akses USB ke tampilan
serta akses baca dan tulis LittleFS tidak meminta autentikasi tambahan. Log serial dapat memuat data pribadi.

## Menjalankan

1. Dari folder C3OS, build dan upload firmware ESP32-C3 dengan PlatformIO.
   Gunakan target Upload biasa. Untuk grafik render CHIP-8, upload juga
   firmware C3RP2040 terbaru ke Pico. ESP8266 dan LittleFS tidak perlu di-flash.
2. Tutup monitor serial lain. Jalankan C3Desk.bat, pilih port COM milik ESP32-C3,
   lalu klik Hubungkan. Tunggu hingga boot normal mencapai menu utama.
3. Putuskan koneksi sebelum upload firmware berikutnya.

Aplikasi memakai Python 3 dengan Tk dan pyserial. Di PC ini aplikasi juga mencari
pyserial di environment PlatformIO. Di PC lain, gunakan python -m pip install pyserial
jika modul tersebut belum ada.

## Koneksi USB

Port terbuka berarti Windows menerima koneksi. Tunggu status C3OS terhubung
sebelum memakai OLED atau LittleFS. C3 Desk mengulangi sapaan saat boot dan
memuat ulang folder jika jawaban terputus. Folder kosong hanya ditampilkan
setelah firmware mengakhiri daftar.

- E_HELLO berarti tidak ada balasan yang dikenali. Periksa port dan pastikan
  C3OS sudah masuk launcher. Jika perlu putuskan port, sambungkan ulang kabel
  USB dan klik Hubungkan setelah board siap.
- E_LS berarti daftar LittleFS belum selesai. E_DATA berarti aliran OLED atau
  statistik berhenti. Aplikasi mencoba memulihkan koneksi otomatis.
- Saat berada di RCPM boot, gunakan Serial Monitor untuk perintah seperti
  ver dan fs info. Kembali ke boot normal untuk memakai tampilan dan browser file.

## Fitur

- OLED membaca frame terakhir dari sendBuffer atau sendChangedBuffer sekitar 6 kali per detik.
  Gunakan panah atas/bawah, Enter, dan Esc untuk Action. Tahan tombol layar dengan mouse
  untuk tekan lama. Action di menu Power dapat mematikan perangkat.
  Kontrol terintegrasi di launcher, Power dan pintasan. Aplikasi dengan loop tombol
  sendiri, layar login, recovery dan boot masih membutuhkan tombol fisik.
- LittleFS menampilkan nama, jenis dan ukuran. Klik ganda folder untuk masuk.
  Pilih Upload file untuk mengirim file apa pun, termasuk .lua dan biner, ke
  folder yang terbuka. Nama harus baru. Path tersembunyi dan /init.lua dilindungi.
  Upload tidak menjalankan kode. Transfer memakai blok 144 byte, pemeriksaan
  ukuran dan CRC32, lalu rename file sementara /.c3desk-upload.part.
  Jika ACK hanya mencakup sebagian blok, C3 Desk melanjutkan dari byte yang dikonfirmasi.
  Kode error, path dan jumlah byte tercatat di Serial Monitor dengan awalan [PUT].
  Batal tersedia sampai verifikasi dimulai. Jika koneksi putus saat verifikasi,
  muat ulang folder untuk memeriksa hasilnya. Gunakan PC tepercaya.
- RCPM menjalankan perintah langsung di C3OS setelah boot normal. Ketik help
  untuk daftar perintah sesi aktif. Coba ver, hwinfo, mem info, fs info, dir,
  cd / atau pwd. Perintah exit mereset sesi. Operasi yang mengubah layanan,
  melepas filesystem atau mengatur boot tetap tersedia lewat RCPM saat boot.
  Upload dan RCPM memerlukan firmware ESP32-C3 dengan protokol Desk v2.
- Serial Monitor menampilkan log dan mengirim satu baris dengan Enter. Coba help.
  Perintah yang tidak dikenal dapat diteruskan firmware ke ESP8266.
- Antarboard menampilkan total sejak boot dan perubahan tiap detik saat tab terbuka.
  Grafik 60 detik memakai selisih TX dibagi waktu aktual antar sampel.
  Angka req/s adalah estimasi dari pengiriman, termasuk pesan latar belakang.
  RX ditampilkan terpisah agar balasan tidak terhitung sebagai permintaan baru.
  Jeda lebih dari 3 detik memutus garis. Reset penghitung menghapus riwayat.
  UART mencakup sendCommand dan baris masuk di esp8266CommunicationTask.
  I2C mencakup transaksi sukses di C3EC. Log terkait juga tampil jika tersedia.
  Akses Serial1 dan Wire di luar fungsi ini tidak seluruhnya tercatat.

## Task Manager

Buka tab Task Manager setelah status C3OS terhubung. Data diperbarui sekitar
sekali per detik saat tab aktif. Grafik menyimpan 45 sampel. Tanda — berarti
data belum tersedia. Jika muncul E_TASKS, periksa versi firmware ESP32-C3.

- CPU ESP32-C3 dihitung dari persentase sampel tick FreeRTOS di luar task idle.
  Setiap task mendapat estimasi berdasarkan jumlah sampel. Task singkat bisa
  terlewat dan waktu interrupt tidak diukur terpisah.
- Heap C3 memperlihatkan pemakaian dan kapasitas heap, suhu dari sensor chip.
- GPU Pico menunjukkan waktu yang dipakai untuk rasterisasi dan pengiriman
  OLED CHIP-8, termasuk waktu tunggu I²C. Angka per detik menghitung pembaruan
  yang benar-benar menulis piksel, termasuk pembaruan parsial. Firmware Pico
  lama hanya menampilkan status C3EC.
- ESP8266 menunjukkan aktivitas UART, sisa heap dan uptime. Permintaan heap
  dan uptime dikirim bergantian saat launcher aktif dan UART menerima data.
  Sampel lama dihapus setelah 15 detik. Firmware ESP8266 harus mendukung
  avr32:get-heap dan avr32:get-uptime.

Klik judul kolom untuk mengurutkan. Klik dua kali untuk Properties.
A menunjukkan aplikasi C3OS, T task FreeRTOS dan P instance Prism.
Uptime aplikasi dihitung dari waktu peluncuran. Durasi T dihitung sejak
pertama terpantau. Maksimal 48 task OS dan 6 instance Prism ditampilkan.
Memori A dan T adalah puncak penggunaan stack dalam byte. Alokasi heap bersama
tidak dibebankan ke task tertentu. Prism melaporkan alokasi runtime dan proporsi
waktu eksekusi langkah scheduler, yang sudah tercakup di task Prism.
Lokasi berisi nama fungsi firmware, nama task, path image Prism atau path
ROM dan skrip yang dibuka dari LittleFS.

End Task tersedia untuk semua aplikasi native C3OS, instance Prism aktif,
layanan nonkritis terdaftar, worker antrean, worker benchmark, dan worker
komunikasi ESP8266. Pilih satu baris, periksa Properties lalu konfirmasi.
Firmware memeriksa ID, waktu mulai, dan jenis penutupan. Jika proses berubah,
pilih lagi baris terbaru. Setiap worker memiliki ID sendiri walaupun namanya sama.

- End Task meminta proses keluar pada titik penutupan berikutnya. Worker
  menyelesaikan pekerjaan aktif lebih dulu. Menghentikan worker benchmark
  membatalkan hasil pengujian. Layanan yang dihentikan bisa tetap mati hingga
  restart, termasuk komunikasi dan pemantauan board pendamping.
- Force End Task memakai pengelola proses launcher untuk aplikasi lama yang
  tidak punya mekanisme keluar kooperatif. Aplikasi dapat kehilangan perubahan
  dan meninggalkan resource terkunci. Restart perangkat jika diperlukan.
- Task internal FreeRTOS, USB, launcher, scheduler Prism dan layanan berprioritas
  kritis tidak menerima End Task. Hentikan instance Prism melalui baris P.
  Properties menjelaskan jika tidak ada mekanisme untuk menghentikan suatu task.

Perubahan ini membutuhkan firmware ESP32-C3 terbaru dan C3 Desk terbaru.
Firmware pendamping serta isi LittleFS tidak perlu diperbarui untuk End Task.

## Pengujian lokal

Jalankan python -B tools/test_c3desk.py untuk menguji konversi piksel, protokol
dan antarmuka dengan serial simulasi. Untuk uji fisik, bandingkan pilihan menu
di OLED dan PC, buka folder yang diketahui, kirim ping lewat Serial Monitor,
lalu periksa perubahan penghitung di Antarboard.
