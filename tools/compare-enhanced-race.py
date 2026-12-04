"""Compare displayed pictures from the two complete Big Forest race runs."""

import argparse
import csv
import math
import re
import statistics
from pathlib import Path


def load(path, enhanced):
    with path.open(newline="") as stream:
        rows = [{k: float(v) if k == "panel_hz" else int(v) for k, v in r.items()}
                for r in csv.DictReader(stream)]
    if not rows or {r["phase"] for r in rows} != {0x12, 0x14}:
        raise ValueError(f"{path} is missing grid or driving data")
    if sum(r["phase"] == 0x14 for r in rows) <= 600:
        raise ValueError(f"{path} only contains a short driving sample")
    if len({r["panel_hz"] for r in rows}) != 1 or any(
            r["panel_hz"] <= 0 or r["gap_refreshes"] < 1 for r in rows):
        raise ValueError(f"{path} contains invalid display intervals")
    if any(b["tick"] < a["tick"] or b["phase"] < a["phase"] for a, b in zip(rows, rows[1:])):
        raise ValueError(f"{path} contains out-of-order pictures")
    for phase in (0x12, 0x14):
        direct = [r for r in rows if r["phase"] == phase and r["direct"]]
        if bool(direct) != enhanced or any(r["gxm_submit_ns"] <= 0 for r in direct):
            raise ValueError(f"{path} has inconsistent triangle submission evidence")
    return rows


def summarize(label, rows):
    refresh = 1000 / rows[0]["panel_hz"]
    gaps = [r["gap_refreshes"] for r in rows]
    times = sorted(g * refresh for g in gaps)
    fps = 1000 / statistics.mean(times)
    worst = max(rows, key=lambda r: r["gap_refreshes"])
    p99 = times[math.ceil(0.99 * len(times)) - 1]
    low_fps = 1000 / statistics.mean(times[-math.ceil(len(times) / 100):])
    print(f"| {label} | {len(rows)} | {fps:.2f} | {statistics.median(times):.2f} | "
          f"{p99:.2f} | {low_fps:.2f} | {times[-1]:.2f} | {worst['tick']} | "
          f"{sum(g > 1 for g in gaps)} | {sum(g - 1 for g in gaps)} | "
          f"{sum(r['direct'] for r in rows)} |")


def load_pair(directory, version):
    run_id = version.replace(".", "")
    modes = {name: load(directory / f"gxm-{run_id}-{name}.csv", name == "trial")
             for name in ("control", "trial")}
    pair_ids = {r["pair_id"] for rows in modes.values() for r in rows}
    if len(pair_ids) != 1 or any(r["finish_time"] != 6658 for rows in modes.values() for r in rows):
        raise ValueError("reports are from different benchmark pairs or lack the reference finishing time")
    if modes["control"][0]["panel_hz"] != modes["trial"][0]["panel_hz"]:
        raise ValueError("panel refresh rates differ between passes")
    return modes


def compare_versions(previous, current):
    def phase_times(rows, phase):
        gaps = sorted(r["gap_refreshes"] for r in rows if r["phase"] == phase)
        panel_hz = rows[0]["panel_hz"]
        fps = panel_hz * len(gaps) / sum(gaps)
        p99_ms = 1000 * gaps[math.ceil(len(gaps) * 0.99) - 1] / panel_hz
        return fps, p99_ms

    print("\n### Same-mode comparison with 00.95\n")
    print("| Mode and scene | 00.95 FPS | 00.96 FPS | FPS change | 00.95 P99 ms | 00.96 P99 ms |")
    print("|---|---:|---:|---:|---:|---:|")
    for mode, label in (("control", "Unlocked"), ("trial", "Enhanced GXM")):
        for phase, scene in ((0x12, "grid"), (0x14, "driving")):
            old_fps, old_p99 = phase_times(previous[mode], phase)
            new_fps, new_p99 = phase_times(current[mode], phase)
            change = 100 * (new_fps / old_fps - 1)
            print(f"| {label} {scene} | {old_fps:.2f} | {new_fps:.2f} | {change:+.1f}% | "
                  f"{old_p99:.2f} | {new_p99:.2f} |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", type=Path, help="directory containing the two full-race CSV files")
    parser.add_argument("--version", choices=("00.95", "00.96"), default="00.95",
                        help="Vita benchmark version (default 00.95)")
    parser.add_argument("--baseline-0095", type=Path, metavar="DIRECTORY",
                        help="compare each 00.96 mode with the same mode from a previous 00.95 run on this device")
    args = parser.parse_args()
    if args.baseline_0095 and args.version != "00.96":
        parser.error("--baseline-0095 requires --version 00.96")
    modes = load_pair(args.reports, args.version)
    baseline = load_pair(args.baseline_0095, "00.95") if args.baseline_0095 else None
    print(f"Reported refresh rate {modes['control'][0]['panel_hz']:.3f} Hz. "
          "Intervals are measured in panel refreshes. P99 is the 99th percentile of interval duration. "
          "1% low FPS uses the mean of the slowest 1% of intervals.")
    groups = {}
    for mode, rows in modes.items():
        for scene, phase in (("grid", 0x12), ("driving", 0x14), ("whole race", None)):
            groups[f"{mode} {scene}"] = [r for r in rows if phase is None or r["phase"] == phase]
    print("\n| Run | Pictures | Mean FPS | Median ms | P99 ms | 1% low FPS | Worst ms | Worst tick | "
          "Late pictures | Missed refreshes | Direct pictures |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for label, rows in groups.items():
        summarize(label, rows)
    print("\nMean milliseconds per displayed picture. Draw includes model preparation. "
          "GPU and display waits can overlap CPU work.")
    print("\n| Run | Board | Sound join | Model prep | CPU draw | Vertex pack | GXM submit | GPU fence | Display wait |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    fields = ("board_ns", "sound_join_ns", "model_prep_ns", "draw_ns", "vertex_pack_ns",
              "gxm_submit_ns", "gpu_fence_ns", "display_wait_ns")
    for label, rows in groups.items():
        values = [statistics.mean(r[f] for r in rows) / 1e6 for f in fields]
        print(f"| {label} | " + " | ".join(f"{v:.3f}" for v in values) + " |")
    print("\nSlowest driving pictures, ordered by missed panel refreshes. Ties are shown in race order.")
    print("\n| Run | Tick | Gap ms | Board updates | CPU draw ms | GPU fence ms | Direct |")
    print("|---|---:|---:|---:|---:|---:|---:|")
    for mode, rows in modes.items():
        driving = (r for r in rows if r["phase"] == 0x14)
        for r in sorted(driving, key=lambda r: -r["gap_refreshes"])[:3]:
            gap_ms = 1000 * r["gap_refreshes"] / r["panel_hz"]
            print(f"| {mode} | {r['tick']} | {gap_ms:.2f} | {r['updates']} | "
                  f"{r['draw_ns'] / 1e6:.3f} | {r['gpu_fence_ns'] / 1e6:.3f} | {r['direct']} |")

    print("\nThe whole-race rows combine grid and driving intervals with per-picture samples. "
          "The cabinet's separate pacing counter can include an additional phase-boundary interval.")
    pacing = args.reports / f"baseline-{args.version}.txt"
    if pacing.exists():
        summary = pacing.read_text()
        if "renderer GXM cabinet" in summary:
            aggregate = re.search(r"(\d+) presentation intervals\n([\d.]+) fps, (\d+) missed refreshes, "
                                  r"longest gap (\d+), (\d+) latch or timing errors", summary)
            if aggregate:
                count, fps, missed, longest, errors = aggregate.groups()
                gap_ms = 1000 * int(longest) / modes["trial"][0]["panel_hz"]
                print(f"The separate GXM driving counter recorded {fps} FPS over {count} intervals, "
                      f"{missed} missed refreshes, a longest gap of {gap_ms:.2f} ms and {errors} latch errors.")
    if baseline:
        compare_versions(baseline, modes)


if __name__ == "__main__":
    main()
