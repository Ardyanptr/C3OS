# C3Link 1.0

Aplikasi Android 8.0+ untuk firmware C3OS dengan Phone Link. Koneksi memakai BLE lokal. Aplikasi tidak meminta akses internet atau lokasi.

## Mulai

1. Upload firmware terbaru ke ESP32-C3 lewat Publisher. Pico dan ESP8266 tidak perlu diubah.
2. Pasang C3Link.apk di HP. Di C3 buka Settings, matikan Super Saver, aktifkan Bluetooth, lalu pilih Phone Link. Dari launcher bisa juga tahan dan lepas ACTION.
3. Buka Pairing & guide di OLED. Dalam 90 detik pilih C3OS-Link lewat menu Bluetooth Android. Masukkan kode enam digit yang muncul di OLED milikmu. Jika tidak ada permintaan pairing darimu, batalkan.
4. Di C3Link tekan Sambungkan, izinkan perangkat sekitar dan notifikasi status, pilih C3OS-Link yang sudah dipasangkan. Tunggu Terhubung lalu tekan Kirim toast uji.
5. Untuk notifikasi, buka Kelola akses notifikasi. Izin Android ini luas dan opsional. Aktifkan hanya jika kamu mempercayai APK yang dipasang. Pilih aplikasi satu per satu. Pratinjau isi awalnya mati. Jangan pilih aplikasi perbankan atau autentikator. Penyaring angka dan kata kunci tidak dapat mendeteksi semua pesan sensitif.
6. Aktifkan Info & kontrol musik bila diinginkan. Pemutar harus menyediakan sesi media Android. Pengaturan Cari HP mengaktifkan getaran singkat. Sinkronisasi waktu mengirim waktu Unix ke C3.

## Saat aplikasi ditutup

Setelah Sambungkan, layanan connectedDevice menampilkan notifikasi koneksi dengan tombol Putuskan. Layanan terpisah dari Activity dan dapat tetap bekerja saat Home ditekan, layar terkunci, atau kartu aplikasi disapu. Bila HP keluar jangkauan, jeda antarpercobaan meningkat dari 2 hingga 60 detik. Android dapat menunda atau menghentikan layanan. START_STICKY meminta pemulihan sesi saat diizinkan sistem. Tidak ada penerima boot. Setelah restart atau Paksa berhenti, buka kembali C3Link dan sambungkan. Putuskan menghentikan layanan dan percobaan ulang.

Jika C3 menyimpan pasangan lama, pilih Forget phone di C3, lalu Lupakan perangkat di Android sebelum memasangkan ulang. Bluetooth OFF atau Super Saver di C3 memutus koneksi. Saat C3 mati atau tidur dalam, BLE tidak aktif.

## Data dan kontrol

- Hanya aplikasi yang dicentang dapat meneruskan notifikasi. Data disimpan dalam RAM C3 hingga sesi terputus, maksimum 12 entri. Riwayat lokal tidak menghapus notifikasi HP. OLED menggunakan karakter ASCII. Di launcher toast hanya menyebut adanya pesan baru.
- Tombol UP/DOWN memilih entri atau perintah media. OK membuka detail atau mengirim perintah. ACTION kembali. Stop hanya tersedia jika didukung pemutar.
- APK menyimpan pilihan aplikasi, preferensi dan alamat perangkat di penyimpanan privat. Android mengelola pasangan Bluetooth. Cabut akses notifikasi di Android untuk menghentikan akses sepenuhnya.
- Jangan bagikan folder .local. Berkas di dalamnya digunakan untuk menandatangani pembaruan lokal. Simpan cadangan privat agar versi berikutnya bisa dipasang tanpa menghapus versi lama.

## Build

Jalankan python C3Link/build.py di Windows dengan JDK 17 (JAVA_HOME), Android SDK Platform 35 dan Build Tools 35.0.0 (ANDROID_HOME). Build lokal juga mendukung cache sementara c3link-build-tools. Script memakai javac, aapt2, D8, zipalign dan apksigner. APK memakai sertifikat lokal.

## Uji perangkat

- Pastikan aplikasi hanya dapat terhubung ke perangkat yang telah dipasangkan. Uji juga saat izin ditolak.
- Setelah toast pertama, tekan Home, sapu kartu C3Link lalu kunci layar. Kirim notifikasi non-sensitif dari aplikasi yang dipilih dan pastikan C3 mencatatnya. Ulangi dengan aplikasi yang tidak dipilih.
- Matikan Bluetooth C3 lalu nyalakan lagi. Periksa sambung ulang, putar musik lalu uji kontrol dan getaran.
- Tekan Putuskan dari notifikasi. Pastikan C3 berstatus offline, riwayat dikosongkan, dan tidak tersambung ulang sampai diperintah.
