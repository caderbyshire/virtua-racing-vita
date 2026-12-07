#!/usr/bin/env python3
"""Package the three ROM-free players using an explicit list of public assets."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tarfile
import tempfile
import zipfile
from credits import player_credits

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "builds/linked-ports"
SOURCE = BUILD / "source"
DOWNLOADS = BUILD / "downloads"
LIBRARIES = {
    "libSDL3.so.0": None, "libfreetype.so.6": "libfreetype6", "libz.so.1": "zlib1g",
    "libpng16.so.16": "libpng16-16", "libbz2.so.1.0": "libbz2-1.0",
    "libbrotlidec.so.1": "libbrotli1", "libbrotlicommon.so.1": "libbrotli1",
}
PROGRAMS = {"vr-native": "Virtua Racing Linked", "rom-builder": "Build from ROMs",
            "wheel-setup": "Steering Wheel Setup"}


def copy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def desktop(platform, binaries, sysroot):
    windows = platform == "Windows"
    ext = ".exe" if windows else ""
    archive = DOWNLOADS / ("VR-Linked-" + platform + "-x86_64" + (".zip" if windows else ".tar.gz"))
    with tempfile.TemporaryDirectory(dir=BUILD / "tmp") as temp:
        kit = Path(temp) / "VR Linked"
        for program, name in PROGRAMS.items():
            copy(binaries / (program + ext), kit / (name + ext))
        for pattern in ("fonts/*.ttf", "fonts/OFL.txt", "ui/*.rml", "ui/*.rcss",
                        "games/vr/vr_map.txt", "games/vr/icon/icon.png"):
            for asset in (SOURCE / "assets").glob(pattern):
                copy(asset, kit / asset.relative_to(SOURCE))
        copy(ROOT / "release/ports/PLAY.txt", kit / "Read me.txt")
        (kit / "Credits.txt").write_text(player_credits(SOURCE), encoding="utf-8")
        copy(SOURCE / "LICENSE", kit / "licenses/Model1.txt")
        copy(SOURCE / "build/LICENSES.txt", kit / "licenses/Third party.txt")
        (kit / "portable.txt").touch()
        (kit / "roms").mkdir()
        (kit / "roms/Place your archives here.txt").write_text("Place vr.zip and model1io.zip here and open Build from ROMs.\n")
        if windows:
            copy(BUILD / "windows-deps/bin/SDL3.dll", kit / "SDL3.dll")
            copy(sysroot / "usr/share/doc/zlib1g/copyright", kit / "licenses/zlib.txt")
            for name in ("mingw-runtime", "mingw-w64", "mingw-authors", "winpthreads", "gcc-runtime-exception", "gcc-gpl3"):
                copy(ROOT / "release/ports/notices" / (name + ".txt"), kit / "licenses" / (name + ".txt"))
        else:
            for soname, package in LIBRARIES.items():
                locations = [sysroot / path / "x86_64-linux-gnu" / soname for path in ("usr/lib", "lib")]
                copy(next(path for path in locations if path.is_file()), kit / "lib" / soname)
                if package:
                    copy(sysroot / "usr/share/doc" / package / "copyright", kit / "licenses" / (package + ".txt"))
        stage = archive.with_suffix(archive.suffix + ".new")
        if windows:
            with zipfile.ZipFile(stage, "w", zipfile.ZIP_DEFLATED) as out:
                for item in sorted(kit.rglob("*")):
                    if item.is_file():
                        out.write(item, item.relative_to(kit.parent))
        else:
            with tarfile.open(stage, "w:gz", compresslevel=6) as out:
                out.add(kit, arcname=kit.name)
        stage.replace(archive)
    return archive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--linux-bin", type=Path, default=BUILD / "portable-bin")
    parser.add_argument("--sysroot", type=Path, default=BUILD / "sysroot")
    args = parser.parse_args()
    DOWNLOADS.mkdir(parents=True, exist_ok=True)
    apk = DOWNLOADS / "VR-Linked-Android.apk"
    copy(BUILD / "Android/VR Linked.apk", apk)
    files = [apk, desktop("Linux", args.linux_bin, args.sysroot),
             desktop("Windows", BUILD / "windows-bin", args.sysroot)]
    (DOWNLOADS / "SHA256SUMS").write_text("".join(
        f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n" for path in files))
    for path in files:
        print(path)


if __name__ == "__main__":
    main()
