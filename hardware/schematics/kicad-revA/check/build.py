"""Builds SmartSafetyDevice.kicad_sch (KiCad 7, A3) for the Smart Safety Device, firmware 1.2.0."""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kisch import Sch, module_symbol, std_symbol, snap

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'SmartSafetyDevice')
S = Sch('A3')
S.title = {'title': 'Smart Safety Device: Band (wearable) and Hub (portable unit)',
           'date': '2026-10-10', 'rev': 'A',
           'comments': {1: 'Complete wiring schematic, both units',
                        2: 'Pin map from firmware Band_S3 / Hub_WROOM32 v1.2.0',
                        3: 'Dashed boxes = PROPOSED, not yet built or tested',
                        4: 'Drawn and netlist-checked in KiCad 7.0.11'}}
NC_DONE = set()

# ---------------- standard symbols ----------------
R = std_symbol('Device', 'R')
CP = std_symbol('Device', 'C_Polarized')
DS = std_symbol('Device', 'D_Schottky')
BAT = std_symbol('Device', 'Battery_Cell')
PB = std_symbol('Switch', 'SW_Push')
SPDT = std_symbol('Switch', 'SW_SPDT')
SPST = std_symbol('Switch', 'SW_SPST')
PWR = {}
def pwr(net, at, rot=0):
    """Power port for a named rail. GND-style for grounds, bar-style for supplies."""
    if net not in PWR:
        base = 'GND' if net.startswith('GND') else '+5V'
        PWR[net] = std_symbol('power', base, new_id='SSD:' + net, rename_pin=net, value=net)
    n = len([i for i in S.insts if i.ref.startswith('#PWR')]) + 1
    sym = PWR[net]
    i = S.place(sym, f'#PWR{n:03d}', net, at[0], at[1], rot, hide_value=False)
    # value text placement
    if net.startswith('GND'):
        off = {0: (0, 5.2), 90: (3.8, 0), 270: (-3.8, 0), 180: (0, -5.2)}[rot]
        i.fields['_vj'] = {0: None, 90: 'left', 270: 'right', 180: None}[rot]
    else:
        off = {0: (0, -4.6), 90: (-3.6, 0), 270: (3.6, 0), 180: (0, 4.6)}[rot]
        i.fields['_vj'] = {0: None, 90: 'right', 270: 'left', 180: None}[rot]
    i.val_at = (at[0] + off[0], at[1] + off[1])
    i.ref_at = (at[0], at[1])
    return i

def hide_ref_pwr():
    pass

def nc(inst, pin):
    S.nc(inst.p(pin)); NC_DONE.add((inst.ref, pin))

def stub_label(inst, pin, name, length=5.08, side=None):
    """Short wire from a pin, then a net label at its end. Side = direction the wire leaves the pin."""
    x, y = inst.p(pin)
    side = side or ('L' if x < inst.x else 'R')
    dx = -length if side == 'L' else length
    S.wire((x, y), (x + dx, y))
    S.label(name, (x + dx, y), side)

def wired_label(a, b, name, at_frac=0.12):
    """Straight wire a->b with a label sitting on it near a."""
    S.wire(a, b)
    x = snap(a[0] + (b[0] - a[0]) * at_frac) if a[1] == b[1] else a[0]
    y = a[1] if a[1] == b[1] else snap(a[1] + (b[1] - a[1]) * at_frac)
    S.label(name, (x, y), 'R')

def text_block(lines, at, size=1.27, step=None, bold_first=False):
    step = step or size * 1.75
    for k, ln in enumerate(lines):
        S.text(ln, (at[0], at[1] + k * step), size=size, bold=(bold_first and k == 0))

# ================================================================== BAND
BAND_X0, BAND_Y0, BAND_X1, BAND_Y1 = 12.7, 22.86, 163.83, 199.39
S.rect((BAND_X0, BAND_Y0), (BAND_X1, BAND_Y1), width=0.35)
S.text('BAND (WEARABLE UNIT)', (BAND_X0 + 2.54, BAND_Y0 + 5.08), size=2.5, bold=True)
S.text('Worn on the body. Detects danger and raises the alarm. Talks to the hub by radio only (ESP-NOW, 2.4 GHz).',
       (BAND_X0 + 2.54, BAND_Y0 + 8.89), size=1.27)

s3 = S.lib(module_symbol('SSD:ESP32-S3_SuperMini', width=30.48,
    left=[('L1', 'TX=GPIO43', 'bidirectional'), ('L2', 'RX=GPIO44', 'bidirectional'), ('L3', 'GPIO1', 'bidirectional'),
          ('L4', 'GPIO2', 'bidirectional'), ('L5', 'GPIO3', 'bidirectional'), ('L6', 'GPIO4', 'bidirectional'),
          ('L7', 'GPIO5', 'bidirectional'), ('L8', 'GPIO6', 'bidirectional'), ('L9', 'GPIO7', 'bidirectional')],
    right=[('R1', '5V', 'power_in'), ('R2', 'GND', 'power_in'), ('R3', '3V3', 'power_out'), ('R4', 'GPIO13', 'bidirectional'),
           ('R5', 'GPIO12', 'bidirectional'), ('R6', 'GPIO11', 'bidirectional'), ('R7', 'GPIO10', 'bidirectional'),
           ('R8', 'GPIO9', 'bidirectional'), ('R9', 'GPIO8', 'bidirectional')]))
U1 = S.place(s3, 'U1', 'ESP32-S3 SuperMini', 88.9, 80.01, ref_at=(73.66 + 1.27, 64.77), val_at=(88.9, 95.25))
U1.fields['_rj'] = 'left'
text_block(['ESP32-S3FH4R2: 4 MB flash, 2 MB PSRAM', 'On board: USB-C, 3.3 V LDO, BOOT + RST,', 'WS2812 RGB LED on GPIO48 (not on header).', 'GPIO1 (L3) spare: analog-mic option.'],
           (74.93, 99.06))

# INMP441 microphone (left of U1, wires straight across to GPIO4/5/6)
mic = S.lib(module_symbol('SSD:INMP441_Module', width=12.7,
    right=[('3', 'SCK', 'input'), ('2', 'WS', 'input'), ('4', 'SD', 'output')],
    left=[('5', 'VDD', 'power_in'), ('1', 'L/R', 'input'), ('6', 'GND', 'power_in')]))
U2 = S.place(mic, 'U2', 'INMP441 I2S mic', 41.91, 85.09, ref_at=(35.56, 77.47), val_at=(41.91, 93.98))
U2.fields['_rj'] = 'left'
for pin, net in (('3', 'I2S_SCK'), ('2', 'I2S_WS'), ('4', 'I2S_SD')):
    a = U2.p(pin); b = (U1.p({'3': 'L6', '2': 'L7', '4': 'L8'}[pin]))
    wired_label(a, b, net, 0.2)
S.wire(U2.p('5'), (29.21, U2.p('5')[1]), (29.21, 77.47)); pwr('+3V3_BAND', (29.21, 77.47))
S.wire(U2.p('1'), (29.21, U2.p('1')[1]), (29.21, 91.44))
S.wire(U2.p('6'), (29.21, U2.p('6')[1])); pwr('GND_BAND', (29.21, 91.44))
text_block(['Mic module, 3.3 V. L/R to GND:', 'left I2S slot (firmware reads left).'], (17.78, 101.6))

# U1 left side
stub_label(U1, 'L4', 'BAT_SENSE', 7.62)
stub_label(U1, 'L9', 'PANIC_BTN', 7.62)
for p in ('L1', 'L2', 'L3', 'L5'): nc(U1, p)

# U1 right side: power
x5, y5 = U1.p('R1'); S.wire((x5, y5), (116.84, y5), (116.84, 64.77)); pwr('+5V_BAND', (116.84, 64.77))
xg, yg = U1.p('R2'); S.wire((xg, yg), (110.49, yg)); pwr('GND_BAND', (110.49, yg), 90)
x3, y3 = U1.p('R3'); S.wire((x3, y3), (130.81, y3), (130.81, 64.77)); pwr('+3V3_BAND', (130.81, 64.77))
for p in ('R4', 'R5', 'R6'): nc(U1, p)

# OLED (right of U1, wires straight to GPIO10 / GPIO9)
oled = S.lib(module_symbol('SSD:OLED_1.3in_I2C', width=22.86, tb_right=True,
    left=[('3', 'SCK', 'input'), ('4', 'SDA', 'bidirectional')],
    top=[('1', 'VDD', 'power_in')], bottom=[('2', 'GND', 'power_in')]))
U4 = S.place(oled, 'U4', 'OLED 1.3in I2C', 148.59, 86.36, ref_at=(137.16, 78.74), val_at=(137.16, 94.62))
U4.fields['_rj'] = 'left'; U4.fields['_vj'] = 'left'
wired_label(U1.p('R7'), U4.p('3'), 'OLED_SCL', 0.25)
wired_label(U1.p('R8'), U4.p('4'), 'OLED_SDA', 0.25)
pwr('+3V3_BAND', U4.p('1')); pwr('GND_BAND', U4.p('2'))
text_block(['SH1106, I2C addr 0x3C, 3.3 V', '(SSD1306: change 1 line, README)'], (130.81, 104.14))

# vibration sensor
vib = S.lib(module_symbol('SSD:SW-420_Module', width=22.86, tb_right=True,
    left=[('3', 'DO', 'output')], top=[('1', 'VCC', 'power_in')], bottom=[('2', 'GND', 'power_in')]))
U3 = S.place(vib, 'U3', 'Vibration module', 109.22, 121.92, ref_at=(99.06, 114.3), val_at=(99.06, 129.54))
U3.fields['_rj'] = 'left'; U3.fields['_vj'] = 'left'
stub_label(U1, 'R9', 'VIB_DO', 7.62)
S.wire(U3.p('3'), (88.9, U3.p('3')[1])); S.label('VIB_DO', (88.9, U3.p('3')[1]), 'L')
pwr('+3V3_BAND', U3.p('1')); pwr('GND_BAND', U3.p('2'))
text_block(['3-pin, digital out only (SW-420 type).', 'DO pulses on shock. 3.3 V supply.'], (124.46, 120.65))

# panic button
SW1 = S.place(PB, 'SW1', 'Panic button', 45.72, 116.84, ref_at=(45.72, 113.03), val_at=(45.72, 120.65))
S.wire(SW1.p('1'), (35.56, 116.84)); S.label('PANIC_BTN', (35.56, 116.84), 'L')
S.wire(SW1.p('2'), (55.88, 116.84), (55.88, 120.65)); pwr('GND_BAND', (55.88, 120.65))
text_block(['6x6 mm tactile, normally open. Internal pull-up on GPIO7.', 'Short press = PANIC. Hold 0.7 s = next face. Hold 3 s = PANIC.'],
           (17.78, 129.54), size=1.0)

# ---- band power (PROPOSED) ----
S.rect((15.24, 139.7), (161.29, 196.85), dashed=True, width=0.3)
S.text('PROPOSED: band battery supply (not yet built or tested)', (17.78, 143.51), size=1.5, bold=True)
tp = S.lib(module_symbol('SSD:TP4056_Charger_Module', width=20.32,
    left=[('3', 'B+', 'power_in'), ('4', 'B-', 'power_in')], right=[('5', 'OUT+', 'power_out'), ('6', 'OUT-', 'power_out')],
    top=[('1', 'IN+', 'power_in'), ('2', 'IN-', 'power_in')]))
U5 = S.place(tp, 'U5', 'TP4056+DW01A module', 50.8, 162.56, ref_at=(40.64, 154.94), val_at=(50.8, 170.18))
U5.fields['_rj'] = 'left'
nc(U5, '1'); nc(U5, '2')
BT1 = S.place(BAT, 'BT1', 'Li-ion 1S 3.7 V', 25.4, 162.56, ref_at=(22.86, 160.02), val_at=(26.67, 172.72))
BT1.fields['_rj'] = 'right'
bp, bm = BT1.p('1'), BT1.p('2')
S.wire(bp, (bp[0], 156.21), (34.29, 156.21), (34.29, U5.p('3')[1]), U5.p('3'))
S.wire(bm, (bm[0], 168.91), (36.83, 168.91), (36.83, U5.p('4')[1]), U5.p('4'))
SW2 = S.place(SPDT, 'SW2', 'Slide SPDT', 78.74, U5.p('5')[1], ref_at=(78.74, 155.0), val_at=(78.74, 168.91))
S.wire(U5.p('5'), SW2.p('2'))
nc(SW2, '3')
D1 = S.place(DS, 'D1', 'SS14', 101.6, SW2.p('1')[1], rot=180, ref_at=(101.6, SW2.p('1')[1] - 3.3), val_at=(101.6, SW2.p('1')[1] + 4.0))
S.wire(SW2.p('1'), D1.p('2'))
k = D1.p('1'); S.wire(k, (111.76, k[1]), (111.76, 151.13)); pwr('+5V_BAND', (111.76, 151.13))
og = U5.p('6'); S.wire(og, (66.04, og[1]), (66.04, 170.18)); pwr('GND_BAND', (66.04, 170.18))
# battery sense divider (agreed, optional fit) from the switched cell voltage
R1 = S.place(R, 'R1', '100k 1%', 90.17, SW2.p('1')[1] + 3.81, ref_at=(92.71, SW2.p('1')[1] + 3.0), val_at=(92.71, SW2.p('1')[1] + 5.0))
R1.fields['_rj'] = 'left'; R1.fields['_vj'] = 'left'
R2 = S.place(R, 'R2', '100k 1%', 90.17, R1.p('2')[1] + 7.62 + 0, ref_at=(92.71, R1.p('2')[1] + 6.8), val_at=(92.71, R1.p('2')[1] + 8.8))
R2.fields['_rj'] = 'left'; R2.fields['_vj'] = 'left'
S.wire(R1.p('2'), R2.p('1'))
mid = (90.17, R1.p('2')[1] + 2.54)
S.wire(mid, (99.06, mid[1])); S.label('BAT_SENSE', (99.06, mid[1]), 'R')
pwr('GND_BAND', R2.p('2'))
text_block(['BT1: 1S Li-ion/LiPo 3.7 V nom, 4.2 V max, 500-1000 mAh, with protection PCB.',
            'U5: TP4056 charger + DW01A/FS8205A protection, USB-C input on the module (IN+/IN- pads unused).',
            '    Default 1 A charge (R_PROG 1.2k). For a cell under 1000 mAh fit R_PROG 3k (about 400 mA).',
            'SW2: power switch, rated >= 0.5 A. D1: Schottky 1 A 40 V, stops USB 5 V feeding back into the battery.',
            'Runs to about 3.6 V cell (D1 drop + on-board LDO). R1/R2: agreed optional battery sense,',
            'fit both and set BAT_ADC_PIN 2 in Band_S3.ino (firmware doubles the reading).'],
           (17.78, 184.15), size=1.0, step=1.75)

# ================================================================== HUB
HUB_X0, HUB_Y0, HUB_X1, HUB_Y1 = 167.64, 22.86, 408.94, 199.39
S.rect((HUB_X0, HUB_Y0), (HUB_X1, HUB_Y1), width=0.35)
S.text('HUB (PORTABLE UNIT)', (HUB_X0 + 2.54, HUB_Y0 + 5.08), size=2.5, bold=True)
S.text('Carried by the user. Sends SMS with location (A9 + GPS), logs events, LCD, buzzer, phone app and Google Sheets upload over Wi-Fi.',
       (HUB_X0 + 2.54, HUB_Y0 + 8.89), size=1.27)

dk = S.lib(module_symbol('SSD:ESP32_DevKit_V1_30pin', width=33.02,
    left=[('L1', 'EN', 'input'), ('L2', 'VP=GPIO36', 'input'), ('L3', 'VN=GPIO39', 'input'), ('L4', 'D34', 'input'),
          ('L5', 'D35', 'input'), ('L6', 'D32', 'bidirectional'), ('L7', 'D33', 'bidirectional'), ('L8', 'D25=GPIO25', 'bidirectional'),
          ('L9', 'D26=GPIO26', 'bidirectional'), ('L10', 'D27=GPIO27', 'bidirectional'), ('L11', 'D14', 'bidirectional'),
          ('L12', 'D12', 'bidirectional'), ('L13', 'D13', 'bidirectional'), ('L14', 'GND', 'power_in'), ('L15', 'VIN', 'power_in')],
    right=[('R1', 'D23', 'bidirectional'), ('R2', 'D22=GPIO22', 'bidirectional'), ('R3', 'TX0=GPIO1', 'bidirectional'),
           ('R4', 'RX0=GPIO3', 'bidirectional'), ('R5', 'D21=GPIO21', 'bidirectional'), ('R6', 'D19', 'bidirectional'),
           ('R7', 'D18', 'bidirectional'), ('R8', 'D5', 'bidirectional'), ('R9', 'TX2=GPIO17', 'bidirectional'),
           ('R10', 'RX2=GPIO16', 'bidirectional'), ('R11', 'D4', 'bidirectional'), ('R12', 'D2', 'bidirectional'),
           ('R13', 'D15', 'bidirectional'), ('R14', 'GND', 'power_in'), ('R15', '3V3', 'power_out')]))
U6 = S.place(dk, 'U6', 'DOIT ESP32 DevKit V1 (30-pin)', 279.4, 100.33, ref_at=(262.89 + 1.27, 77.47), val_at=(279.4, 123.19))
U6.fields['_rj'] = 'left'
text_block(['ESP32-WROOM-32 module. On board: USB (CP2102/CH340), AMS1117-3.3,',
            'EN button, BOOT button (GPIO0) = HUB BUTTON: short = next LCD page /',
            'silence siren, hold 2 s = acknowledge alert. Blue LED on GPIO2 (D2).', 'TX0/RX0 = USB programming port: leave free.'], (257.81, 127.0), size=1.0)
for p in ('L1', 'L2', 'L3', 'L4', 'L5', 'L6', 'L7', 'L11', 'L12', 'L13', 'R1', 'R3', 'R4', 'R6', 'R7', 'R8', 'R11', 'R12', 'R13'):
    nc(U6, p)
stub_label(U6, 'L8', 'BUZZER', 7.62)
x, y = U6.p('L14'); S.wire((x, y), (x - 3.81, y)); pwr('GND_HUB', (x - 3.81, y), 270)
x, y = U6.p('L15'); S.wire((x, y), (x - 3.81, y)); pwr('+5V_HUB', (x - 3.81, y), 90)
x, y = U6.p('R14'); S.wire((x, y), (x + 3.81, y)); pwr('GND_HUB', (x + 3.81, y), 90)
x, y = U6.p('R15'); S.wire((x, y), (x + 3.81, y)); pwr('+3V3_HUB', (x + 3.81, y), 270)

# A9 board
a9 = S.lib(module_symbol('SSD:A9_GSM_DevBoard', width=27.94, hide_numbers=True,
    right=[('UTX', 'UTX', 'output'), ('URX', 'URX', 'input')],
    left=[('5V', '5V', 'power_in'), ('GND', 'GND', 'power_in'), ('VBAT', 'VBAT', 'power_in'), ('HST_TX', 'HST_TX', 'output'),
          ('HST_RX', 'HST_RX', 'input')]))
U7 = S.place(a9, 'U7', 'Ai-Thinker A9 dev board', 209.55, 107.95, ref_at=(195.58 + 1.27, 97.79), val_at=(209.55, 118.11))
U7.fields['_rj'] = 'left'
text_block(['A9 GSM/GPRS (2G), no GPS. 5 V input via on-board DC-DC.', 'UART logic 2.8 V: R3/R4 divide ESP32 TX 3.3 V to 2.2 V.', 'On board: SIM holder, GSM antenna,',
            'POWER KEY (hold ~3 s if it does not start), RESET, micro-USB.', 'Header positions vary by board: wire by silkscreen label.'],
           (186.69, 121.92), size=1.0)
wired_label(U7.p('UTX'), U6.p('L9'), 'A9_TX', 0.08)
R3 = S.place(R, 'R3', '1k', 243.84, U6.p('L10')[1], rot=270, ref_at=(243.84, U6.p('L10')[1] - 2.0), val_at=(243.84, U6.p('L10')[1] + 3.3))
R4 = S.place(R, 'R4', '2k', 236.22, U6.p('L10')[1] + 3.81, ref_at=(238.76, U6.p('L10')[1] + 3.2), val_at=(238.76, U6.p('L10')[1] + 5.2))
R4.fields['_rj'] = 'left'; R4.fields['_vj'] = 'left'
S.wire(R3.p('1'), U6.p('L10')); S.label('A9_RX_3V3', (R3.p('1')[0] + 0.0, U6.p('L10')[1]), 'R')
S.wire(R3.p('2'), U7.p('URX')); S.label('A9_RX', (U7.p('URX')[0] + 1.27, U7.p('URX')[1]), 'R')
pwr('GND_HUB', R4.p('2'))
x, y = U7.p('5V'); S.wire((x, y), (176.53, y), (176.53, 99.06)); pwr('+5V_HUB', (176.53, 99.06))
C2 = S.place(CP, 'C2', '1000uF 16V', 181.61, y + 3.81, ref_at=(183.52, y + 3.0), val_at=(179.7, y + 5.0))
C2.fields['_rj'] = 'left'; C2.fields['_vj'] = 'right'
x, y = U7.p('GND'); S.wire((x, y), (190.5, y), (190.5, 113.03))
S.wire(C2.p('2'), (181.61, 113.03), (190.5, 113.03)); pwr('GND_HUB', (190.5, 113.03))
for p in ('VBAT', 'HST_TX', 'HST_RX'): nc(U7, p)

# buzzer
bz = S.lib(module_symbol('SSD:Buzzer_Active_Module', width=25.4, tb_left=True,
    right=[('2', 'I/O', 'input')], top=[('1', 'VCC', 'power_in')], bottom=[('3', 'GND', 'power_in')]))
U11 = S.place(bz, 'U11', 'Buzzer module', 231.14, 74.93, ref_at=(226.06, 67.31), val_at=(226.06, 82.55))
U11.fields['_rj'] = 'left'; U11.fields['_vj'] = 'left'
stub_label(U11, '2', 'BUZZER', 7.62)
pwr('+3V3_HUB', U11.p('1')); pwr('GND_HUB', U11.p('3'))
text_block(['3-pin active buzzer, 3.3 V supply. Many I/O modules', 'sound on LOW: then set BUZZER_ACTIVE_LOW 1 (Buzzer.h)'],
           (212.09, 50.8), size=1.0)

# GPS
gps = S.lib(module_symbol('SSD:GPS_Module_UART', width=27.94, tb_right=True,
    left=[('2', 'RX', 'input'), ('3', 'TX', 'output')], top=[('1', 'VCC', 'power_in')], bottom=[('4', 'GND', 'power_in')]))
U8 = S.place(gps, 'U8', 'GPS module (AT6558)', 346.71, 104.14, ref_at=(332.74, 95.25), val_at=(332.74, 112.39))
U8.fields['_rj'] = 'left'; U8.fields['_vj'] = 'left'
wired_label(U6.p('R9'), U8.p('2'), 'GPS_RX', 0.3)
wired_label(U6.p('R10'), U8.p('3'), 'GPS_TX', 0.3)
pwr('+5V_HUB', U8.p('1')); pwr('GND_HUB', U8.p('4'))
text_block(['Sold as NEO-6M (GY-GPS6MV2 type), chip AT6558:', 'GPS + BeiDou, $GN sentences, 9600 baud.', 'VCC 5 V to its on-board 3.3 V regulator;',
            'UART at 3.3 V. Patch antenna on module.'], (332.74, 123.19), size=1.0)

# I2C level shifter + LCD
ls = S.lib(module_symbol('SSD:I2C_Level_Shifter_4ch', width=15.24,
    left=[('1', 'LV1', 'bidirectional'), ('2', 'LV2', 'bidirectional'), ('3', 'LV', 'power_in'), ('4', 'GND', 'power_in'),
          ('5', 'LV3', 'bidirectional'), ('6', 'LV4', 'bidirectional')],
    right=[('7', 'HV1', 'bidirectional'), ('8', 'HV2', 'bidirectional'), ('9', 'HV', 'power_in'), ('10', 'GND', 'power_in'),
           ('11', 'HV3', 'bidirectional'), ('12', 'HV4', 'bidirectional')]))
U9 = S.place(ls, 'U9', 'I2C level shifter', 342.9, 69.85, ref_at=(335.28 + 1.27, 58.42), val_at=(342.9, 81.28))
U9.fields['_rj'] = 'left'
stub_label(U6, 'R2', 'SCL_3V3', 7.62)
stub_label(U6, 'R5', 'SDA_3V3', 7.62)
stub_label(U9, '1', 'SCL_3V3', 7.62)
stub_label(U9, '2', 'SDA_3V3', 7.62)
x, y = U9.p('3'); S.wire((x, y), (x - 3.81, y)); pwr('+3V3_HUB', (x - 3.81, y), 90)
x, y = U9.p('4'); S.wire((x, y), (x - 3.81, y)); pwr('GND_HUB', (x - 3.81, y), 270)
x, y = U9.p('9'); S.wire((x, y), (x + 3.81, y)); pwr('+5V_HUB', (x + 3.81, y), 270)
x, y = U9.p('10'); S.wire((x, y), (x + 3.81, y)); pwr('GND_HUB', (x + 3.81, y), 90)
for p in ('5', '6', '11', '12'): nc(U9, p)
lcd = S.lib(module_symbol('SSD:LCD1602_PCF8574', width=27.94, tb_right=True,
    left=[('4', 'SCL', 'input'), ('3', 'SDA', 'bidirectional')], top=[('2', 'VCC', 'power_in')], bottom=[('1', 'GND', 'power_in')]))
U10 = S.place(lcd, 'U10', 'LCD 16x2 + PCF8574', 387.35, U9.p('7')[1] + 1.27, ref_at=(373.38, 58.42), val_at=(373.38, 76.2))
U10.fields['_rj'] = 'left'; U10.fields['_vj'] = 'left'
wired_label(U9.p('7'), U10.p('4'), 'SCL_5V', 0.25)
wired_label(U9.p('8'), U10.p('3'), 'SDA_5V', 0.25)
pwr('+5V_HUB', U10.p('2')); pwr('GND_HUB', U10.p('1'))
text_block(['U9: 4-channel BSS138 bidirectional shifter (BOB-12009 type),', '10k pull-ups on both sides on the module.',
            'U10: HD44780 16x2, PCF8574 backpack, I2C 0x27 (or 0x3F),', '5 V side only. No 5 V pull-ups reach the ESP32.'],
           (320.04, 40.64), size=1.0)

# ---- hub power (PROPOSED) ----
S.rect((172.72, 142.24), (306.07, 196.85), dashed=True, width=0.3)
S.text('PROPOSED: hub battery supply (not yet built or tested)', (175.26, 146.05), size=1.5, bold=True)
U12 = S.place(tp, 'U12', 'TP4056+DW01A module', 215.9, 162.56, ref_at=(205.74, 154.94), val_at=(215.9, 170.18))
U12.fields['_rj'] = 'left'
nc(U12, '1'); nc(U12, '2')
BT2 = S.place(BAT, 'BT2', '18650 Li-ion 3.7 V', 190.5, 162.56, ref_at=(187.96, 160.02), val_at=(193.04, 172.72))
BT2.fields['_rj'] = 'right'
bp, bm = BT2.p('1'), BT2.p('2')
S.wire(bp, (bp[0], 156.21), (199.39, 156.21), (199.39, U12.p('3')[1]), U12.p('3'))
S.wire(bm, (bm[0], 168.91), (201.93, 168.91), (201.93, U12.p('4')[1]), U12.p('4'))
SW3 = S.place(SPST, 'SW3', 'Power switch', 238.76, U12.p('5')[1], ref_at=(238.76, U12.p('5')[1] - 4.5), val_at=(238.76, U12.p('5')[1] + 3.3))
S.wire(U12.p('5'), SW3.p('1'))
og = U12.p('6'); S.wire(og, (229.87, og[1]), (229.87, 170.18)); pwr('GND_HUB', (229.87, 170.18))
bst = S.lib(module_symbol('SSD:Boost_5V_Module', width=20.32,
    left=[('1', 'VIN+', 'power_in'), ('2', 'VIN-', 'power_in')], right=[('3', 'VOUT+', 'power_out'), ('4', 'VOUT-', 'power_out')]))
U13 = S.place(bst, 'U13', '5 V boost module', 266.7, U12.p('5')[1] + 1.27, ref_at=(256.54 + 1.27, 155.0), val_at=(266.7, 170.18))
U13.fields['_rj'] = 'left'
S.wire(SW3.p('2'), U13.p('1'))
x, y = U13.p('2'); S.wire((x, y), (250.19, y), (250.19, 170.18)); pwr('GND_HUB', (250.19, 170.18))
x, y = U13.p('3'); S.wire((x, y), (285.75, y), (285.75, 153.67)); pwr('+5V_HUB', (285.75, 153.67))
x, y = U13.p('4'); S.wire((x, y), (283.21, y), (283.21, 170.18)); pwr('GND_HUB', (283.21, 170.18))
text_block(['BT2: 18650 Li-ion 3.7 V, >= 2500 mAh, protected, high-drain (>= 5 A).',
            'U12: TP4056 charger + DW01A protection, USB-C on the module, 1 A charge (IN+/IN- pads unused).',
            'SW3: power switch rated >= 3 A DC. U13: 5 V boost, input 3.0-4.2 V, >= 2.5 A continuous',
            '(example: TPS61088-based module). Load: A9 bursts up to 2 A + ESP32/LCD/GPS about 0.4 A.',
            'The DW01A trips near 3 A: C2 at the A9 must stay fitted. Switch the battery off while the',
            'DevKit USB is plugged in for programming (its USB 5 V and VIN would otherwise meet).'],
           (175.26, 178.44), size=1.0, step=1.75)

# ================================================================== NOTES + LEGEND
S.rect((12.7, 203.2), (297.18, 287.02), width=0.35)
notes = [
 'NOTES',
 '1. Two separate units with NO wires between them. They link by radio (ESP-NOW). Band MAC 90:DA:72:49:96:A0, hub MAC F0:24:F9:09:70:E4.',
 '   GND_BAND and GND_HUB are separate grounds; rails ending _BAND / _HUB exist only on that unit.',
 '2. Header numbering. U1 ESP32-S3 SuperMini, component side up, USB-C at top: L1-L9 = left column top to bottom (TX, RX, 1-7),',
 '   R1-R9 = right column top to bottom (5V, GND, 3V3, 13-8). Silkscreen numbers are GPIO numbers.',
 '   U6 DOIT DevKit V1 30-pin, component side up, antenna at top, USB at bottom: L1 (EN) to L15 (VIN), R1 (D23) to R15 (3V3).',
 '3. Module pin numbers (U2-U5, U8-U13) follow the most common breakout layout; makers differ. Always wire by the printed pin NAME.',
 '   U7 A9 board: header positions vary, so pin numbers are not shown; connect by silkscreen label (5V, GND, UTX, URX).',
 '4. Logic levels: all ESP32 GPIO are 3.3 V and NOT 5 V tolerant. A9 UART is 2.8 V: R3/R4 divide ESP32 TX to 2.2 V; A9 TX (2.8 V)',
 '   is read directly. The LCD runs on the 5 V side of U9 so its 5 V pull-ups never reach the ESP32.',
 '5. Power: never feed the A9 from ESP32 3V3 or a GPIO (2 A transmit bursts). C2 sits at the A9 board 5V pin. Fit the GSM antenna',
 '   before power-up; SIM with PIN disabled. GPS needs open sky for a first fix.',
 '6. On-board parts not drawn separately: USB, regulators, BOOT/EN/RST buttons, LEDs, SIM holder, antennas.',
 '7. X = pin intentionally not connected. Dot = junction. Wires crossing without a dot are NOT connected.',
 '   Net labels with the same name are the same wire (e.g. BUZZER, PANIC_BTN, SCL_3V3).',
 '8. Dashed boxes are PROPOSED additions (batteries, chargers, switches, D1, boost). Everything else is the agreed, firmware-mapped wiring.',
 '   R1/R2 are agreed but optional (battery reading). A9 PWR_KEY transistor control is optional and not drawn (no GPIO assigned yet).',
]
for k, ln in enumerate(notes):
    S.text(ln, (15.24, 208.28 + k * 4.35), size=1.27 if k else 1.8, bold=(k == 0))

S.rect((300.99, 203.2), (408.94, 250.19), width=0.35)
leg = ['SIGNAL MAP (firmware 1.2.0)',
       'BAND  GPIO4/5/6  I2S SCK/WS/SD  (INMP441)',
       'BAND  GPIO7      panic button to GND',
       'BAND  GPIO8      vibration DO',
       'BAND  GPIO9/10   OLED SDA/SCK (I2C)',
       'BAND  GPIO2      battery sense (optional)',
       'HUB   GPIO16/17  GPS TX/RX (UART2, 9600)',
       'HUB   GPIO26/27  A9 TX/RX (UART1, 115200)',
       'HUB   GPIO21/22  I2C SDA/SCL via U9 to LCD',
       'HUB   GPIO25     buzzer I/O',
       'HUB   GPIO0      on-board BOOT = hub button']
for k, ln in enumerate(leg):
    S.text(ln, (303.53, 208.28 + k * 3.9), size=1.27 if k else 1.6, bold=(k == 0))

S.write(OUT + '.kicad_sch', 'SmartSafetyDevice')
json.dump({'meta': {'filename': 'SmartSafetyDevice.kicad_pro', 'version': 1}, 'schematic': {}, 'sheets': [], 'text_variables': {}},
          open(OUT + '.kicad_pro', 'w'), indent=2)
json.dump(sorted(NC_DONE), open(OUT + '.nc.json', 'w'))
PROPOSED = {'BT1', 'U5', 'SW2', 'D1', 'BT2', 'U12', 'SW3', 'U13'}
DESC = {
 'U1': ('ESP32-S3 SuperMini (ESP32-S3FH4R2, 4 MB flash / 2 MB PSRAM)', 'Band controller, 5 V in, 3.3 V logic'),
 'U2': ('INMP441 I2S MEMS microphone module', '1.8-3.3 V, I2S, L/R to GND'),
 'U3': ('Vibration switch module, 3-pin, SW-420 type', '3.3-5 V, digital out'),
 'U4': ('1.3 in OLED 128x64, SH1106, I2C 0x3C', '3.3 V'),
 'SW1': ('Tactile push button 6x6 mm, normally open', 'Panic button to GND'),
 'R1': ('Resistor 100 kOhm 1 %', '0.125 W, battery sense top (optional fit)'),
 'R2': ('Resistor 100 kOhm 1 %', '0.125 W, battery sense bottom (optional fit)'),
 'U5': ('TP4056 + DW01A/FS8205A charger-protection module, USB-C', '1 A default charge (R_PROG 1.2k)'),
 'BT1': ('Li-ion/LiPo 1S cell with protection PCB', '3.7 V nom, 4.2 V max, 500-1000 mAh'),
 'SW2': ('Slide switch SPDT (e.g. SS12D00)', '>= 0.5 A'),
 'D1': ('SS14 Schottky diode', '1 A, 40 V'),
 'U6': ('DOIT ESP32 DevKit V1, 30-pin (ESP32-WROOM-32)', 'Hub controller, VIN 5 V, AMS1117 3.3 V'),
 'U7': ('Ai-Thinker A9 GSM/GPRS development board (5 V input)', '2 A transmit bursts, UART 2.8 V'),
 'U8': ('GPS module, AT6558 chip (sold as NEO-6M, GY-GPS6MV2 type)', 'VCC 3.3-5 V, UART 3.3 V, 9600 baud'),
 'U9': ('4-channel I2C level shifter, BSS138 (BOB-12009 type)', 'LV 3.3 V / HV 5 V'),
 'U10': ('LCD 16x2 HD44780 with PCF8574 I2C backpack, 0x27 or 0x3F', '5 V'),
 'U11': ('Active buzzer module, 3-pin', '3.3 V; set BUZZER_ACTIVE_LOW to match'),
 'R3': ('Resistor 1 kOhm 1 %', '0.125 W, A9 RX divider top'),
 'R4': ('Resistor 2 kOhm 1 %', '0.125 W, A9 RX divider bottom'),
 'C2': ('Aluminium electrolytic capacitor 1000 uF', '16 V, polarised, at A9 5V input'),
 'U12': ('TP4056 + DW01A/FS8205A charger-protection module, USB-C', '1 A charge'),
 'BT2': ('18650 Li-ion cell, protected, high-drain', '3.7 V, >= 2500 mAh, >= 5 A'),
 'SW3': ('Power switch SPST (rocker or slide)', '>= 3 A DC'),
 'U13': ('5 V boost converter module (e.g. TPS61088-based)', 'VIN 3.0-4.2 V, >= 2.5 A out'),
}
import csv
with open(OUT + '_BOM.csv', 'w', newline='') as f:
    w = csv.writer(f); w.writerow(['Unit', 'Reference', 'Value on sheet', 'Part', 'Rating / note', 'Status'])
    for i in sorted([i for i in S.insts if not i.ref.startswith('#')], key=lambda i: (0 if i.x < 165 else 1, ''.join(c for c in i.ref if c.isalpha()), int(''.join(c for c in i.ref if c.isdigit())))):
        unit = 'Hub' if i.x > 165 else 'Band'
        d = DESC[i.ref]
        w.writerow([unit, i.ref, i.value, d[0], d[1], 'PROPOSED' if i.ref in PROPOSED else ('Agreed, optional fit' if i.ref in ('R1', 'R2') else 'Agreed')])
lib = ['(kicad_symbol_lib (version 20220914) (generator kicad_symbol_editor)']
for k, v in S.libs.items():
    if k.startswith('SSD:'): lib.append('  ' + v.text.replace('(symbol "SSD:', '(symbol "', 1))
lib.append(')')
open(os.path.join(os.path.dirname(OUT), 'SSD.kicad_sym'), 'w').write('\n'.join(lib) + '\n')
open(os.path.join(os.path.dirname(OUT), 'sym-lib-table'), 'w').write(
    '(sym_lib_table\n  (lib (name "SSD")(type "KiCad")(uri "${KIPRJMOD}/SSD.kicad_sym")(options "")(descr "Smart Safety Device modules and rails"))\n)\n')
# dangling-end check: every wire end must meet a pin, another wire or a label
from collections import Counter
ends = Counter(); [ends.update([a, b]) for a, b in S.wires]
pins = set(S.all_pin_points()); labels = set(S.label_pts)
dangling = [p for p, c in ends.items() if c == 1 and p not in pins and p not in labels]
pin_on_nc = [p for p in S.nc_pts if p not in pins]
def on_wire(p):
    return any((a[0] == b[0] == p[0] and min(a[1], b[1]) <= p[1] <= max(a[1], b[1])) or
               (a[1] == b[1] == p[1] and min(a[0], b[0]) <= p[0] <= max(a[0], b[0])) for a, b in S.wires)
lab_free = [p for p in labels if not on_wire(p)]
assert not dangling, ('dangling wire ends', dangling)
assert not pin_on_nc, ('no-connect flags not on a pin', pin_on_nc)
assert not lab_free, ('labels not on a wire', lab_free)
print('drawing check: no dangling wire ends, every X on a pin, every label on a wire')
print('written', OUT + '.kicad_sch', len(S.insts), 'symbols', len(S.wires), 'wires')
