"""Summarize the 00.94 linked sound wait trace (timestamps are nanoseconds)."""
import argparse
import csv
from collections import Counter
from statistics import mean, median

SITES = ('tail', 'status', 'read', 'irq', 'other')


def report(path):
    with open(path, newline='') as f:
        rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(f)]
    for phase, length, label in ((16, 192, 'Course selection'), (20, 384, 'Driving')):
        scene = [r for r in rows if r['phase'] == phase]
        if len(scene) > length or (phase == 20 and len(scene) != length):
            raise ValueError(f'Incomplete {label} capture: {len(scene)} ticks')
        if not scene:
            print(f'{label}: no ticks recorded')
            continue
        if len({r['tick'] for r in scene}) != len(scene):
            raise ValueError(f'Repeated board tick in {label}')
        for r in scene:
            if not (0 <= r['worker_lines'] <= 424 and r['tail_calls'] in (0, 1)
                    and r['tail_joins'] <= r['tail_calls']
                    and r['tail_ns'] >= r['tail_wait_ns'] + r['tail_commit_ns']):
                raise ValueError(f'Invalid join at tick {r["tick"]}')
        def ms(group, key):
            return mean(r[key] for r in group) / 1e6
        print(f'\n{label}: {len(scene)} board ticks, {mean(r["worker_lines"] for r in scene):.1f} worker lines/tick')
        print('Next-loop finish %.3f ms/tick (includes %.3f semaphore wait and %.3f PCM/reply commit)' %
              tuple(ms(scene, key) for key in ('tail_ns', 'tail_wait_ns', 'tail_commit_ns')))
        for site in SITES:
            print(f'{site:8} joins {sum(r[site+"_joins"] for r in scene):5}   main-thread semaphore wait {ms(scene, site+"_wait_ns"):.3f} ms/tick')
        for drawn, name in [(1, 'With a picture'), (0, 'Without a picture')]:
            group = [r for r in scene if r['tail_calls'] and r['picture_before_join'] == drawn]
            if group:
                print(f'{name}: {len(group)} joins, {ms(group,"board_end_to_join_ns"):.3f} ms between board end and join, '
                      f'{ms(group,"tail_ns"):.3f} ms mean finish, {median(r["tail_ns"] for r in group)/1e6:.3f} ms median finish')
        observed = [r for r in scene if r['worker_jobs']]
        if not observed:
            raise ValueError(f'No worker samples in {label}')
        for key in ('first_core', 'last_core', 'affinity', 'priority'):
            counts = Counter(r[key] for r in observed)
            print(f'{key}: ' + ', '.join(f'{v} ({n} ticks)' for v, n in sorted(counts.items())))
        for core in sorted({r['last_core'] for r in observed}):
            for drawn, name in ((1, 'picture'), (0, 'no picture')):
                group = [r for r in observed if r['last_core'] == core and r['tail_calls']
                         and r['picture_before_join'] == drawn]
                if group:
                    print(f'Last observed core {core}, {name}: {len(group)} ticks, '
                          f'{ms(group,"tail_ns"):.3f} ms mean finish')
        print(f'Core differed between first and last worker observations on '
              f'{sum(r["first_core"] != r["last_core"] for r in observed)}/{len(observed)} sampled ticks.')
    print('\nCore observations bracket worker jobs and can miss migrations in between. '
          'Semaphore waits are main-thread wall time. The trace does not measure Wi-Fi interrupts.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv')
    report(parser.parse_args().csv)
