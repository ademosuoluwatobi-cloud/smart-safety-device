"""Proteus-style pictorial schematic, A3 landscape, as SVG (mm units).
Records every pin, wire, junction and terminal so the drawing's connectivity can be verified against spec.py."""
import math, html

GREEN = '#1d6b2a'      # wires
TITLE = '#b00000'      # part titles (Proteus red)
INK = '#222222'

class Drawing:
    def __init__(self, w=420, h=297):
        self.w, self.h = w, h
        self.back, self.parts, self.wires_svg, self.front = [], [], [], []
        self.pins = {}          # (ref, pin) -> (x, y)
        self.segs = []          # wire segments ((x1,y1),(x2,y2))
        self.dots = set()
        self.terms = []         # (net name, (x, y))
        self.nc = set()
    # ---------------- primitives ----------------
    def raw(self, s, layer='parts'): getattr(self, layer).append(s)
    def rect(self, x, y, w, h, fill='none', stroke=INK, sw=0.3, rx=0, layer='parts', dash=None, opacity=None):
        d = f' stroke-dasharray="{dash}"' if dash else ''
        o = f' fill-opacity="{opacity}"' if opacity else ''
        self.raw(f'<rect x="{x:.2f}" y="{y:.2f}" width="{w:.2f}" height="{h:.2f}" rx="{rx}" fill="{fill}"{o} stroke="{stroke}" stroke-width="{sw}"{d}/>', layer)
    def circle(self, x, y, r, fill='none', stroke=INK, sw=0.3, layer='parts'):
        self.raw(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>', layer)
    def line(self, pts, stroke=INK, sw=0.3, layer='parts', fill='none', dash=None):
        d = ' '.join(f'{x:.2f},{y:.2f}' for x, y in pts)
        da = f' stroke-dasharray="{dash}"' if dash else ''
        self.raw(f'<polyline points="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" stroke-linejoin="round" stroke-linecap="round"{da}/>', layer)
    def text(self, x, y, s, size=1.6, fill=INK, anchor='start', weight='normal', rot=0, layer='parts', family='Arial, Helvetica, sans-serif', italic=False):
        t = f' transform="rotate({rot} {x:.2f} {y:.2f})"' if rot else ''
        st = ' font-style="italic"' if italic else ''
        self.raw(f'<text x="{x:.2f}" y="{y:.2f}" font-family="{family}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
                 f'font-weight="{weight}" style="white-space:pre"{st}{t}>{html.escape(s)}</text>', layer)
    # ---------------- electrical ----------------
    def pin(self, ref, pid, at, body_pt, label=None, label_side=None, label_fill=INK, size=1.45, show_num=None):
        """Lead from the body edge to a round terminal; the terminal centre is the connection point."""
        self.line([body_pt, at], stroke=INK, sw=0.3)
        self.circle(at[0], at[1], 0.55, fill='white', stroke=INK, sw=0.25)
        self.pins[(ref, pid)] = (round(at[0], 2), round(at[1], 2))
        if label:
            bx, by = body_pt
            if label_side == 'in-left': self.text(bx + 1.0, by + 0.5, label, size, label_fill)
            elif label_side == 'in-right': self.text(bx - 1.0, by + 0.5, label, size, label_fill, 'end')
            elif label_side == 'in-top': self.text(bx + 0.5, by + 1.2, label, size, label_fill, 'end', rot=-90)
            elif label_side == 'in-bottom': self.text(bx + 0.5, by - 1.0, label, size, label_fill, 'start', rot=-90)
        if show_num:
            ax, ay = at
            self.text(ax + show_num[0], ay + show_num[1], pid, 1.05, '#8a8a8a', show_num[2])
    def wire(self, *pts):
        pts = [(round(x, 2), round(y, 2)) for x, y in pts]
        for a, b in zip(pts, pts[1:]):
            assert a[0] == b[0] or a[1] == b[1], ('diagonal', a, b)
            self.segs.append((a, b))
        self.line(pts, stroke=GREEN, sw=0.35, layer='wires_svg')
    def dot(self, at):
        self.dots.add((round(at[0], 2), round(at[1], 2)))
    def nc_mark(self, ref, pid):
        x, y = self.pins[(ref, pid)]
        self.nc.add((ref, pid))
        self.line([(x - 0.9, y - 0.9), (x + 0.9, y + 0.9)], stroke='#2a4fb0', sw=0.3, layer='front')
        self.line([(x - 0.9, y + 0.9), (x + 0.9, y - 0.9)], stroke='#2a4fb0', sw=0.3, layer='front')
    def terminal(self, net, at, side='L', size=1.6):
        """Proteus-style named terminal (small circle + name). Same name = same connection."""
        x, y = round(at[0], 2), round(at[1], 2)
        self.terms.append((net, (x, y)))
        self.circle(x, y, 0.75, fill='white', stroke=GREEN, sw=0.3, layer='front')
        if side == 'L': self.text(x - 1.4, y + 0.55, net, size, INK, 'end', layer='front')
        elif side == 'R': self.text(x + 1.4, y + 0.55, net, size, INK, 'start', layer='front')
        elif side == 'U': self.text(x, y - 1.5, net, size, INK, 'middle', layer='front')
        else: self.text(x, y + 2.6, net, size, INK, 'middle', layer='front')
    def power(self, net, at, size=1.6):
        """Supply arrow pointing up (like the '12vdc' rail in Proteus)."""
        x, y = round(at[0], 2), round(at[1], 2)
        self.terms.append((net, (x, y)))
        self.line([(x, y), (x, y - 2.2)], stroke=GREEN, sw=0.35, layer='front')
        self.line([(x - 1.1, y - 2.2), (x, y - 3.6), (x + 1.1, y - 2.2), (x - 1.1, y - 2.2)], stroke=INK, sw=0.3, layer='front', fill='white')
        self.text(x, y - 4.4, net, size, INK, 'middle', layer='front')
    def ground(self, net, at, size=1.25, caption=True):
        x, y = round(at[0], 2), round(at[1], 2)
        self.terms.append((net, (x, y)))
        self.line([(x, y), (x, y + 1.6)], stroke=GREEN, sw=0.35, layer='front')
        for k, w in enumerate((2.0, 1.3, 0.6)):
            self.line([(x - w, y + 1.6 + k * 0.6), (x + w, y + 1.6 + k * 0.6)], stroke=INK, sw=0.35, layer='front')
        if caption: self.text(x, y + 4.6, net, size, '#555555', 'middle', layer='front')
    # ---------------- output ----------------
    def svg(self):
        body = '\n'.join(self.back + self.parts + self.wires_svg)
        dots = '\n'.join(f'<circle cx="{x}" cy="{y}" r="0.75" fill="{GREEN}"/>' for x, y in sorted(self.dots))
        return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}mm" height="{self.h}mm" viewBox="0 0 {self.w} {self.h}">\n'
                f'<rect width="{self.w}" height="{self.h}" fill="white"/>\n{body}\n{dots}\n' + '\n'.join(self.front) + '\n</svg>\n')

# ---------------- shared part graphics ----------------
def title(d, x, y, s, size=2.3, anchor='middle'):
    d.text(x, y, s, size, TITLE, anchor, 'bold')

def designator(d, x, y, ref, value=None, anchor='start', size=2.0):
    d.text(x, y, ref, size, INK, anchor, 'bold')
    if value: d.text(x, y + 2.3, value, 1.5, INK, anchor)

def screw(d, x, y):
    d.circle(x, y, 1.1, fill='#cfc6ad', stroke='#6b5d3e', sw=0.25)
    d.line([(x - 0.7, y), (x + 0.7, y)], stroke='#6b5d3e', sw=0.2)

def resistor_v(d, ref, value, x, y_top, length=12):
    """Vertical resistor: pin '1' top, '2' bottom. Box body like the example (R1 4.7K)."""
    y1, y2 = y_top, y_top + length
    d.line([(x, y1), (x, y1 + 3)], sw=0.3); d.line([(x, y2 - 3), (x, y2)], sw=0.3)
    d.rect(x - 1.1, y1 + 3, 2.2, length - 6, fill='#d8cfb6', stroke=INK, sw=0.3)
    d.pins[(ref, '1')] = (round(x, 2), round(y1, 2)); d.pins[(ref, '2')] = (round(x, 2), round(y2, 2))
    d.text(x + 2.0, y1 + length / 2 - 0.3, ref, 1.7, INK, 'start', 'bold')
    d.text(x + 2.0, y1 + length / 2 + 1.9, value, 1.45, INK)

def resistor_h(d, ref, value, x_left, y, length=12, p1='left', below=False):
    x1, x2 = x_left, x_left + length
    d.line([(x1, y), (x1 + 3, y)], sw=0.3); d.line([(x2 - 3, y), (x2, y)], sw=0.3)
    d.rect(x1 + 3, y - 1.1, length - 6, 2.2, fill='#d8cfb6', stroke=INK, sw=0.3)
    a, b = ((x1, y), (x2, y)) if p1 == 'left' else ((x2, y), (x1, y))
    d.pins[(ref, '1')] = (round(a[0], 2), round(a[1], 2)); d.pins[(ref, '2')] = (round(b[0], 2), round(b[1], 2))
    if below:
        d.text((x1 + x2) / 2, y + 3.6, ref, 1.7, INK, 'middle', 'bold'); d.text((x1 + x2) / 2, y + 5.8, value, 1.45, INK, 'middle')
    else:
        d.text((x1 + x2) / 2, y - 2.0, ref, 1.7, INK, 'middle', 'bold'); d.text((x1 + x2) / 2, y + 3.4, value, 1.45, INK, 'middle')

def cap_pol_v(d, ref, value, x, y_top, length=12, label_left=False):
    y1, y2 = y_top, y_top + length
    m = (y1 + y2) / 2
    d.line([(x, y1), (x, m - 0.8)], sw=0.3); d.line([(x, m + 0.8), (x, y2)], sw=0.3)
    d.line([(x - 2.4, m - 0.8), (x + 2.4, m - 0.8)], sw=0.45)
    d.raw(f'<path d="M {x-2.4:.2f} {m+1.6:.2f} Q {x:.2f} {m+0.4:.2f} {x+2.4:.2f} {m+1.6:.2f}" fill="none" stroke="{INK}" stroke-width="0.45"/>')
    d.text(x - 2.9, m - 1.6, '+', 1.8, INK, 'middle', 'bold')
    d.pins[(ref, '1')] = (round(x, 2), round(y1, 2)); d.pins[(ref, '2')] = (round(x, 2), round(y2, 2))
    if label_left:
        d.text(x - 3.4, m + 1.6, ref, 1.7, INK, 'end', 'bold'); d.text(x - 3.4, m + 3.8, value, 1.45, INK, 'end')
    else:
        d.text(x + 3.0, m - 0.5, ref, 1.7, INK, 'start', 'bold'); d.text(x + 3.0, m + 1.7, value, 1.45, INK)

def diode_h(d, ref, value, x_left, y, anode_left=True):
    """Schottky diode, horizontal, anode on the left. Pins: '1' = K, '2' = A (KiCad Device:D_Schottky numbering)."""
    x1, x2 = x_left, x_left + 12
    m = (x1 + x2) / 2
    d.line([(x1, y), (m - 1.5, y)], sw=0.3); d.line([(m + 1.5, y), (x2, y)], sw=0.3)
    d.line([(m - 1.5, y - 1.6), (m + 1.5, y), (m - 1.5, y + 1.6), (m - 1.5, y - 1.6)], sw=0.35, fill='#222')
    d.line([(m + 2.1, y - 1.9), (m + 2.1, y - 1.6), (m + 1.5, y - 1.6), (m + 1.5, y + 1.6), (m + 0.9, y + 1.6), (m + 0.9, y + 1.9)], sw=0.35)
    d.pins[(ref, '2')] = (round(x1, 2), round(y, 2)); d.pins[(ref, '1')] = (round(x2, 2), round(y, 2))
    d.text(m, y - 3.0, ref, 1.7, INK, 'middle', 'bold'); d.text(m, y + 3.8, value, 1.45, INK, 'middle')

def battery_v(d, ref, value, x, y_top):
    """Pin '1' = + (top), '2' = - (bottom)."""
    y1, y2 = y_top, y_top + 14
    d.line([(x, y1), (x, y1 + 5.2)], sw=0.3); d.line([(x, y1 + 8.8), (x, y2)], sw=0.3)
    d.line([(x - 3.0, y1 + 5.2), (x + 3.0, y1 + 5.2)], sw=0.45)
    d.line([(x - 1.6, y1 + 6.4), (x + 1.6, y1 + 6.4)], sw=0.9)
    d.line([(x - 3.0, y1 + 7.6), (x + 3.0, y1 + 7.6)], sw=0.45)
    d.line([(x - 1.6, y1 + 8.8), (x + 1.6, y1 + 8.8)], sw=0.9)
    d.text(x + 3.6, y1 + 4.6, '+', 1.9, INK, 'middle', 'bold')
    d.pins[(ref, '1')] = (round(x, 2), round(y1, 2)); d.pins[(ref, '2')] = (round(x, 2), round(y2, 2))
    d.text(x - 4.0, y1 + 6.4, ref, 1.8, INK, 'end', 'bold')
    for k, v in enumerate(value): d.text(x - 4.0, y1 + 8.6 + k * 2.0, v, 1.4, INK, 'end')

def switch_spdt(d, ref, value, x_left, y):
    """Common '2' on the left, throw '1' up-right (ON), throw '3' down-right."""
    c = (x_left, y); a = (x_left + 12, y - 3); b = (x_left + 12, y + 3)
    d.line([c, (x_left + 3, y)], sw=0.3); d.circle(x_left + 3.6, y, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 8.4, y - 3), a], sw=0.3); d.circle(x_left + 7.8, y - 3, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 8.4, y + 3), b], sw=0.3); d.circle(x_left + 7.8, y + 3, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 4.1, y - 0.3), (x_left + 7.6, y - 2.6)], sw=0.45)
    d.pins[(ref, '2')] = c; d.pins[(ref, '1')] = a; d.pins[(ref, '3')] = b
    d.text(x_left + 6, y - 5.6, ref, 1.8, INK, 'middle', 'bold'); d.text(x_left + 6, y + 7.0, value, 1.4, INK, 'middle')

def switch_spst(d, ref, value, x_left, y):
    d.line([(x_left, y), (x_left + 3.4, y)], sw=0.3); d.circle(x_left + 4.0, y, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 8.6, y), (x_left + 12, y)], sw=0.3); d.circle(x_left + 8.0, y, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 4.5, y - 0.3), (x_left + 8.2, y - 2.6)], sw=0.45)
    d.pins[(ref, '1')] = (x_left, y); d.pins[(ref, '2')] = (x_left + 12, y)
    d.text(x_left + 6, y - 4.4, ref, 1.8, INK, 'middle', 'bold'); d.text(x_left + 6, y + 3.6, value, 1.4, INK, 'middle')

def push_button(d, ref, value, x_left, y):
    """Proteus BUTTON: two contacts, bar and plunger. Pins '1' left, '2' right."""
    d.line([(x_left, y), (x_left + 3.4, y)], sw=0.3); d.circle(x_left + 4.0, y, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 8.6, y), (x_left + 12, y)], sw=0.3); d.circle(x_left + 8.0, y, 0.6, fill='white', sw=0.3)
    d.line([(x_left + 3.2, y - 1.8), (x_left + 8.8, y - 1.8)], sw=0.45)
    d.line([(x_left + 6, y - 1.8), (x_left + 6, y - 3.6)], sw=0.35)
    d.line([(x_left + 4.8, y - 3.6), (x_left + 7.2, y - 3.6)], sw=0.45)
    d.pins[(ref, '1')] = (x_left, y); d.pins[(ref, '2')] = (x_left + 12, y)
    d.text(x_left + 6, y - 5.4, ref, 1.8, INK, 'middle', 'bold'); d.text(x_left + 6, y + 3.6, value, 1.4, INK, 'middle')
