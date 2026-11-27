param(
    [string]$Port,
    [int]$Baud = 921600,
    [switch]$Standalone
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path

# 1. Detect COM port if not specified
if (-not $Port) {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object -Unique
    if ($ports.Count -eq 1) {
        $Port = $ports[0]
        Write-Host "[*] Auto-detected COM port: $Port" -ForegroundColor Cyan
    } else {
        Write-Host "Available COM ports: $($ports -join ', ')" -ForegroundColor Yellow
        $Port = Read-Host "Enter COM port (e.g. COM11)"
    }
}

if (-not $Port) {
    Write-Error "No COM port provided."
    exit 1
}

# 2. Locate Python / esptool
$pythonExe = "python"
if (Get-Command "C:\Users\KB\.platformio\penv\Scripts\python.exe" -ErrorAction SilentlyContinue) {
    $pythonExe = "C:\Users\KB\.platformio\penv\Scripts\python.exe"
}

$appBin = Get-ChildItem -Path $scriptDir -Filter "rlcd-transit-board-*.bin" | Select-Object -First 1
if (-not $appBin) {
    Write-Error "Release binary rlcd-transit-board-*.bin not found in $scriptDir"
    exit 1
}

Write-Host "=== Flashing Waveshare ESP32-S3 RLCD Transit Board Module to $Port ===" -ForegroundColor Green

if ($Standalone) {
    Write-Host "[*] Flashing as Standalone Application into app0 (0x10000) ..." -ForegroundColor Yellow
    $bootBin = Join-Path $scriptDir "bootloader.bin"
    $partBin = Join-Path $scriptDir "partitions.bin"
    $otaBin  = Join-Path $scriptDir "otadata.bin"

    if (-not ((Test-Path $bootBin) -and (Test-Path $partBin) -and (Test-Path $otaBin))) {
        Write-Error "Missing bootloader, partitions, or otadata binary in $scriptDir for standalone flash."
        exit 1
    }

    & $pythonExe -m esptool --chip esp32s3 --port $Port --baud $Baud `
        --before default-reset --after watchdog-reset write_flash `
        --flash_mode qio --flash_size 16MB --flash_freq 80m `
        0x0 "$bootBin" `
        0x8000 "$partBin" `
        0xe000 "$otaBin" `
        0x10000 "$($appBin.FullName)"
} else {
    Write-Host "[*] Flashing into MultiBoot Guest Partition app1 (0x390000) ..." -ForegroundColor Cyan
    Write-Host "[*] (Preserving MultiBoot Loader in app0 and NVS settings) ..." -ForegroundColor Gray

    & $pythonExe -m esptool --chip esp32s3 --port $Port --baud $Baud `
        --before default-reset --after watchdog-reset write_flash `
        --flash_mode qio --flash_size 16MB --flash_freq 80m `
        0x390000 "$($appBin.FullName)"
}

if ($LASTEXITCODE -eq 0) {
    Write-Host "`n[SUCCESS] Transit Board Module flashed successfully to $Port!" -ForegroundColor Green
    Write-Host "Tip: To boot into Transit Board, launch it from the MultiBoot menu or power cycle." -ForegroundColor Yellow
} else {
    Write-Error "Flashing failed with exit code $LASTEXITCODE"
}
