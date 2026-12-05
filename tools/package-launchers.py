"""Build public platform downloads from the allowlisted source kit and Race Room JAR."""
import argparse
import gzip
import io
from pathlib import Path
import subprocess
import tarfile
import tempfile
import zipfile


def write_archive(path, files):
    temporary = path.with_name(path.name + ".tmp")
    if path.suffix == ".zip":
        with zipfile.ZipFile(temporary, "w") as archive:
            for name, (data, mode) in sorted(files.items()):
                item = zipfile.ZipInfo(name)
                item.external_attr = (0o100000 | mode) << 16
                archive.writestr(item, data, zipfile.ZIP_DEFLATED)
    else:
        with temporary.open("wb") as raw, gzip.GzipFile(filename="", fileobj=raw, mode="wb", mtime=0) as gz:
            with tarfile.open(fileobj=gz, mode="w|") as archive:
                for name, (data, mode) in sorted(files.items()):
                    member = tarfile.TarInfo(name)
                    member.mode = mode
                    member.size = len(data)
                    archive.addfile(member, io.BytesIO(data))
    temporary.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_kit", type=Path)
    parser.add_argument("room_jar", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    files = {}
    with tarfile.open(args.source_kit) as archive:
        for member in archive:
            if not member.isfile() or not member.name.startswith("vita-tools/"):
                raise ValueError(f"Unexpected source-kit entry: {member.name}")
            files[member.name] = (archive.extractfile(member).read(), member.mode)
    windows = files.pop("vita-tools/Build for Vita (Windows).cmd")[0]
    def batch(data):
        return data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    write_archive(args.output / "vr-vita-builder-windows.zip",
                  {**files, "vita-tools/Build for Vita.cmd": (batch(windows), 0o644)})
    with tempfile.TemporaryDirectory(dir=args.output) as tmp:
        src = Path(tmp) / "launcher.c"
        binary = Path(tmp) / "launcher"
        src.write_bytes(files["vita-tools/tools/vita-builder-launcher.c"][0])
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror", "-no-pie", "-s",
                        "-o", str(binary), str(src)], check=True)
        launcher = (binary.read_bytes(), 0o755)
    write_archive(args.output / "vr-vita-builder-linux.tar.gz",
                  {**files, "vita-tools/Build for Vita": launcher})
    room = {"VR Race Room/vr-race-room.jar": (args.room_jar.read_bytes(), 0o644),
            "VR Race Room/LICENSE": files["vita-tools/LICENSE"],
            "VR Race Room/README.md": files["vita-tools/native/race-room/README.md"]}
    desktop = "vita-tools/native/race-room/desktop/"
    write_archive(args.output / "vr-race-room-linux.tar.gz",
                  {**room, "VR Race Room/Open Race Room": launcher,
                   "VR Race Room/race-room.sh": files[desktop + "race-room.sh"]})
    write_archive(args.output / "vr-race-room-windows.zip",
                  {**room, "VR Race Room/Open Race Room.cmd": (batch(files[desktop + "Open Race Room.cmd"][0]), 0o644)})


if __name__ == "__main__":
    main()
