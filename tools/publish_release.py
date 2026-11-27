#!/usr/bin/env python3
"""
Publishes the v1.0.0 GitHub release and uploads all release assets.
Uses git credentials to obtain the GitHub token.
"""
import subprocess
import json
import urllib.request
import urllib.error
from pathlib import Path

def get_git_token():
    p = subprocess.Popen(
        ["git", "credential", "fill"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True
    )
    out, _ = p.communicate(input="protocol=https\nhost=github.com\n")
    for line in out.splitlines():
        if line.startswith("password="):
            return line[9:]
    raise RuntimeError("Could not retrieve GitHub token from git credentials")

def main():
    root = Path(__file__).resolve().parent.parent
    release_dir = root / "release"
    notes_file = root / "docs" / "releases" / "v1.0.0.md"

    if not notes_file.exists():
        notes_file = root / "RELEASE_NOTES.md"

    body = notes_file.read_text(encoding="utf-8")
    token = get_git_token()

    owner = "v3n0m3n0"
    repo = "Waveshare-ESP32-S3-RLCD-Transit-Board-Module"
    tag = "v1.0.0"
    release_name = "Waveshare ESP32-S3 RLCD Transit Board Module v1.0.0"

    headers = {
        "Authorization": f"Bearer {token}",
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "ReleasePublisher/1.0"
    }

    # 1. Check if release already exists
    req = urllib.request.Request(
        f"https://api.github.com/repos/{owner}/{repo}/releases/tags/{tag}",
        headers=headers
    )
    release = None
    try:
        with urllib.request.urlopen(req) as resp:
            release = json.loads(resp.read().decode("utf-8"))
            print(f"Found existing release ID {release['id']}")
    except urllib.error.HTTPError as e:
        if e.code == 404:
            print("Release does not exist yet. Creating...")
        else:
            raise

    # 2. Create release if not exists
    if not release:
        payload = json.dumps({
            "tag_name": tag,
            "target_commitish": "main",
            "name": release_name,
            "body": body,
            "draft": False,
            "prerelease": False
        }).encode("utf-8")

        create_req = urllib.request.Request(
            f"https://api.github.com/repos/{owner}/{repo}/releases",
            data=payload,
            headers={**headers, "Content-Type": "application/json"},
            method="POST"
        )
        with urllib.request.urlopen(create_req) as resp:
            release = json.loads(resp.read().decode("utf-8"))
            print(f"Created release ID {release['id']}: {release['html_url']}")

    release_id = release["id"]
    upload_url_base = f"https://uploads.github.com/repos/{owner}/{repo}/releases/{release_id}/assets"

    # Get existing assets
    existing_assets = {a["name"]: a["id"] for a in release.get("assets", [])}

    files_to_upload = [
        "rlcd-transit-board-v1.0.0.bin",
        "bootloader.bin",
        "partitions.bin",
        "otadata.bin",
        "flash.ps1",
        "flash.bat",
        "README.md",
        "SHA256SUMS.txt"
    ]

    for fname in files_to_upload:
        fpath = release_dir / fname
        if not fpath.exists():
            print(f"[SKIP] {fname} not found")
            continue

        if fname in existing_assets:
            print(f"Deleting existing asset {fname} (ID {existing_assets[fname]})...")
            del_req = urllib.request.Request(
                f"https://api.github.com/repos/{owner}/{repo}/releases/assets/{existing_assets[fname]}",
                headers=headers,
                method="DELETE"
            )
            urllib.request.urlopen(del_req)

        data = fpath.read_bytes()
        ctype = "application/octet-stream" if fname.endswith(".bin") else "text/plain"
        if fname.endswith(".md"):
            ctype = "text/markdown"

        up_req = urllib.request.Request(
            f"{upload_url_base}?name={fname}",
            data=data,
            headers={**headers, "Content-Type": ctype},
            method="POST"
        )
        with urllib.request.urlopen(up_req) as resp:
            asset = json.loads(resp.read().decode("utf-8"))
            print(f"[OK] Uploaded {fname} ({len(data)} bytes) -> {asset['browser_download_url']}")

    print(f"\nRelease v1.0.0 published successfully: {release['html_url']}")

if __name__ == "__main__":
    main()
