"""Minimal KiCad 7 schematic writer: custom module symbols, standard library symbols,
wires, labels, power symbols, no-connects, auto junctions, text and frames."""
import uuid, math
from sexp import parse, find_symbol, dump

G = 1.27
def snap(v): return round(round(v / G) * G, 2)
def U(): return str(uuid.uuid4())
def q(s): return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"') + '"'
def fmt(v): return ('%.2f' % v).rstrip('0').rstrip('.') if abs(v - round(v)) > 1e-9 else str(int(round(v)))
FONT = '(effects (font (size 1.27 1.27)))'

def eff(size=1.27, justify=None, hide=False, bold=False):
    j = f' (justify {justify})' if justify else ''
    b = ' bold' if bold else ''
    h = ' hide' if hide else ''
    return f'(effects (font (size {size} {size}){b}){j}{h})'

class LibSym:
    def __init__(self, lib_id, text, pins):
        self.lib_id, self.text, self.pins = lib_id, text, pins   # pins: num -> (x, y) in lib coords (y up)

def std_symbol(lib, name, new_id=None, rename_pin=None, value=None):
    """Copy a symbol from the installed KiCad libraries into the schematic's lib_symbols."""
    tree = parse(open(f'/usr/share/kicad/symbols/{lib}.kicad_sym').read())
    s = find_symbol(tree, name)
    lib_id = new_id or f'{lib}:{name}'
    s = [x for x in s]
    s[1] = q(lib_id)
    pins = {}
    def walk(x, parent_name=None):
        if not isinstance(x, list): return x
        if x and x[0] == 'symbol' and x is not s:      # sub-unit names keep the bare symbol name
            sub = x[1].strip('"')
            base = name
            if new_id: sub = sub.replace(base, new_id.split(':')[1], 1)
            x[1] = q(sub)
        if x and x[0] == 'pin':
            at = [i for i in x if isinstance(i, list) and i[0] == 'at'][0]
            num = [i for i in x if isinstance(i, list) and i[0] == 'number'][0][1].strip('"')
            pins[num] = (float(at[1]), float(at[2]))
            if rename_pin:
                for i in x:
                    if isinstance(i, list) and i[0] == 'name': i[1] = q(rename_pin)
        if x and x[0] == 'property' and value and x[1] == '"Value"':
            x[2] = q(value)
        for i in x: walk(i)
        return x
    walk(s)
    return LibSym(lib_id, dump(s, 1), pins)

def module_symbol(lib_id, left=(), right=(), top=(), bottom=(), width=20.32, pitch=2.54, hide_numbers=False,
                  ref='U', name_size=1.27, top_pitch=5.08, extra_h=0, tb_right=False, tb_left=False):
    """Rectangle module. Each pin: (number, name, etype) or None for a gap. Left/right listed top to bottom."""
    name = lib_id.split(':')[1]
    n = max(len(left), len(right), 1)
    h = (n - 1) * pitch + 2 * 2.54 + extra_h
    h = math.ceil(h / 2.54) * 2.54
    if top or bottom: h = max(h, 12.7)
    w = width
    pins, pin_txt = {}, []
    def add(num, nm, et, x, y, rot):
        pins[num] = (x, y)
        pin_txt.append(f'(pin {et} line (at {fmt(x)} {fmt(y)} {rot}) (length 2.54) '
                       f'(name {q(nm)} (effects (font (size {name_size} {name_size})))) (number {q(num)} {FONT}))')
    y0 = (n - 1) * pitch / 2
    for i, p in enumerate(left):
        if p: add(p[0], p[1], p[2], -w / 2 - 2.54, y0 - i * pitch, 0)
    for i, p in enumerate(right):
        if p: add(p[0], p[1], p[2], w / 2 + 2.54, y0 - i * pitch, 180)
    def tbx(i, n):
        if tb_right: return w / 2 - 2.54 - (n - 1 - i) * top_pitch
        if tb_left: return -w / 2 + 2.54 + i * top_pitch
        return -(n - 1) * top_pitch / 2 + i * top_pitch
    for i, p in enumerate(top):
        if p: add(p[0], p[1], p[2], tbx(i, len(top)), h / 2 + 2.54, 270)
    for i, p in enumerate(bottom):
        if p: add(p[0], p[1], p[2], tbx(i, len(bottom)), -h / 2 - 2.54, 90)
    hn = ' (pin_numbers hide)' if hide_numbers else ''
    txt = (f'(symbol {q(lib_id)}{hn} (pin_names (offset 1.016)) (in_bom yes) (on_board yes)\n'
           f'  (property "Reference" {q(ref)} (at 0 {fmt(h/2+1.27)} 0) {FONT})\n'
           f'  (property "Value" {q(name)} (at 0 {fmt(-h/2-1.27)} 0) {FONT})\n'
           f'  (property "Footprint" "" (at 0 0 0) {eff(hide=True)})\n'
           f'  (property "Datasheet" "" (at 0 0 0) {eff(hide=True)})\n'
           f'  (symbol {q(name + "_0_1")} (rectangle (start {fmt(-w/2)} {fmt(h/2)}) (end {fmt(w/2)} {fmt(-h/2)}) '
           f'(stroke (width 0.254) (type default)) (fill (type background))))\n'
           f'  (symbol {q(name + "_1_1")}\n    ' + '\n    '.join(pin_txt) + '))')
    s = LibSym(lib_id, txt, pins)
    s.w, s.h = w, h
    return s

class Inst:
    def __init__(self, sch, sym, ref, value, x, y, rot, fields, mirror=None):
        self.sch, self.sym, self.ref, self.value, self.x, self.y, self.rot = sch, sym, ref, value, x, y, rot
        self.fields, self.mirror = fields, mirror
    def p(self, num):
        px, py = self.sym.pins[str(num)]
        if self.mirror == 'y': px = -px
        sx, sy = px, -py                        # lib y up -> screen y down
        th = math.radians(self.rot)
        rx = sx * math.cos(th) + sy * math.sin(th)
        ry = -sx * math.sin(th) + sy * math.cos(th)
        return (snap(self.x + rx), snap(self.y + ry))

class Sch:
    def __init__(self, paper='A3'):
        self.paper, self.libs, self.insts, self.items = paper, {}, [], []
        self.wires, self.pts_pin = [], []
        self.nc_pins = set()
        self.root = U()
        self.title = {}
    def lib(self, sym):
        self.libs[sym.lib_id] = sym
        return sym
    def place(self, sym, ref, value, x, y, rot=0, fields=None, ref_at=None, val_at=None, mirror=None, hide_value=False):
        self.lib(sym)
        i = Inst(self, sym, ref, value, snap(x), snap(y), rot, fields or {}, mirror)
        i.ref_at, i.val_at, i.hide_value = ref_at, val_at, hide_value
        i.fang = {90: 270, 270: 90}.get(rot, 0)
        self.insts.append(i)
        return i
    # ---- drawing primitives ----
    def wire(self, *pts):
        pts = [(snap(a), snap(b)) for a, b in pts]
        for a, b in zip(pts, pts[1:]):
            assert a[0] == b[0] or a[1] == b[1], ('diagonal wire', a, b)
            if a != b: self.wires.append((a, b))
    def label(self, name, at, side='R', size=1.27):
        ang = {'R': 0, 'L': 180, 'U': 90, 'D': 270}[side]
        just = {'R': 'left bottom', 'L': 'right bottom', 'U': 'left bottom', 'D': 'right bottom'}[side]
        x, y = snap(at[0]), snap(at[1])
        self.label_pts = getattr(self, 'label_pts', []) + [(x, y)]
        self.items.append(f'(label {q(name)} (at {fmt(x)} {fmt(y)} {ang}) (fields_autoplaced) {eff(size, just)} (uuid {U()}))')
    def nc(self, at):
        self.nc_pts = getattr(self, 'nc_pts', []) + [(snap(at[0]), snap(at[1]))]
        self.items.append(f'(no_connect (at {fmt(snap(at[0]))} {fmt(snap(at[1]))}) (uuid {U()}))')
    def text(self, s, at, size=1.27, justify='left bottom', bold=False, rot=0):
        self.items.append(f'(text {q(s)} (at {fmt(at[0])} {fmt(at[1])} {rot}) {eff(size, justify, bold=bold)} (uuid {U()}))')
    def rect(self, a, b, dashed=False, width=0.25):
        t = 'dash' if dashed else 'solid'
        self.items.append(f'(rectangle (start {fmt(a[0])} {fmt(a[1])}) (end {fmt(b[0])} {fmt(b[1])}) '
                          f'(stroke (width {width}) (type {t})) (fill (type none)) (uuid {U()}))')
    def polyline(self, pts, width=0.25, dashed=False):
        t = 'dash' if dashed else 'solid'
        xy = ' '.join(f'(xy {fmt(x)} {fmt(y)})' for x, y in pts)
        self.items.append(f'(polyline (pts {xy}) (stroke (width {width}) (type {t})) (uuid {U()}))')
    # ---- output ----
    def all_pin_points(self):
        pts = []
        for i in self.insts:
            for n in i.sym.pins: pts.append(i.p(n))
        return pts
    def junctions(self):
        """Junction wherever 3+ connection ends meet, or a wire end / pin lands mid-way on another wire."""
        from collections import Counter
        ends = Counter()
        for a, b in self.wires: ends[a] += 1; ends[b] += 1
        for p in self.all_pin_points(): ends[p] += 1
        js = set()
        for p, c in ends.items():
            if c >= 3: js.add(p)
        def on_mid(p, w):
            (x1, y1), (x2, y2) = w
            if p in w: return False
            if x1 == x2 == p[0]: return min(y1, y2) < p[1] < max(y1, y2)
            if y1 == y2 == p[1]: return min(x1, x2) < p[0] < max(x1, x2)
            return False
        for p in list(ends):
            for w in self.wires:
                if on_mid(p, w): js.add(p)
        return js
    def split_wires(self):
        """Break every wire where another wire end, a pin or a junction touches its middle (KiCad's own editor does this)."""
        pts = set(self.all_pin_points())
        for a, b in self.wires: pts.add(a); pts.add(b)
        out = []
        for a, b in self.wires:
            inner = [p for p in pts if p not in (a, b) and (
                (a[0] == b[0] == p[0] and min(a[1], b[1]) < p[1] < max(a[1], b[1])) or
                (a[1] == b[1] == p[1] and min(a[0], b[0]) < p[0] < max(a[0], b[0])))]
            chain = sorted([a, b] + inner, key=lambda p: (p[0], p[1]))
            out += list(zip(chain, chain[1:]))
        self.wires = out
    def write(self, path, project):
        js = self.junctions()
        self.split_wires()
        self._js = js
        out = [f'(kicad_sch (version 20230121) (generator eeschema)', f'  (uuid {self.root})', f'  (paper "{self.paper}")']
        tb = self.title
        out.append('  (title_block' + f' (title {q(tb.get("title",""))}) (date {q(tb.get("date",""))}) (rev {q(tb.get("rev",""))})'
                   + (f' (company {q(tb["company"])})' if tb.get('company') else '')
                   + ''.join(f' (comment {k} {q(v)})' for k, v in tb.get('comments', {}).items()) + ')')
        out.append('  (lib_symbols')
        for s in self.libs.values(): out.append('    ' + s.text)
        out.append('  )')
        for j in sorted(self._js):
            out.append(f'  (junction (at {fmt(j[0])} {fmt(j[1])}) (diameter 0) (color 0 0 0 0) (uuid {U()}))')
        for a, b in self.wires:
            out.append(f'  (wire (pts (xy {fmt(a[0])} {fmt(a[1])}) (xy {fmt(b[0])} {fmt(b[1])})) (stroke (width 0) (type default)) (uuid {U()}))')
        for it in self.items: out.append('  ' + it)
        for i in self.insts:
            rx, ry = i.ref_at or (i.x, i.y - 5)
            vx, vy = i.val_at or (i.x, i.y + 5)
            props = [f'(property "Reference" {q(i.ref)} (at {fmt(rx)} {fmt(ry)} {i.fang}) {eff(1.27, i.fields.get("_rj"), hide=i.ref.startswith("#"), bold=True)})',
                     f'(property "Value" {q(i.value)} (at {fmt(vx)} {fmt(vy)} {i.fang}) {eff(1.27, i.fields.get("_vj"), hide=i.hide_value)})',
                     f'(property "Footprint" "" (at {fmt(i.x)} {fmt(i.y)} 0) {eff(hide=True)})',
                     f'(property "Datasheet" "" (at {fmt(i.x)} {fmt(i.y)} 0) {eff(hide=True)})']
            k = 4
            for fname, fv in i.fields.items():
                if fname.startswith('_'): continue
                val, at, show = fv
                props.append(f'(property {q(fname)} {q(val)} (at {fmt(at[0])} {fmt(at[1])} 0) {eff(1.27, i.fields.get("_vj"), hide=not show)})')
                k += 1
            pins = ' '.join(f'(pin {q(n)} (uuid {U()}))' for n in i.sym.pins)
            mir = f' (mirror {i.mirror})' if i.mirror else ''
            out.append(f'  (symbol (lib_id {q(i.sym.lib_id)}) (at {fmt(i.x)} {fmt(i.y)} {i.rot}){mir} (unit 1)\n'
                       f'    (in_bom yes) (on_board yes) (dnp no)\n    (uuid {U()})\n    ' + '\n    '.join(props) +
                       f'\n    {pins}\n    (instances (project {q(project)} (path "/{self.root}" (reference {q(i.ref)}) (unit 1)))))')
        out.append(f'  (sheet_instances (path "/" (page "1")))')
        out.append(')')
        open(path, 'w').write('\n'.join(out) + '\n')
