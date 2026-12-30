# Phone Link di C3OS

Rancangan untuk Android dan OLED 128 x 64. Phone Link punya satu halaman yang
bisa dibuka dari Settings atau langsung dari launcher. Tidak ada entri baru di
appTable atau daftar aplikasi launcher.

## Status implementasi

Versi 1 menggunakan [C3Link untuk Android](../../C3Link/README.md) dan
NimBLE di ESP32-C3. Lihat README tersebut untuk pairing dan batasan.
Riwayat hanya berlaku untuk sesi aktif. Saat terputus, isi riwayat dihapus.
Versi ini menyimpan notifikasi sebagai entri terpisah tanpa sinkronisasi
penghapusan. Bagian berikut mencakup target desain dan pengujian.

## Navigasi

| Konteks | Tombol | Hasil |
| --- | --- | --- |
| Launcher | OK singkat | Buka aplikasi terpilih |
| Launcher | Tahan OK | Menu daya dengan Shut Down dan Restart |
| Launcher | ACTION singkat | Shortcuts untuk Tasks, Lock Screen dan Pico DFU |
| Launcher | Tahan ACTION | Phone Link |
| Settings | Phone Link lalu OK | Halaman Phone Link yang sama |
| Submenu | UP dan DOWN | Pindah pilihan |
| Submenu | OK | Pilih |
| Submenu | ACTION | Kembali satu tingkat ke layar asal |

Buka halaman setelah tombol pemicu dilepas. Jangan memanggil tick() dari
callback tombol yang sama. Saat kembali, pulihkan kursor, binding dan posisi
scroll. Shortcut hanya berlaku di launcher. Konfirmasi daya tetap berlaku.

## Halaman Phone Link

Baris atas memuat status sambungan dan baterai HP. Empat baris berikutnya
memuat menu bergulir. Footer menampilkan fungsi OK dan ACTION.

1. Pair & Guide. Panduan satu langkah per layar, status aktual, coba lagi,
   putuskan koneksi dan lupakan perangkat.
2. Notifications. Urutkan dari terbaru, tampilkan jumlah belum dibaca,
   buka detail, hapus lokal atau bersihkan semua.
3. Now Playing. Tampilkan aplikasi pemutar, judul, artis, dan status. Judul
   panjang bergulir hanya ketika halaman terlihat. Pilih Previous, Play/Pause,
   Next atau Stop. Nonaktifkan kontrol yang tidak tersedia. Tunggu balasan
   sesi media Android sebelum mengubah status di OLED.
4. Phone Info. Nama perangkat, model, versi Android, baterai dalam persen,
   status pengisian dan waktu sinkronisasi terakhir. Tandai data kedaluwarsa
   bila sambungan terputus. Jangan tampilkan data contoh sebagai data nyata.
5. Preferences. Pilih batas riwayat 1 sampai 12, toast aktif atau mati,
   pratinjau isi pesan dan mode senyap saat game. Simpan preferensi dalam
   namespace NVS terpisah agar layout EEPROM Settings lama tetap kompatibel.

## Panduan pairing

1. Aktifkan Bluetooth di C3 dan HP. Pilih Pair new phone di C3.
2. Buka aplikasi pendamping C3Link di Android, izinkan perangkat sekitar dan
   pilih C3OS yang sesuai. Jika belum ditemukan, tawarkan scan ulang.
3. Verifikasi kode pairing pada kedua perangkat. Simpan bond setelah disetujui.
4. Beri akses notifikasi hanya bila fitur itu diinginkan. Pilih aplikasi yang
   boleh meneruskan notifikasi. Akses media mengikuti sesi Android yang tersedia.
5. Kirim toast uji dari HP. Tampilkan langkah penggunaan dan cara membatalkan
   pairing. Setelah restart, hanya sambungkan ulang ke perangkat yang disetujui.

## Layanan, toast dan memori

- Satu layanan BLE menerima event ke antrean terbatas. Callback BLE hanya
  menyalin data tervalidasi. UI membaca snapshot dan memanggil
  Liveness::Notifications::show pada jalur UI seperti WiFi Power Saved.
  Durasi bawaan tiga detik. Jangan menggambar dari task BLE.
- Gabungkan perubahan ID notifikasi yang sama. Saat terkunci, sembunyikan
  isi pesan. Dalam game dan Online Player, simpan tanpa menimpa layar.
  Saat halaman aktif berganti, jangan memunculkan toast yang sudah kedaluwarsa.
- Simpan 12 slot tetap dalam RAM, sekitar 1,7 KB untuk isi notifikasi.
  Jika batas diperkecil, hapus entri terlama sampai sesuai batas. Hapus
  isi sensitif saat slot dibebaskan, perangkat dilupakan atau HP diganti.
  Hindari menyimpan isi pesan ke LittleFS, log serial dan C3Desk.
- Putus koneksi membatalkan perintah tertunda dan membuang fragmen pesan.
  Matikan timer, tutup koneksi dan hentikan layanan saat Bluetooth dimatikan.
  Ukur heap bebas, blok terbesar dan stack minimum sebelum dan setelah reconnect.

## Kriteria uji

- Ulangi tahan ACTION, lepas dan kembali 100 kali, termasuk dari C3Desk.
  Tidak ada loop macet, aksi ganda atau pemicu shutdown saat kembali.
- Batalkan shutdown dan restart. Uji juga akses Tasks, Lock Screen dan DFU.
- Periksa pairing ditolak, HP offline, izin notifikasi dicabut, pemain tanpa
  dukungan Stop, dan perubahan sesi pemutar.
- Uji 1.000 notifikasi, perubahan batas saat penuh dan 100 reconnect. Bandingkan
  heap setelah stabil. Uji input saat WiFi dan Online Player aktif bersamaan.
