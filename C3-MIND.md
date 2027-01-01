# C3 Mind

Bangun firmware dengan PlatformIO di masing-masing direktori C3OS,
C3RP2040 dan ESP8266C3. Pasang firmware yang sesuai pada setiap papan.
C3 Mind memakai jalur I2C RP2040 dan Serial1 ESP8266 yang sudah ada.
Tidak perlu koneksi internet atau file model.

Buka C3 Mind di launcher. Tekan OK untuk menulis, tahan OK untuk mengirim.
Pada layar jawaban, UP dan DOWN menggulir teks, ACTION keluar.

Masukkan tiap baris secara terpisah.

    ajar rina ayah budi
    ajar budi ibu ani
    ajar ani kota solo
    siapa ibu ayah rina
    kota mama papa rina

Jawaban terakhir menelusuri Rina, Budi, Ani, lalu Solo. Format pengajaran
adalah ajar SUBJEK RELASI NILAI. Gunakan satu kata per kolom. Relasi yang
tersedia adalah ayah, ibu, kota, ibukota, profesi, warna dan fungsi.
Pertanyaan diakhiri subjek. Pakai huruf Latin dan angka tanpa tanda hubung.
Maksimum 8 kata, masing-masing 15 karakter. Ada 32 slot RAM termasuk 9
fakta bawaan. Pengajaran ulang mengganti nilai. Restart menghapus perubahan.

## Cara kerja dan pemeriksaan

Setiap papan melatih perceptron multikelas dengan fitur potongan 2 dan 3
karakter dari contoh di shared/C3Mind.h. Bobot 4096 byte per model.
Perintah ajar memperbarui graf fakta di ESP32-C3 tanpa mengubah bobot.
Kata asing dapat salah diklasifikasikan. Jawaban menampilkan setiap langkah
pencarian relasi agar bisa diperiksa. Model tidak menghasilkan prosa bebas.

Untuk pertanyaan hingga 28 karakter setelah normalisasi, cek indikator
C3 RP 8266. RP dan 8266 muncul hanya bila jawaban diterima. Dua suara
yang sama menang. Bila ada hasil yang hilang atau ketiga suara berbeda,
prediksi C3 menentukan hasil. Pertanyaan lebih panjang diproses di C3.
Perintah ajar hanya diproses di C3.

Untuk pengujian logika pada komputer, jalankan dari akar proyek.

    g++ -std=c++17 shared/MindTest.cpp -o mind-test.exe
    ./mind-test.exe

Uji ini tidak memeriksa komunikasi fisik atau input OLED.
