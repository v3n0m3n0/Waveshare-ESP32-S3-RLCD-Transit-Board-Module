# Prebuilt Release Binaries (`v1.0.0`)

This directory contains the production release artifacts for **Waveshare ESP32-S3 RLCD Transit Board Module (`v1.0.0`)**, including automated Windows flashing scripts and SHA-256 integrity checksums.

---

## Package Contents

| File | Offset | Description |
|---|---|---|
| `rlcd-transit-board-v1.0.0.bin` | `0x390000` (or MicroSD) | MultiBoot guest application binary for partition `app1`. |
| `bootloader.bin` | `0x0` | ESP32-S3 secondary bootloader (for optional standalone flashing). |
| `partitions.bin` | `0x8000` | 16 MB Dual-OTA partition table binary. |
| `otadata.bin` | `0xE000` | Initial OTA data structure. |
| `flash.ps1` / `flash.bat` | — | Automated Windows flashing script with watchdog-reset support. |
| `SHA256SUMS.txt` | — | SHA-256 cryptographic checksums for all release assets. |

---

## Deployment Options

### Option A: MicroSD Card via MultiBoot Loader (Recommended)
1. Copy `rlcd-transit-board-v1.0.0.bin` to `/firmware/rlcd-transit-board.bin` on your FAT32 MicroSD card.
2. Insert into the Waveshare board and select the module from the launcher menu.
*(Alternatively, upload it directly via the MultiBoot Web Device Hub).*

### Option B: Direct USB Flashing into `app1` (Dual-Boot with MultiBoot Loader)
```powershell
.\flash.ps1 -Port COM11
```
*(Writes directly to `0x390000` without overwriting the MultiBoot Loader in `app0`).*

### Option C: Standalone Flash (Single App in `app0`)
```powershell
.\flash.ps1 -Port COM11 -Standalone
```
