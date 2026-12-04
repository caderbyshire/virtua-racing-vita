"""Summarize two 00.93 race traces from the same device and course."""
import argparse
import csv
from collections import Counter
from pathlib import Path
from statistics import mean, median

def load(path):
    with path.open(newline="") as f:
        rows=list(csv.DictReader(f))
    assert len(rows)==300
    for i,row in enumerate(rows,1):
        assert int(row["frame"])==i and row["extra_viewports"]=="0"
        rects=row.pop("viewport_rects_and_polys")
        for key in row:
            row[key]=float(row[key])
        row["net_active_ms"]=row["net_poll_ms"]-row["peer_sleep_ms"]-row["paused_ms"]
        row["submit_other_ms"]=row["submit_interval_ms"]-sum(row[k] for k in
            ("board_ms","net_poll_ms","cup_ms","cpu_draw_ms","present_ms"))
        row["ordinary_catchup_ticks"]=max(0,row["board_ticks_per_frame"]-1)
        assert row["display_ms"]>0 and row["submit_interval_ms"]>0
        assert row["lead_limit_hits"]<=row["peer_wait_count"]
        pairs=[p.split("=") for p in rects.split("|") if p]
        assert sum(int(n) for _,n in pairs)==int(row["submitted_poly_count"])
        row["rects"]={key:int(value) for key,value in pairs}
    return rows

def describe(rows):
    views=Counter()
    polys=Counter()
    for row in rows:
        views.update(row["rects"].keys())
        polys.update(row["rects"])
    for rect,frames in views.most_common(12):
        print(f"  {rect}  {frames} pictures, {polys[rect]} polygons")

def report(solo,lan):
    assert {r['course'] for r in solo}=={r['course'] for r in lan} and len({r['course'] for r in solo})==1
    print("300 latched driving pictures per mode. Times in milliseconds per picture.")
    print("Metric                       Solo mean  Solo median   LAN mean   LAN median   Mean delta")
    for key in ("display_ms","submit_interval_ms","net_poll_ms","peer_sleep_ms","net_active_ms","lead_limit_hits",
                "peer_wait_count","paused_ms","udp_rx_packets","udp_tx_packets","udp_rx_bytes","udp_tx_bytes",
                "rollback_save_restore_ms","rollback_snapshot_kib","rollback_ticks","board_ms","board_ticks_per_frame",
                "ordinary_catchup_ticks","cpu_draw_ms","submitted_poly_count","raster_wait_ms","band0_ms","band1_ms",
                "band2_ms","band_passes","inline_worker_bands","present_ms","cup_ms","submit_other_ms"):
        a=[r[key] for r in solo]
        b=[r[key] for r in lan]
        print(f"{key:27} {mean(a):10.3f} {median(a):11.3f} {mean(b):10.3f} {median(b):12.3f} {mean(b)-mean(a):12.3f}")
    print("FPS from elapsed latch time: solo %.2f, LAN %.2f" % tuple(1000/mean(r['display_ms'] for r in rows) for rows in (solo,lan)))
    print(f"Lead limited on {sum(r['lead_limit_hits']>0 for r in lan)}/300 linked pictures, "
          f"{sum(r['lead_limit_hits'] for r in lan):.0f} board updates.")
    for name,rows in [('Solo',solo),('LAN',lan)]:
        print(f"{name} rasterized rectangles (inclusive left:top:right:bottom)")
        describe(rows)
    print("Peer sleep is part of net_poll_ms. Worker active times and join wait overlap cpu_draw_ms. "
          "The asynchronous display interval and software submission interval can differ per picture.")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("solo",type=Path)
    p.add_argument("lan",type=Path)
    args=p.parse_args()
    report(load(args.solo),load(args.lan))
