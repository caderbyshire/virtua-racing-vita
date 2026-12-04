"""Summarize the eight alternating sound-scheduling blocks of a linked race."""
import argparse
import csv
from pathlib import Path

MODES = ('direct', 'queued', 'queued', 'direct', 'queued', 'direct', 'direct', 'queued')


def report(path):
    with path.open(newline='') as f:
        rows = list(csv.DictReader(f))
    if len(rows) != 16:
        raise ValueError('Expected eight blocks each of course selection and driving')
    catchup = 'continued' in rows[0]
    modes = tuple(('single' if m == 'direct' else 'continue') for m in MODES) if catchup else MODES
    print('Mean board / sound-tail time is per tick. Display FPS uses actual successive hardware latches.')
    for phase, length in [('selection', 48), ('driving', 192)]:
        local = [r for r in rows if r['phase'] == phase]
        if len(local) != 8:
            raise ValueError(f'Missing {phase} rows')
        totals = {}
        for i, r in enumerate(local):
            mode = r['mode']
            data = {k: int(v) for k, v in r.items() if k not in ('phase', 'mode')}
            ticks, lines = data['ticks'], data['worker_lines']
            if (data['block'] != i or mode != modes[i] or not 0 <= ticks <= length
                    or (phase == 'driving' and ticks != length)
                    or not 0 <= lines <= ticks*424 or (mode == 'direct' and lines)):
                raise ValueError(f'Invalid {phase} block {i}: {r}')
            if ticks == length and not data['display_intervals']:
                raise ValueError(f'No actual display intervals in {phase} block {i}')
            if catchup:
                joins = data['picture_joins'] + data['skipped_joins']
                if (not 0 <= data['skipped'] <= ticks or not 0 <= data['continued'] <= data['skipped']
                        or data['pair_joins'] > min(joins, data['continued'])
                        or (mode == 'single' and data['continued'])
                        or data['tail_wait_ns'] != data['picture_join_ns'] + data['skipped_join_ns']):
                    raise ValueError(f'Inconsistent join counters in {phase} block {i}')
            if ticks and mode in ('queued', 'single', 'continue') and not lines:
                raise ValueError(f'Sound worker did not receive any {phase} scanlines in block {i}')
            total = totals.setdefault(mode, {})
            for key, value in data.items():
                total[key] = total.get(key, 0) + value
        print(f'\n{phase.title()}')
        print('Mode       ticks  worker lines/tick   board ms   tail ms    FPS   intervals   draw ms/pic  excluded')
        for mode, r in totals.items():
            ticks, intervals = r['ticks'], r['display_intervals']
            if not ticks or not intervals:
                print(f'{mode}: insufficient coverage')
                continue
            if not r['display_ns'] or not r['board_ns']:
                raise ValueError(f'Missing timer in {phase} {mode}')
            print(f'{mode:7} {ticks:8} {r["worker_lines"]/ticks:18.2f} {r["board_ns"]/ticks/1e6:10.3f}'
                  f' {r["tail_wait_ns"]/ticks/1e6:9.3f} {1e9*intervals/r["display_ns"]:7.2f}'
                  f' {intervals:10} {r["draw_ns"]/intervals/1e6:13.3f} {r["discarded"]:9}')
        if catchup:
            for mode, r in totals.items():
                if not r['ticks']:
                    continue
                if phase == 'driving' and mode == 'continue' and not r['continued']:
                    raise ValueError('No driving tick actually continued a sound batch')
                def mean_join(kind):
                    n = r[kind + '_joins']
                    return f'{r[kind + "_join_ns"]/1e6/n:.3f} ms ({n})' if n else 'n/a (0)'
                print(f'{mode} — {r["skipped"]} skipped draws / {r["ticks"]} ticks, {r["continued"]} continuations; '
                      f'join after picture {mean_join("picture")}, after skip {mean_join("skipped")}, '
                      f'after two ticks {mean_join("pair")}')
        print('FPS in block order:', ' '.join(f'{r["mode"]}={int(r["display_intervals"])*1e9/int(r["display_ns"]):.2f}'
                                              if int(r['display_ns']) else 'no intervals' for r in local))
    print('\nTail measures the foreground join outside board execution. The first latch of each block '
          'and unmatched latches are excluded. Road position and traffic vary through the race.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', type=Path)
    report(parser.parse_args().csv)
