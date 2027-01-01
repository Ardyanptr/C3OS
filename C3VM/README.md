# C3VM Lite v1.0

ESP32-C3 mengelola OLED, tombol dan LittleFS. Pico menjalankan satu CPU RV32I
dengan 16 KiB RAM dan maksimal 64 instruksi per putaran loop utama. Komunikasi
memakai Wire1 pada Pico dan bus I2C C3EC yang sudah ada di alamat 0x42.

## Memasang dan menguji

1. Build dari root dengan `pio run -d C3RP2040` dan `pio run -d C3OS`.
   Pasang firmware Pico lebih dahulu lewat BOOTSEL dengan
   `C3RP2040/.pio/build/pico/firmware.uf2`. Gunakan Upload firmware PlatformIO
   untuk target ESP32-C3 dengan tabel partisi existing. Hindari erase flash
   dan Upload Filesystem Image agar isi LittleFS tetap ada.
2. Buka **C3VM Lite → Load Program → + Install samples**. C3OS membuat
   folder `/c3vm` dan hanya menyalin file yang belum ada. Nama yang sudah ada
   dilewati, termasuk bila isinya berbeda. Bila penyimpanan penuh, kosongkan
   ruang secara manual dan ulangi. Tidak ada format otomatis.
3. Pilih **hello.bin**, tekan OK setelah transfer, lalu **Start / Resume VM**.
   Buka **Guest Output**. Teks yang diharapkan adalah `Hello, C3VM!`.
   Di **VM Monitor** periksa HALTED, PC 0x20 dan 71 instruksi.
4. Muat **minios.bin**, jalankan, lalu buka output. Amati pesan `msg 0`,
   `msg 1` dan seterusnya. Jika sudah berjalan lama, pesan boot mungkin sudah
   tergeser. Di monitor tunggu minimal dua sampel untuk IPS. Pilih **Stop VM**
   dan periksa bahwa hitungan berhenti. Resume harus melanjutkan hitungan.
5. Coba **vmloop.bin** sambil memeriksa navigasi OLED dan perintah Stop.
   Coba boot tanpa Pico dan pastikan ACTION tetap membawa pengguna kembali.
   Uji juga tombol dan I2C saat mentransfer file 16 KiB pada perangkat.

UP dan DOWN menggeser pilihan atau menggulir isi. OK memilih. ACTION singkat
kembali satu tingkat atau membatalkan transfer. Exit menutup aplikasi host.
VM yang masih berjalan tetap hidup di Pico. Hentikan sebelum mengganti program.
STOPPED dapat dilanjutkan. HALTED dan FAULT perlu memuat ulang program.
Transfer baru mengganti isi RAM lama mulai paket pertama. Jika terputus,
ulangi dari awal. Nama file merupakan catatan loader di ESP32-C3 dan dapat
hilang setelah ESP32-C3 restart.

## Diagnostik USB

Gunakan 115200 baud. Tutup Serial Monitor pada port target sebelum upload.
Periksa nomor port sesudah reset karena Windows bisa menetapkan nomor baru.

- ESP32-C3 mencatat tahap boot, HELLO, kecepatan bus, pemeriksaan VM_STATUS,
  menu, nama file, byte yang sudah dikonfirmasi, waktu transfer, PC dan fault.
  HELLO berulang sekitar 15 detik sekali jika link stabil. Log TX rc berarti
  Wire.endTransmission gagal. RX bytes menunjukkan jumlah byte yang kembali.
  CRC, sequence dan opcode memeriksa isi balasan. Fallback menandai percobaan
  ulang pada 100 kHz dengan perintah baca saja.
- Di Pico, kirim `status` diikuti Enter untuk melihat jumlah HELLO, balasan
  yang dikirim ke Wire, permintaan VM valid, frame invalid dan keadaan CPU.
  Angka replies tidak menjamin paket sampai di ESP32. Gunakan `history`
  untuk memeriksa heartbeat dan `cache` untuk statistik MemFusion.
- Log otomatis Pico mengambil sampel perubahan fase dari loop utama.
  Fase yang sangat singkat bisa terlewat. Gunakan `status` untuk snapshot.
  Output guest tetap dibaca melalui OLED. Log serial hanya memuat jumlah byte.

## Guest

Semua contoh berasal dari [guest](guest/). Dari root jalankan

```sh
python C3VM/guest/build.py
python C3VM/test.py
```

Build memakai Python 3 dan toolchain GCC RISC-V dari PlatformIO
`~/.platformio/packages/toolchain-riscv32-esp/bin/riscv32-esp-elf-`.
Atur variabel lingkungan `RISCV_PREFIX` untuk memakai prefix lain, misalnya
`riscv64-unknown-elf-` yang mendukung RV32I dan ILP32. Script memanggil
GCC dengan [guest.ld](guest/guest.ld) lalu objcopy untuk membuat raw binary.
Hasilnya ada di `C3OS/data/c3vm` dan header C3VMSamples.h untuk pemasangan
standalone. Build ulang firmware C3OS bila contoh berubah. Tes di komputer
memerlukan G++17. Tes membandingkan file dengan salinan tertanam, menjalankan
binary melalui emulator dan menguji I2C, LittleFS, tombol dan OLED simulasi.

| File | Perilaku |
|---|---|
| hello.bin | Mencetak Hello, C3VM! lalu EBREAK |
| counter.bin | Mengulang angka 0 sampai 9 dengan jeda loop |
| vmtest.bin | Menjumlahkan 3 + 2 + 1. HALTED, PC 0x14, 12 instruksi dan x2 bernilai 6 |
| vmloop.bin | Melompat ke PC 0 terus-menerus untuk menguji stop dan resume |
| minios.bin | Kernel kooperatif dengan dua tugas, stack terpisah dan kotak pesan |

[MiniOS](guest/minios.c) berjalan sepenuhnya di dalam guest. [boot.S](guest/boot.S)
menyiapkan stack kernel dan menyimpan serta memulihkan SP, RA, s0 sampai s11
saat berpindah konteks. Scheduler menjalankan tugas yang sudah waktunya bangun.
Produsen mengirim angka melalui mailbox. Tugas terminal mengambil dan mencetak
angka. Keduanya menyerahkan CPU saat tidur. Tick berasal dari loop instruksi
guest sehingga durasi bergantung pada kecepatan emulasi. Kernel memakai satu
ruang alamat tanpa proteksi antar tugas, preemption, shell atau filesystem.

## Antarmuka

- Raw little-endian mulai dari PC 0. Ukuran 1 sampai 16384 byte termasuk data.
  RAM di luar image diisi nol. Siapkan SP sendiri bila perlu. Gunakan
  `-march=rv32i -mabi=ilp32` dan subset yang didukung. EBREAK menghentikan VM.
- Console menerima SB ke alamat 0x10000000. Gunakan ASCII dan LF. Akses lain
  tetap mengikuti pemeriksaan batas dan alignment RAM.
- VM_OUTPUT memakai 0xCB dengan frame C3EC yang sama. Request.offset berisi
  posisi byte absolut, length nol. Empat byte pertama Reply.data memuat posisi
  awal aktual little-endian, diikuti maksimal delapan byte teks. Reply.length
  mencakup posisi. Membaca ulang tidak menghapus data. Pico menyimpan 255 byte
  terakhir pada ring 256 byte. Tampilan menandai gap jika teks lama tergeser.
  Halaman Guest Output menyimpan hingga 16 baris lokal dan membaca ulang ring
  saat dibuka. Monitor mengambil sampel setiap sekitar 400 ms. Penghitung
  instruksi 32-bit mencakup EBREAK dan tidak menghitung instruksi yang fault.
