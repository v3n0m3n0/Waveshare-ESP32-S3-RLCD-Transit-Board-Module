#!/usr/bin/env python3
"""
Automated release builder for Waveshare ESP32-S3 RLCD Transit Board Module.
Extracts build artifacts from PlatformIO, stages release binaries, and generates SHA256 checksums.
"""
import os
import pathlib
import sys
import subprocess
import hashlib
import struct
import zlib

def main():
    repo_dir = pathlib.Path(__file__).resolve().parent.parent
    os.chdir(repo_dir)
    print(f"[*] Repository directory: {repo_dir}")

    ver_file = repo_dir / "version.txt"
    if not ver_file.exists():
        sys.exit("Error: version.txt not found")
    ver = ver_file.read_text(encoding="utf-8").strip()
    print(f"[*] Packaging Release v{ver}")

    build_dir = repo_dir / ".pio" / "build" / "esp32-s3-rlcd-transit-board"
    release_dir = repo_dir / "release"
    release_dir.mkdir(exist_ok=True)

    bootloader = build_dir / "bootloader.bin"
    partitions = build_dir / "partitions.bin"
    firmware = build_dir / "firmware.bin"

    # 1. Compile with PlatformIO if binaries do not exist or --clean requested
    if "--clean" in sys.argv or not (bootloader.exists() and partitions.exists() and firmware.exists()):
        pio_exe = r"C:\Users\KB\.platformio\penv\Scripts\pio.exe"
        if not pathlib.Path(pio_exe).exists():
            pio_exe = "pio"
        print("[*] Running PlatformIO compilation...")
        cmd = [pio_exe, "run", "-e", "esp32-s3-rlcd-transit-board"]
        subprocess.run(cmd, check=True)

    if not (bootloader.exists() and partitions.exists() and firmware.exists()):
        sys.exit("Error: Build artifacts missing in .pio/build/")

    # 2. Generate standard otadata.bin (8192 bytes, initial boot partition app0)
    otadata_path = release_dir / "otadata.bin"
    ota_seq = 1
    entry = struct.pack("<I20sII", ota_seq, b"", 0, 0)
    crc = zlib.crc32(entry[:28]) & 0xFFFFFFFF
    entry = struct.pack("<I20sII", ota_seq, b"", 0, crc)
    sector0 = entry + b"\xFF" * (4096 - len(entry))
    sector1 = b"\xFF" * 4096
    otadata_path.write_bytes(sector0 + sector1)
    print(f"[*] Generated otadata.bin ({len(sector0 + sector1)} B)")

    # 3. Copy binaries to release/
    dest_boot = release_dir / "bootloader.bin"
    dest_part = release_dir / "partitions.bin"
    dest_app = release_dir / f"rlcd-transit-board-v{ver}.bin"
    dest_boot.write_bytes(bootloader.read_bytes())
    dest_part.write_bytes(partitions.read_bytes())
    dest_app.write_bytes(firmware.read_bytes())
    print(f"[*] Staged bootloader, partitions, and {dest_app.name} ({dest_app.stat().st_size} bytes)")

    # 4. Generate SHA256SUMS.txt
    print("[*] Generating SHA256SUMS.txt ...")
    manifest_lines = []
    files_to_hash = sorted([
        f for f in release_dir.iterdir()
        if f.is_file() and f.name != "SHA256SUMS.txt"
    ])

    for f in files_to_hash:
        h = hashlib.sha256(f.read_bytes()).hexdigest()
        manifest_lines.append(f"{h}  {f.name}")
        print(f"    {h[:12]}...  {f.name}")

    sha_path = release_dir / "SHA256SUMS.txt"
    sha_path.write_text("\n".join(manifest_lines) + "\n", encoding="utf-8")
    print(f"[OK] SHA256SUMS.txt successfully generated ({len(files_to_hash)} files).")
    print(f"[DONE] Release packaging for v{ver} complete!")

if __name__ == "__main__":
    main()
