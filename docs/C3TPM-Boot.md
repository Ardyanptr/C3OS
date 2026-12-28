# C3TPM Development Edition • Phase 1–3

## Provisioning saat boot

Pasang firmware dengan layout partisi C3OS yang sama. Tidak perlu mengunggah filesystem.
Simpan salinan konfigurasi dan data penting sebelum uji pada perangkat.
Jangan hapus NVS, lakukan erase flash, atau ganti filesystem selama provisioning.

1. Setelah OLED menyala, layar **Not provisioned** memberi waktu 2,2 detik
   untuk tekan dan lepas OK. Tanpa input, C3OS masuk development boot.
2. Gunakan UP/DOWN untuk mengubah digit dan OK untuk maju. Masukkan PIN
   C3OS empat digit dari konfigurasi yang sudah ada. ACTION membatalkan.
   Ini memverifikasi PIN lokal pemilik perangkat. Belum ada akun admin terpisah.
3. Periksa layar software key dan backup. OK membuka konfirmasi akhir.
   Tekan UP untuk menyetujui penulisan. Jangan putuskan daya.
4. Tunggu **Enrollment verified**. Pada boot berikutnya, **Ready / software**
   menunjukkan awal ID perangkat. Perintah C3-DOS `EEPROM` menunjukkan ID lengkap.
   Status Ready berarti catatan C3TPM valid. Firmware dan init.lua belum diukur.

Jika konfigurasi PIN tidak ditemukan, setup dibatalkan. Data lama tak dikenal
di luar 4 KiB awal menghalangi migrasi. Periksa isi EEPROM sebelum menentukan
cara migrasi. Jangan mengosongkan EEPROM untuk mengatasi pesan tersebut.

## Penyimpanan

| Rentang | Fungsi |
|---|---|
| 0000–0FFF | Legacy, termasuk log lama dan pengaturan terdahulu |
| 1000–11FF | Tabel partisi terautentikasi |
| 1200–13FF | Identitas acak 128 bit |
| 1400–23FF | Versi kebijakan development |
| 2400–2BFF | Cadangan PCR |
| 2C00–4BFF | Cadangan sealed storage |
| 4C00–53FF | Cadangan autentikasi |
| 5400–63FF | Settings, rotasi 32 slot |
| 6400–73FF | Record recovery lama |
| 7400–7FFF | Scratch C3-DOS |

Tabel dibaca dari EEPROM setelah verifikasi. Header dan Legacy memiliki lokasi
tetap. Tidak ada editor untuk memindahkan partisi yang sudah berisi data.
WRITE EEPROM dan FLASH EEPROM hanya dapat mengubah scratch setelah provisioning.
BIOS EEPROM Test hanya membandingkan dua hasil baca. Settings menahan salinan
di RAM dan mengabaikan penulisan identik. Sebelum provisioning, penulisan baru
hanya memakai blok kosong di area legacy yang sesuai.

Backup mentah 32 KiB disimpan di `/c3tpm-pre-v1.bin` pada LittleFS internal.
Backup tidak dienkripsi dan berada di board yang sama. Jaga kerahasiaannya.
Snapshot yang sudah ada tidak ditimpa. Jika isi snapshot berbeda sebelum
provisioning pertama, proses berhenti. NVS menyimpan kunci software, ID,
HMAC backup dan status transaksi. Jika daya hilang setelah pencatatan intent,
boot berikutnya menawarkan resume dengan PIN dan konfirmasi ulang. Resume
memeriksa HMAC backup dan membandingkan area EEPROM di luar slot enrollment.

Tanpa anchor NVS, EEPROM yang tidak merespons menampilkan peringatan dan
development boot berjalan tanpa penyimpanan eksternal. Bila anchor sudah ada
dan chip hilang, boot berhenti. Metadata yang gagal divalidasi juga menghentikan
boot. OK mengulang boot setelah masalah ditangani. Tidak ada reset otomatis.
Jika NVS dan EEPROM sama-sama dihapus, sistem tidak bisa mendeteksi riwayat
provisioning. Simpan firmware dan data board lama untuk pemulihan manual.

## Pengujian

Dari root C3OS, kompilasi `tools/test_c3tpm.cpp` dengan G++ C++17 dan
include path `src`, lalu jalankan hasilnya. Simulasi menyuntikkan kegagalan
pada tiap posisi penulisan record dan menguji pengulangan enrollment.
Media dan MAC pada host adalah pengganti untuk menguji alur logika. Pada
perangkat, self-test HMAC-SHA256 berjalan sebelum pemeriksaan EEPROM.

Verifikasi pada board uji mencakup boot tanpa input, PIN salah, batal sebelum
konfirmasi, migrasi Settings, restart dengan ID tetap, dan deteksi chip hilang.
Pengujian pemadaman fisik hanya sesuai untuk board dengan backup terpisah.

Provider software tidak memberikan proteksi hardware terhadap penggantian
firmware atau akses fisik ke flash. Tidak ada perubahan eFuse, Secure Boot,
Flash Encryption, PCR, sealed storage, autentikasi pengguna baru, atau Prism.
