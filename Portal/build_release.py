"""Package Ventus Windows client binaries and generate SHA-256 update manifest.

Excludes copyrighted 2007 `content/` assets so users supply their own `content/`
folder while VentusInstaller.exe handles one-click download, SHA-256 verification,
extraction, protocol registration, shortcuts, and updates.
"""

import datetime
import hashlib
import json
import shutil
import subprocess
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = REPO_ROOT / "build"
OUT_DIR = REPO_ROOT / "Portal" / "downloads"

CLIENT_FILES = [
    "Ventus.exe",
    "VentusStudio.exe",
    "OpenAL32.dll",
    "rgmain.dll",
    "rgpar.dll",
    "Qt6Core.dll",
    "Qt6Core5Compat.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "ReflectionMetadata.xml",
    "copyrights.txt",
]

CLIENT_DIRS = [
    "platforms",
    "imageformats",
    "styles",
]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def get_git_short_sha() -> str:
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=str(REPO_ROOT),
            text=True,
            stderr=subprocess.DEVNULL,
        ).strip()
        return out or "dev"
    except Exception:
        return "dev"


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    zip_path = OUT_DIR / "ventus-client.zip"
    manager_src = BUILD_DIR / "VentusManager.exe"
    manager_dst = OUT_DIR / "VentusManager.exe"

    if not manager_src.is_file():
        raise FileNotFoundError(f"Missing {manager_src}; build target 'installer' first.")

    shutil.copy2(manager_src, manager_dst)

    file_hashes = {}
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for name in CLIENT_FILES:
            src = BUILD_DIR / name
            if not src.is_file():
                raise FileNotFoundError(f"Missing required runtime file: {src}")
            zf.write(src, arcname=name)
            file_hashes[name] = sha256_file(src)

        for dname in CLIENT_DIRS:
            dpath = BUILD_DIR / dname
            if not dpath.is_dir():
                continue
            for f in sorted(dpath.rglob("*")):
                if f.is_file():
                    rel = f.relative_to(BUILD_DIR).as_posix()
                    zf.write(f, arcname=rel)
                    file_hashes[rel] = sha256_file(f)

    git_sha = get_git_short_sha()
    zip_sha = sha256_file(zip_path)
    version = f"0.3.676-{git_sha}-{zip_sha[:8]}"
    manifest = {
        "version": version,
        "updated_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "download_url": "/downloads/ventus-client.zip",
        "sha256": zip_sha,
        "size": zip_path.stat().st_size,
        "manager_url": "/downloads/VentusManager.exe",
        "manager_sha256": sha256_file(manager_dst),
        "manager_size": manager_dst.stat().st_size,
        "installer_url": "/downloads/VentusManager.exe",
        "installer_sha256": sha256_file(manager_dst),
        "installer_size": manager_dst.stat().st_size,
        "files": file_hashes,
    }
    manifest_path = OUT_DIR / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    print(f"[OK] Built release {version}")
    print(f"     ventus-client.zip : {zip_path.stat().st_size / (1024*1024):.2f} MB (sha256={manifest['sha256'][:16]}...)")
    print(f"     VentusManager.exe : {manager_dst.stat().st_size / 1024:.1f} KB (sha256={manifest['manager_sha256'][:16]}...)")
    print(f"     Files hashed      : {len(file_hashes)}")


if __name__ == "__main__":
    main()
