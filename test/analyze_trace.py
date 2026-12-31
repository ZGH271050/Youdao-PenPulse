"""Analyze test/swap_trace.c output while swiping twice in the app list."""
import argparse
from pathlib import Path
from itertools import pairwise
def analyze(name, coast_ms=450):
    rows=[list(map(int,s.split())) for s in (Path(__file__).resolve().parents[1]/'build'/f'trace-{name}.txt').read_text().splitlines()]
    if not rows or len(rows[0])!=5: raise ValueError(name)
    flips=[r[0] for l,r in pairwise(rows) if l[1]!=r[1]]
    changed=[(r[0],r[4]) for l,r in pairwise(rows) if l[4]!=r[4]]
    touches=[(r[0],r[3]) for l,r in pairwise(rows) if l[3]!=r[3]]
    print(name,'frame changes:',len(flips),'finger:',touches,'start/end visible:',rows[0][4],rows[-1][4])
    print('hide and reappear cycles:',sum(v for _,v in changed))
    print('first changes (ms, visible):',[(round(t/1000),v) for t,v in changed[:15]])
    if not touches or not flips or not rows[0][4] or not rows[-1][4]:
        raise ValueError('Panel must be visible before and after a swipe')
    release=None
    phases={'drag':[], 'coast':[], 'idle':[]}
    for l,r in pairwise(rows):
        if l[3] and not r[3]: release=r[0]
        phase='drag' if r[3] else ('coast' if release is not None and r[0]-release<coast_ms*1000 else 'idle')
        phases[phase].append((l,r))
    for phase,events in phases.items():
        frames=[r for l,r in events if l[1]!=r[1]]
        gap=[r[0]-l[0] for l,r in events if not l[4]]
        print(phase,'present at flip:',sum(f[4] for f in frames),'/',len(frames),
              'observed absent ms:',round(sum(gap)/1000,2))
    print('longest absence ms:',max([(b[0]-a[0])/1000 for a,b in pairwise(changed) if a[1]==0],default=0))
    return changed
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--coast-ms', type=int, default=450)
    parser.add_argument('names', nargs='+')
    args=parser.parse_args()
    for a in args.names: analyze(a,args.coast_ms)
