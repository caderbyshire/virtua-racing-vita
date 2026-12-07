"""Assemble the project acknowledgements and upstream notices for distribution."""
import argparse
from pathlib import Path
import re
import zipfile


ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT if (ROOT / "CREDITS.md").is_file() else ROOT / "release/vita"
NOTICES = ROOT / "release/ports/notices"


def project_credits():
    credits = (PORT / "CREDITS.md").read_text(encoding="utf-8")
    public = "https://github.com/caderbyshire/virtua-racing-vita/blob/main/"
    return re.sub(r'\[([^\]]+)\]\((?!https?://)([^)]+)\)', rf'[\1]({public}\2)', credits)


def player_credits(source):
    sections = [project_credits()]
    for title, path in (
        ("Virtua Racing Linked port licence", PORT / "LICENSE"),
        ("Colour matrices by Dan Mons", NOTICES / "colour-matrices.txt"),
        ("VF3 Recomp colour shader by Mr Finster", NOTICES / "vf3-recomp.txt"),
        ("MAME contributor inventory", source / "third_party/mame/README.md"),
        ("SoftFloat by John R. Hauser", source / "third_party/musashi/softfloat/README.txt"),
    ):
        sections.append(f"{title}\n\n{path.read_text(encoding='utf-8')}")
    return "\n\n".join(sections)


def vita_credits(archive):
    source = ROOT / "reference/model1-recomps"
    files = {
        "CREDITS.txt": project_credits().encode(),
        "port.txt": (PORT / "LICENSE").read_bytes(),
        "model1.txt": (source / "LICENSE").read_bytes(),
        "mame-bsd.txt": ((ROOT / "licenses/mame-bsd.txt") if PORT == ROOT else PORT / "mame-bsd.txt").read_bytes(),
        "libvita2d.txt": (ROOT / "native/arcade/shaders/LICENSE").read_bytes(),
        "sdl.txt": (NOTICES / "sdl.txt").read_bytes(),
    }
    for name, relative in {
        "mame-notices.md": "third_party/mame/README.md",
        "arcade-lan.txt": "third_party/arcade-lan/LICENSE",
        "musashi.txt": "third_party/musashi/readme.txt",
        "softfloat.txt": "third_party/musashi/softfloat/README.txt",
        "ymfm.txt": "third_party/ymfm/LICENSE",
        "z80.txt": "third_party/z80/LICENSE",
        "glm.txt": "third_party/glm/copying.txt",
        "barlow.txt": "assets/fonts/OFL.txt",
    }.items():
        files[name] = (source / relative).read_bytes()
    with zipfile.ZipFile(archive, "a", compression=zipfile.ZIP_DEFLATED) as vpk:
        for name, contents in files.items():
            entry = "credits/" + name
            if entry in vpk.namelist():
                if vpk.read(entry) != contents:
                    raise ValueError(f"Conflicting Vita credit entry: {entry}")
            else:
                vpk.writestr(entry, contents)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("source", nargs="?", type=Path)
    group.add_argument("--vita-vpk", type=Path)
    args = parser.parse_args()
    if args.vita_vpk:
        vita_credits(args.vita_vpk)
    else:
        output = args.source / "build/linked-credits.txt"
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(player_credits(args.source), encoding="utf-8")
