# Release Policy

1. **Versioning:** Semantic Versioning (`MAJOR.MINOR.PATCH`) tracked in `version.txt`.
2. **Build Verification:** Every release must compile cleanly via `pio run -e esp32-s3-rlcd-transit-board` with zero errors.
3. **Artifact Staging:** `tools/build_release.py` stages `rlcd-transit-board-v<ver>.bin`, `bootloader.bin`, `partitions.bin`, `otadata.bin`, and generates `release/SHA256SUMS.txt`.
4. **GitHub Publishing:** `tools/publish_release.py` creates the `v<ver>` tag/release and uploads all staged assets.
