"""Summarize S6 Pro observations. Both references are estimates, not a wattmeter."""
from pathlib import Path
from csv import DictReader
from statistics import mean, median

def read(name):
    with Path(__file__).with_name('power-'+name+'.csv').open(encoding='ascii') as f:
        data = list(DictReader(f))
    return [{k: v if k=='phase' else float(v) for k,v in row.items()} for row in data]

def runtime_mw(row):
    return 1020 * row['pct'] * 36 / row['tte'] * row['uv'] / 1e6

def cpu(rows):
    active = rows[-1]['busy'] - rows[0]['busy']
    return 100*active/(active + rows[-1]['idle'] - rows[0]['idle'])

def describe(rows, tail):
    last = rows[-tail:]
    print(f"{rows[0]['phase']:5} CPU {cpu(rows):5.1f}%  "
          f"median {median(r['uv'] for r in last)/1000:.1f} mV  "
          f"runtime estimate {median(map(runtime_mw,last)):.1f} mW")

steps = read('steps')
assert len(steps)==128
for pos in range(0,128,8):
    describe(steps[pos:pos+8],5)

full = read('full')
edges = [i for i in range(1,len(full)) if full[i-1]['pct']-full[i]['pct']==1]
assert len(edges)==2
a,b = edges
interval = full[a:b]
dt = full[b]['sec'] - full[a]['sec']
volts = mean(r['uv'] for r in interval)/1e6
drop = 1020*36/dt*volts
runtime = median(map(runtime_mw,interval))
print(f"Full load {cpu(full):.2f}%, 1% in {dt:.2f} s, mean {volts:.4f} V, "
      f"drop estimate {drop:.1f} mW, runtime estimate {runtime:.1f} mW")

light = read('light')
assert len(light)==120
for pos in range(0,120,40):
    describe(light[pos:pos+40],15)
