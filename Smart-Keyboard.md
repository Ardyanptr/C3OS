# C3OS Smart Keyboard

Di layar keyboard 128×64, baris paling atas menampilkan teks dan mode input.
Pilih karakter, rekomendasi, atau tombol di baris bawah dengan kontrol ini:

| Tombol | Fungsi |
| --- | --- |
| UP / DOWN | Geser pilihan ke kiri / kanan. Tahan untuk bergerak lebih cepat. |
| ACTION + UP / DOWN | Naik / turun baris. Tahan ACTION sebelum menekan arah. |
| OK | Pilih karakter, rekomendasi, atau alat. |
| ACTION + OK | Sisipkan spasi. |
| ACTION ketuk | Hapus satu karakter. |
| OK tahan lalu lepas | Selesai. |
| MODE, HIST | Ganti set karakter atau telusuri hingga enam input terakhir. |

Rekomendasi muncul setelah jeda pendek. Pilih salah satunya dengan OK untuk
melengkapi kata dan menyisipkan spasi. Kamus di Pico mencakup kosakata dasar
Indonesia, Inggris, dan perintah C3OS. Keyboard tetap bisa dipakai jika Pico
tidak terhubung atau firmware Pico belum mendukung rekomendasi.

## Ketik dari PC atau HP

- **C3Desk**: hubungkan USB, buka tab **OLED**, lalu pilih **Kirim teks ke keyboard**.
- **C3Link 1.0.2**: sambungkan ke C3 yang sudah dipasangkan. Isi kolom teks lalu
  pilih **Kirim teks**.

Buka keyboard biasa di OLED sebelum mengirim. Satu kiriman menerima 1–96
karakter ASCII yang bisa dicetak. Teks ditambahkan ke editor. Konfirmasi akhir
tetap lewat OK di C3.

## Integrasi

Kode existing tetap bisa memanggil `VirtualKeyboard::run()` dengan heartbeat
opsional. Gunakan `VirtualKeyboard::runSensitive()` untuk password atau input
rahasia. Mode itu menyamarkan teks di OLED dan menolak remote input. Teksnya
tidak masuk prediksi, history, atau log keyboard. Pemanggil tetap bertanggung
jawab atas cara memakai dan menyimpan nilai yang dikembalikan.

Editor membatasi teks ke 1.024 byte. NVS menyimpan enam input terakhir yang
panjangnya maksimal 96 byte per entri, beserta enam penghitung frekuensi.
Pencarian Pico memakai perintah I2C bertag sendiri pada alamat `0x42`. Task
serial C3 mengirim query di luar loop UI dan membaca maksimal tiga hasil.
Pico menghitung rekomendasi di loop utama, di luar callback I2C.
