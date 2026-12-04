"""Compare the 00.93 board tick traces taken on the same device (solo then LAN)."""
import argparse
import csv
from pathlib import Path
from statistics import mean, median

PHASES = ((0x10, 'Course select'), (0x14, 'Driving'))


def load(path, linked):
    with path.open() as f:
        rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(f)]
    for phase, name in PHASES:
        selected = [r for r in rows if r['phase'] == phase]
        if len(selected) < 4 or (phase == 0x14 and len(selected) != 256):
            raise ValueError(f'{path}: {len(selected)} {name} ticks')
        if len({r['tick'] for r in selected}) != len(selected):
            raise ValueError(f'{path}: duplicate ticks in {name}')
        for i, r in enumerate(selected):
            offset = (i // 4) % 8 if i & 2 else -1
            if not (r['lines'] == 424 and r['offset'] == offset
                    and r['samples'] == (53 if offset >= 0 else 0)
                    and r['queued_lines'] + r['direct_lines'] == r['lines']
                    and r['exchanges'] == int(linked) and r['board_ns'] > 0):
                raise ValueError(f'{path}: invalid counts at tick {r["tick"]}')
    return rows


def report(solo, lan):
    for phase, name in PHASES:
        print(f'\n{name} — mean ms per board tick unless indicated')
        values = []
        for rows in (solo, lan):
            local = [r for r in rows if r['phase'] == phase]
            plain = [r for r in local if r['offset'] < 0]
            sampled = [r for r in local if r['offset'] >= 0]
            # Each sampled line represents eight physical lines. Preserve raw
            # totals and keep exact one-off capture and exchange times unscaled.
            def ms(group, key):
                return mean(r[key] for r in group) / 1e6
            coarse = ms(plain, 'board_ns')
            detailed = ms(sampled, 'board_ns')
            cpu, io, sound = (8 * ms(sampled, k) for k in ('sample_cpu_ns','sample_io_ns','sample_sound_ns'))
            exchange, capture, scan = (ms(sampled, k) for k in ('exchange_ns','capture_ns','list_ns'))
            values.append([
                coarse, median(r['board_ns'] for r in plain)/1e6,
                detailed, detailed-coarse, cpu, sound, exchange, io, capture, scan,
                detailed-(cpu+io+sound+exchange+capture+scan),
                mean(r['queued_lines'] for r in local), mean(r['direct_lines'] for r in local),
                mean(r['granted_cycles'] for r in local), mean(r['geometry'] for r in local),
                len(plain), len(sampled), len({r['offset'] for r in sampled})])
        labels = ('Board, light','Board, light median','Board, sampled','Sampled minus light',
                  'V60 incl. native geometry (est.)','Sound queue/direct (est.)','Cabinet exchange',
                  'Timers, I/O, UART (est.)','Picture capture/history','Vblank list scan',
                  'Sampled board minus buckets*','Queued sound lines','Direct sound lines',
                  'Granted V60 cycles','Native geometry commands','Light ticks','Sampled ticks','Scanline offsets covered')
        print(f'{"Metric":35} {"Solo":>12} {"LAN":>12} {"LAN - Solo":>12}')
        for label, a, b in zip(labels, *values):
            print(f'{label:35} {a:12.3f} {b:12.3f} {b-a:12.3f}')
    print('\n*Residual includes setup, unmeasured work, and sampling error. '
          'The V60 interval includes synchronous callbacks. Sound is main-thread wall time. '
          'Exchange is inside the board tick and excludes network polling. '
          'Light ticks retain counters and one outer timer. Sampled minus light also includes scene variation. '
          'The scanline estimates extrapolate clock-read overhead as well as work. '
          'Their sum can exceed measured wall time; compare like-for-like LAN minus solo estimates.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('solo', type=Path)
    parser.add_argument('lan', type=Path)
    args = parser.parse_args()
    report(load(args.solo, False), load(args.lan, True))
