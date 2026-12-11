"""Checks KiCad's exported netlist against spec.py (written from firmware + agreed wiring, not from the drawing)."""
import json, sys, xml.etree.ElementTree as ET, subprocess
sys.path.insert(0, '.')
from spec import NETS, NC
subprocess.run(['kicad-cli', 'sch', 'export', 'netlist', '--format', 'kicadxml', '-o', 'SmartSafetyDevice.net.xml',
                'SmartSafetyDevice.kicad_sch'], check=True, capture_output=True)
root = ET.parse('SmartSafetyDevice.net.xml').getroot()
nets = {}
for n in root.iter('net'):
    nodes = {(x.get('ref'), x.get('pin')) for x in n.iter('node') if not x.get('ref').startswith('#')}
    if nodes: nets[n.get('name')] = nodes
comps = {c.get('ref'): c for c in root.iter('comp') if not c.get('ref').startswith('#')}
drawn_nc = {tuple(x) for x in json.load(open('SmartSafetyDevice.nc.json'))}
errors = []
multi = {k: v for k, v in nets.items() if len(v) > 1}
singles = {next(iter(v)) for v in nets.values() if len(v) == 1}
# 1. every spec net exists exactly, as one KiCad net with the same pin set
by_set = {frozenset(v): k for k, v in multi.items()}
for name, pins in NETS.items():
    if frozenset(pins) not in by_set:
        hit = [k for k, v in multi.items() if v & pins]
        errors.append(f'net {name}: expected {sorted(pins)}; KiCad has ' + '; '.join(f'{k}={sorted(multi[k])}' for k in hit))
# 2. no extra multi-pin nets
spec_sets = {frozenset(v) for v in NETS.values()}
for k, v in multi.items():
    if frozenset(v) not in spec_sets: errors.append(f'unexpected KiCad net {k}: {sorted(v)}')
# 3. every single-pin net is a pin the spec marks NC and the drawing flags with an X
for p in singles:
    if p not in NC: errors.append(f'pin {p} is unconnected but not listed as NC in the spec')
    if p not in drawn_nc: errors.append(f'pin {p} is unconnected without a no-connect flag')
for p in NC:
    if p not in singles: errors.append(f'spec NC pin {p} is connected or missing')
# 4. names of KiCad nets for named rails match the spec name (labels / power ports)
for name, pins in NETS.items():
    k = by_set.get(frozenset(pins))
    if k and not k.startswith('Net-(') and k.lstrip('/') != name:
        errors.append(f'net {name} is named {k} in KiCad')
named = sum(1 for n, p in NETS.items() if by_set.get(frozenset(p), 'Net-(').lstrip('/') == n)
pins_total = sum(len(v) for v in nets.values())
print(f'components {len(comps)}, KiCad nets {len(multi)} multi-pin + {len(singles)} no-connect, pins {pins_total}')
print(f'spec nets {len(NETS)}, matched {len(NETS) - sum(1 for e in errors if e.startswith("net "))}, named as spec {named}')
if errors:
    print('ERRORS:'); [print(' ', e) for e in errors]; sys.exit(1)
print('NETLIST MATCHES SPEC: every pin accounted for')
