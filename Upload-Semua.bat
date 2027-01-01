@echo off
setlocal
set "C3_UPLOADER=%~f0"
powershell.exe -NoProfile -Command "$src = [IO.File]::ReadAllText($env:C3_UPLOADER); & ([scriptblock]::Create(($src -split '::POWERSHELL::', 3)[2]))"
set "result=%errorlevel%"
if defined C3_PUBLISH_BOARDS exit /b %result%
echo.
echo Tekan Enter untuk menutup.
set /p "finish="
exit /b %result%
::POWERSHELL::
$ErrorActionPreference = 'Stop'

function Invoke-BoardBuild($Project, $Environment, [switch]$Upload) {
    $arguments = @('run', '-d', (Join-Path $root $Project), '-e', $Environment)
    if ($Upload) { $arguments += @('-t', 'upload') }
    if ($Upload -and $direct) {
        $port = if ($Project -eq 'C3OS') { $env:C3_PORT_1 } else { $env:C3_PORT_2 }
        if ($port -notmatch '^COM[1-9][0-9]*$') { throw "Port $Project tidak valid" }
        $arguments += @('--upload-port', $port)
    }
    & $pio @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "PlatformIO gagal pada $Project (kode $LASTEXITCODE). Tahap berikutnya dibatalkan."
    }
}

function Get-PicoDrive {
    foreach ($drive in [IO.DriveInfo]::GetDrives()) {
        if (!$drive.IsReady -or $drive.VolumeLabel -ne 'RPI-RP2') { continue }
        $info = Join-Path $drive.Name 'INFO_UF2.TXT'
        if ((Test-Path -LiteralPath $info) -and
            (Select-String -LiteralPath $info -Pattern '^Board-ID:\s*RPI-RP2(?:-|\s|$)' -Quiet)) {
            $drive.Name
        }
    }
}

function Start-C3Upload {
    $root = Split-Path -Parent $env:C3_UPLOADER
    Set-Location -LiteralPath $root
    $pio = Join-Path $HOME '.platformio\penv\Scripts\pio.exe'
    if (!(Test-Path -LiteralPath $pio)) {
        $pio = (Get-Command pio.exe -CommandType Application -ErrorAction Stop).Source
    }

    $direct = $env:C3_DIRECT_UPLOAD -eq '1'
    if ($direct) {
        $choice = $env:C3_PUBLISH_BOARDS
        if ($choice -notin @('1','2','3','12','13','23','123')) { throw 'Pilihan USB tidak valid' }
        if ($choice.Contains('3') -and @(Get-PicoDrive).Count -ne 1) {
            throw 'Sambungkan tepat satu Pico dalam mode BOOTSEL sebelum upload.'
        }
    } elseif ($env:C3_PUBLISH_BOARDS -in @('2','3','23')) {
        $choice = $env:C3_PUBLISH_BOARDS
        $first = if ($choice.StartsWith('2')) { 'ESP8266' } else { 'RP2040 dalam mode BOOTSEL' }
        Read-Host "Sambungkan hanya $first lalu tekan Enter" | Out-Null
    } else {
        Write-Host 'Pilih board yang mau di-upload' -ForegroundColor Cyan
        Write-Host '  1  ESP32-C3'
        Write-Host '  2  ESP8266'
        Write-Host '  3  RP2040 (tahan BOOTSEL saat menyambungkan USB, lalu lepaskan)'
        Write-Host '  A  Semua board       Q  Batal'
        Write-Host 'Sambungkan hanya board pertama. Urutan selalu 1, 2, 3.'
        while ($true) {
            $choice = (Read-Host 'Pilih satu atau beberapa nomor (contoh 1,3)').Trim()
            if ($choice -eq 'Q') { return }
            if ($choice -eq 'A') { $choice = '123' }
            if ($choice -match '^[123](?:[ ,]*[123])*$') { break }
            Write-Warning 'Masukkan nomor 1 sampai 3, A atau Q.'
        }
    }
    $names = @('', 'ESP32-C3', 'ESP8266', 'RP2040')
    $selected = @(1..3 | Where-Object { $choice.Contains([string]$_) })
    $step = 0
    foreach ($id in $selected) {
        if (!$direct -and $step -gt 0) {
            $hint = if ($id -eq 3) {
                'tahan BOOTSEL saat menyambungkan RP2040, lalu lepaskan'
            } else { 'sambungkan ESP8266' }
            Read-Host "Lepas $previous, $hint dan tekan Enter" | Out-Null
        }
        $step++
        Write-Host "[$step/$($selected.Count)] Upload $($names[$id])" -ForegroundColor Cyan
        switch ($id) {
            1 { Invoke-BoardBuild C3OS esp32-c3-devkitc-02 -Upload }
            2 { Invoke-BoardBuild ESP8266C3 esp12e -Upload }
            3 { Install-PicoFirmware }
        }
        $previous = $names[$id]
    }
    Write-Host "Selesai. Board yang diproses: $($names[$selected] -join ', ')" -ForegroundColor Green
}

function Install-PicoFirmware {
    Invoke-BoardBuild C3RP2040 pico
    $uf2 = Join-Path $root 'C3RP2040\.pio\build\pico\firmware.uf2'
    if (!(Test-Path -LiteralPath $uf2 -PathType Leaf) -or (Get-Item -LiteralPath $uf2).Length -eq 0) {
        throw 'Build selesai tetapi firmware.uf2 tidak ditemukan atau kosong.'
    }
    while ($true) {
        $targets = @(Get-PicoDrive)
        if ($targets.Count -eq 1) { break }
        if ($direct) { throw "Drive Pico BOOTSEL tidak tersedia atau lebih dari satu." }
        Write-Warning "Terdeteksi $($targets.Count) drive RP2040. Sambungkan tepat satu RP2040 dalam mode BOOTSEL."
        if ((Read-Host 'Enter untuk cek lagi, Q untuk batal') -eq 'q') { throw 'Dibatalkan.' }
    }
    Write-Host "Menyalin firmware.uf2 ke $($targets[0])"
    Copy-Item -LiteralPath $uf2 -Destination (Join-Path $targets[0] 'firmware.uf2') -ErrorAction Stop
    Write-Host 'UF2 telah disalin. RP2040 akan restart otomatis.' -ForegroundColor Green
}

try { Start-C3Upload } catch {
    Write-Host "GAGAL: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
exit 0
