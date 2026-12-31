"""python test/analyze_pages.py NAME ... reads build/trace-NAME.txt."""
import argparse
from itertools import pairwise
from pathlib import Path
from statistics import median


def measure(rows, coast_ms=450):
    # Attribute a completed repair to the phase in which the marker disappeared.
    phases = ('drag', 'coast', 'idle')
    gaps = {phase: [[], []] for phase in phases}
    both = dict.fromkeys(phases, 0)
    start = [None, None]
    coast_end = -1
    for a, b in pairwise(rows):
        t, u = a[0], b[0]
        if u < t:
            raise ValueError('Timestamps out of order')
        if not (a[1] or a[2]):
            if a[3]:
                both['drag'] += u-t
            else:
                coast = max(0, min(coast_end, u)-t)
                both['coast'] += coast
                both['idle'] += u-t-coast
        if a[3] and not b[3]:
            coast_end = u+coast_ms*1000
        phase = 'drag' if b[3] else 'coast' if u < coast_end else 'idle'
        for p in (0, 1):
            if a[p+1] and not b[p+1]:
                start[p] = (u, phase)
            elif b[p+1] and start[p] is not None:
                began, group = start[p]
                gaps[group][p].append(u-began)
                start[p] = None
    return gaps, both


def summary(values):
    n = len(values)
    if not n:
        return 'n=0'
    p95 = sorted(values)[(95*n-1)//100]
    return f'n={n} median={median(values)/1000:.3f} p95={p95/1000:.3f} max={max(values)/1000:.3f} ms'


def analyze(name, coast_ms=450):
    path = Path(__file__).resolve().parents[1]/'build'/f'trace-{name}.txt'
    lines = path.read_text(encoding='utf-8-sig').splitlines()
    rows = [list(map(int, s.split())) for s in lines if s and not s.startswith('#')]
    if len(rows)<2 or any(len(r)!=4 or set(r[1:])-{0, 1} for r in rows):
        raise ValueError(f'{name}: expected page_trace.c output')
    print(name, lines[0] if lines[0].startswith('#') else '',
          'initial/final markers', rows[0][1:3], rows[-1][1:3])
    if not any(r[3] for r in rows):
        print('Warning: no touch observed')
    gaps, both = measure(rows, coast_ms)
    for phase in ('drag', 'coast'):
        x, y = gaps[phase]
        print(phase, 'page0', summary(x), 'page1', summary(y))
        print(phase, 'pooled', summary(x+y), f'both absent={both[phase]/1000:.3f} ms')
    print(f'both absent total={sum(both.values())/1000:.3f} ms (includes idle)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--coast-ms', type=int, default=450)
    parser.add_argument('names', nargs='+')
    args = parser.parse_args()
    for arg in args.names:
        analyze(arg, args.coast_ms)
