"""Verifies the Proteus-style drawing's own geometry (pins, wires, dots, terminals) against spec.py."""
import json, sys
sys.path.insert(0, '.')
from spec import NETS, NC
g = json.load(open('SmartSafetyDevice_Proteus_RevA.geom.json'))
pins = {tuple(k.split('|')): tuple(v) for k, v in g['pins'].items()}
segs = [(tuple(a), tuple(b)) for a, b in g['segs']]
dots = {tuple(p) for p in g['dots']}
terms = [(n, tuple(p)) for n, p in g['terms']]
nc = {tuple(p) for p in g['nc']}
parent = {}
def find(x):
    parent.setdefault(x, x)
    while parent[x] != x: parent[x] = parent[parent[x]]; x = parent[x]
    return x
def union(a, b): parent[find(a)] = find(b)
def interior(p, s):
    (x1, y1), (x2, y2) = s
    return (x1 == x2 == p[0] and min(y1, y2) < p[1] < max(y1, y2)) or (y1 == y2 == p[1] and min(x1, x2) < p[0] < max(x1, x2))
errors = []
for a, b in segs: union(('pt', a), ('pt', b))
points = {a for s in segs for a in s} | set(pins.values()) | {p for _, p in terms}
for p in points:
    for s in segs:
        if interior(p, s):
            if p in dots: union(('pt', p), ('pt', s[0]))
            else: errors.append(f'T-joint at {p} without a junction dot (drawing would be ambiguous)')
for (ref, pid), p in pins.items(): union(('pin', ref, pid), ('pt', p))
for n, p in terms: union(('net', n), ('pt', p))
# a dot must sit on a real joint
for p in dots:
    touches = sum(1 for s in segs if p in s) + sum(1 for s in segs if interior(p, s)) * 2 + sum(1 for v in pins.values() if v == p)
    if touches < 3: errors.append(f'junction dot at {p} is not on a 3-way joint')
groups = {}
for (ref, pid) in pins: groups.setdefault(find(('pin', ref, pid)), set()).add((ref, pid))
multi = [v for v in groups.values() if len(v) > 1]
singles = {next(iter(v)) for v in groups.values() if len(v) == 1}
spec_sets = {frozenset(v): k for k, v in NETS.items()}
got = {frozenset(v) for v in multi}
for name, ps in NETS.items():
    if frozenset(ps) not in got:
        errors.append(f'net {name} wrong: ' + '; '.join(str(sorted(v)) for v in multi if v & ps))
for v in multi:
    if frozenset(v) not in spec_sets: errors.append(f'unexpected connection {sorted(v)}')
for p in singles:
    if p not in NC: errors.append(f'pin {p} left unconnected but spec needs it')
    elif p not in nc: errors.append(f'pin {p} unconnected without an X')
for p in NC:
    if p not in singles: errors.append(f'NC pin {p} is wired')
all_spec = {p for v in NETS.values() for p in v} | NC
missing = all_spec - set(pins)
if missing: errors.append(f'pins in spec but not drawn: {sorted(missing)}')
extra = set(pins) - all_spec
if extra: errors.append(f'pins drawn but not in spec: {sorted(extra)}')
print(f'drawn pins {len(pins)}, wire segments {len(segs)}, junction dots {len(dots)}, terminals {len(terms)}')
print(f'spec nets {len(NETS)}, matched {len(NETS) - sum(e.startswith("net ") for e in errors)}; no-connect pins {len(singles)}')
if errors:
    print('ERRORS'); [print(' ', e) for e in errors]; sys.exit(1)
print('PROTEUS-STYLE DRAWING MATCHES SPEC: every pin accounted for')
