"""Apply the port's ordered source patches, including on an already updated checkout."""
import difflib
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run_git(directory, *args, data=None, check=True):
    return subprocess.run(["git", "-C", directory, *args], input=data,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=check)


def file_diff(name, old, new):
    if old == new:
        return b""
    return b"".join(difflib.diff_bytes(
        difflib.unified_diff, (old or b"").splitlines(True), (new or b"").splitlines(True),
        b"/dev/null" if old is None else os.fsencode("a/" + name),
        b"/dev/null" if new is None else os.fsencode("b/" + name)))


def read_file(path):
    return path.read_bytes() if path.is_file() else None


def apply_series(repo, patches):
    history = {}
    with tempfile.TemporaryDirectory(prefix="vr-patches-") as temp:
        base = Path(temp)
        # Build each successive version in isolation. This identifies earlier
        # states even when a later patch has replaced an entire earlier hunk.
        for patch in patches:
            stat = run_git(repo, "apply", "--numstat", "-z", str(patch)).stdout
            names = [os.fsdecode(row.split(b"\t", 2)[2]) for row in stat.split(b"\0") if row]
            for name in names:
                if name in history:
                    continue
                obj = run_git(repo, "show", "HEAD:" + name, check=False)
                original = obj.stdout if obj.returncode == 0 else None
                history[name] = [original]
                if original is not None:
                    path = base / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(original)
            run_git(base, "apply", str(patch))
            for name in names:
                history[name].append(read_file(base / name))

    changes = []
    for name, versions in history.items():
        local = read_file(repo / name)
        target = versions[-1]
        if local == target:
            continue
        for version in reversed(versions):
            if local == version:
                break
            # Local edits outside the port's hunks may already coexist with a
            # previous release. Test the accumulated patch at each stage.
            prior = file_diff(name, versions[0], version)
            if prior and run_git(repo, "apply", "--reverse", "--check", "-", data=prior, check=False).returncode == 0:
                break
        changes.append(file_diff(name, version, target))
    pending = b"".join(changes)
    if pending:
        run_git(repo, "apply", "--check", "-", data=pending)
        run_git(repo, "apply", "-", data=pending)


if __name__ == "__main__":
    try:
        apply_series(Path(sys.argv[1]).resolve(), [Path(p).resolve() for p in sys.argv[2:]])
    except subprocess.CalledProcessError as exc:
        sys.exit(exc.stderr.decode(errors="replace"))
