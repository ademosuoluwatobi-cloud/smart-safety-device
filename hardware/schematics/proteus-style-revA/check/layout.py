"""Smart Safety Device, Proteus-style pictorial schematic (A3). Same designators and connections as the KiCad Rev A sheet."""
import os, sys, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from draw import Drawing, title, designator, screw, resistor_v, resistor_h, cap_pol_v, diode_h, battery_v, \
    switch_spdt, switch_spst, push_button, GREEN, TITLE, INK

D = Drawing()
P = 3.0  # header pitch on the drawing (mm)

def board(ref, x, y, w, h, color, lab='#ffffff', left=(), right=(), top=(), bottom=(), lead=3.0, rx=1.2, stroke='#111', nums=False):
    D.rect(x, y, w, h, fill=color, stroke=stroke, sw=0.35, rx=rx)
    for pid, lab_txt, py in left:
        D.pin(ref, pid, (x - lead, py), (x, py), lab_txt, 'in-left', lab, show_num=(-1.0, -0.9, 'end') if nums else None)
    for pid, lab_txt, py in right:
        D.pin(ref, pid, (x + w + lead, py), (x + w, py), lab_txt, 'in-right', lab, show_num=(1.0, -0.9, 'start') if nums else None)
    for pid, lab_txt, px in top:
        D.pin(ref, pid, (px, y - lead), (px, y), lab_txt, 'in-top', lab, show_num=(0.9, -0.6, 'start') if nums else None)
    for pid, lab_txt, px in bottom:
        D.pin(ref, pid, (px, y + h + lead), (px, y + h), lab_txt, 'in-bottom', lab, show_num=(0.9, 1.6, 'start') if nums else None)

def beige_module(ref, name, x, y, w, h, left=(), right=(), top=()):
    """Power modules drawn like the example's beige PSU / buck boxes."""
    board(ref, x, y, w, h, '#eadfc4', INK, left=left, right=right, top=top, stroke='#6b5d3e', rx=0.8)
    screw(D, x + 3, y + 3); screw(D, x + w - 3, y + 3); screw(D, x + 3, y + h - 3); screw(D, x + w - 3, y + h - 3)
    D.rect(x + w / 2 - 4, y + 3.5, 8, 4.5, fill='#1d1d1d', stroke='#111', sw=0.2)
    D.rect(x + w / 2 - 6.5, y + h - 6.8, 3.2, 3.2, fill='#2340b0', stroke='#111', sw=0.2)
    D.text(x + w / 2, y + h / 2 + 2.2, name, 1.35, '#7a0000', 'middle', 'bold')

# ================================================================ header
D.text(210, 13, 'SMART SAFETY DEVICE: CIRCUIT DIAGRAM', 4.2, '#111', 'middle', 'bold')
D.text(210, 18, 'Band (wearable) and Hub (portable unit). Two separate units linked by radio (ESP-NOW). Firmware 1.2.0.', 1.9, '#333', 'middle')
D.rect(8, 22, 154, 178, stroke='#9a9a9a', sw=0.3, rx=1.5)
D.rect(166, 22, 246, 178, stroke='#9a9a9a', sw=0.3, rx=1.5)
D.text(12, 28, 'BAND (WEARABLE UNIT)', 3.0, TITLE, 'start', 'bold')
D.text(170, 28, 'HUB (PORTABLE UNIT)', 3.0, TITLE, 'start', 'bold')

# ================================================================ BAND
# U1 ESP32-S3 SuperMini (component side up, USB-C at top). L1-L9 left column, R1-R9 right column.
LY = [63 + i * P for i in range(9)]
s3_left = [('L1', 'TX', LY[0]), ('L2', 'RX', LY[1]), ('L3', '1', LY[2]), ('L4', '2', LY[3]), ('L5', '3', LY[4]),
           ('L6', '4', LY[5]), ('L7', '5', LY[6]), ('L8', '6', LY[7]), ('L9', '7', LY[8])]
s3_right = [('R1', '5V', LY[0]), ('R2', 'GND', LY[1]), ('R3', '3V3', LY[2]), ('R4', '13', LY[3]), ('R5', '12', LY[4]),
            ('R6', '11', LY[5]), ('R7', '10', LY[6]), ('R8', '9', LY[7]), ('R9', '8', LY[8])]
board('U1', 72, 54, 26, 42, '#24283b', left=s3_left, right=s3_right, nums=True)
D.rect(80, 51.5, 10, 4.5, fill='#c9c9c9', stroke='#555', sw=0.3, rx=1.5)       # USB-C
D.text(85, 54.6, 'USB-C', 1.1, '#333', 'middle')
D.rect(78.5, 70, 13, 13, fill='#bdbdbd', stroke='#555', sw=0.3, rx=0.4)
D.text(85, 76, 'ESP32', 1.6, '#333', 'middle', 'bold'); D.text(85, 78.3, 'S3FH4R2', 1.3, '#333', 'middle')
D.rect(82.6, 86, 4.8, 3, fill='#f2f2f2', stroke='#777', sw=0.2); D.text(85, 91.6, 'RGB GPIO48', 1.0, '#cfd3ff', 'middle')
D.rect(76, 59, 3, 2, fill='#888', stroke='#444', sw=0.2); D.rect(91, 59, 3, 2, fill='#888', stroke='#444', sw=0.2)
D.text(77.5, 63, 'BOOT', 0.9, '#cfd3ff', 'middle'); D.text(92.5, 63, 'RST', 0.9, '#cfd3ff', 'middle')
title(D, 85, 47.5, 'ESP32-S3 SUPERMINI')
designator(D, 72, 44.5, 'U1')

# U2 INMP441 microphone (straight wires to GPIO4/5/6)
board('U2', 28, 73, 14, 17, '#2d4486', left=[('5', 'VDD', 78), ('1', 'L/R', 81), ('6', 'GND', 84)],
      right=[('3', 'SCK', 78), ('2', 'WS', 81), ('4', 'SD', 84)])
D.circle(35, 87.6, 1.1, fill='#c0c0c0', stroke='#444', sw=0.25)
title(D, 35, 70.5, 'INMP441 MIC'); designator(D, 28, 67.5, 'U2')
for pid, pin, net in (('3', 'L6', 'I2S_SCK'), ('2', 'L7', 'I2S_WS'), ('4', 'L8', 'I2S_SD')):
    a = D.pins[('U2', pid)]; b = D.pins[('U1', pin)]
    D.wire(a, b); D.text(a[0] + 4.5, a[1] - 0.6, net, 1.2, '#4a4a4a')
D.wire(D.pins[('U2', '5')], (20, 78), (20, 74)); D.power('+3V3_BAND', (20, 74))
D.wire(D.pins[('U2', '1')], (20, 81), (20, 90)); D.ground('GND_BAND', (20, 90))
D.wire(D.pins[('U2', '6')], (20, 84)); D.dot((20, 84))
D.text(12, 99, 'L/R tied to GND: left I2S slot.', 1.4, '#333')

# U1 left side: terminals and unused pins
D.wire(D.pins[('U1', 'L4')], (60, LY[3])); D.terminal('BAT_SENSE', (60, LY[3]), 'L')
D.wire(D.pins[('U1', 'L9')], (60, LY[8])); D.terminal('PANIC_BTN', (60, LY[8]), 'L')
for p in ('L1', 'L2', 'L3', 'L5'): D.nc_mark('U1', p)
# U1 right side: power
D.wire(D.pins[('U1', 'R1')], (106, LY[0]), (106, 57)); D.power('+5V_BAND', (106, 57))
D.wire(D.pins[('U1', 'R2')], (109, LY[1])); D.terminal('GND_BAND', (109, LY[1]), 'R')
D.wire(D.pins[('U1', 'R3')], (130, LY[2]), (130, 57)); D.power('+3V3_BAND', (130, 57))
for p in ('R4', 'R5', 'R6'): D.nc_mark('U1', p)

# U4 OLED (pins drawn on the side facing U1; on the real board they are along the top edge)
board('U4', 128, 73, 28, 17, '#151515', left=[('1', 'VDD', 75), ('2', 'GND', 78), ('3', 'SCK', 81), ('4', 'SDA', 84)])
D.rect(134.5, 75, 19, 12, fill='#0b1b3c', stroke='#333', sw=0.3)
D.text(144, 80.5, '128 x 64', 1.4, '#7fd3ff', 'middle'); D.text(144, 83, 'SH1106', 1.2, '#7fd3ff', 'middle')
title(D, 142, 70.5, 'OLED 1.3" I2C'); designator(D, 156, 67.5, 'U4', anchor='end')
D.wire(D.pins[('U1', 'R7')], D.pins[('U4', '3')]); D.text(108, LY[6] - 0.6, 'OLED_SCL', 1.2, '#4a4a4a')
D.wire(D.pins[('U1', 'R8')], D.pins[('U4', '4')]); D.text(108, LY[7] - 0.6, 'OLED_SDA', 1.2, '#4a4a4a')
D.wire(D.pins[('U4', '1')], (120, 75)); D.terminal('+3V3_BAND', (120, 75), 'L', 1.4)
D.wire(D.pins[('U4', '2')], (120, 78)); D.terminal('GND_BAND', (120, 78), 'L', 1.4)
D.text(128, 94, 'I2C address 0x3C, 3.3 V', 1.35, '#333')

# U3 vibration sensor
D.wire(D.pins[('U1', 'R9')], (109, LY[8])); D.terminal('VIB_DO', (109, LY[8]), 'R')
board('U3', 122, 106, 28, 14, '#2350a8', left=[('1', 'VCC', 109), ('2', 'GND', 112), ('3', 'DO', 115)])
D.rect(131, 108.5, 7, 4.5, fill='#d9d9d9', stroke='#555', sw=0.3, rx=2); D.text(134.5, 111.6, 'SW-420', 1.0, '#333', 'middle')
D.rect(141, 108.5, 3.5, 3.5, fill='#2a6be0', stroke='#111', sw=0.2); D.rect(140.5, 114, 6, 3.4, fill='#1a1a1a', stroke='#111', sw=0.2)
title(D, 136, 103.5, 'VIBRATION SENSOR'); designator(D, 122, 100.5, 'U3')
D.wire(D.pins[('U3', '1')], (114, 109)); D.terminal('+3V3_BAND', (114, 109), 'L', 1.4)
D.wire(D.pins[('U3', '2')], (116, 112), (116, 117)); D.ground('GND_BAND', (116, 117), caption=False)
D.wire(D.pins[('U3', '3')], (111, 115), (111, 125)); D.terminal('VIB_DO', (111, 125), 'D', 1.4)
D.text(122, 123.5, '3-pin module, digital out only, 3.3 V', 1.35, '#333')

# SW1 panic button
push_button(D, 'SW1', 'PANIC BUTTON', 30, 116)
D.wire(D.pins[('SW1', '1')], (22, 116)); D.terminal('PANIC_BTN', (22, 116), 'L', 1.4)
D.wire(D.pins[('SW1', '2')], (48, 116), (48, 120)); D.ground('GND_BAND', (48, 120))
D.text(12, 128, 'Tactile, normally open. GPIO7 internal pull-up.', 1.35, '#333')
D.text(12, 130.4, 'Short press = PANIC, hold 0.7 s = next face, hold 3 s = PANIC.', 1.35, '#333')
D.text(56, 104.5, 'ESP32-S3FH4R2: 4 MB flash, 2 MB PSRAM.', 1.35, '#333', 'middle')
D.text(56, 106.9, 'GPIO1 (L3) spare: analog-mic option.', 1.35, '#333', 'middle')

# ---- band power (PROPOSED) ----
D.rect(11, 136, 148, 61, stroke='#b00000', sw=0.35, rx=1, dash='2,1.2')
D.text(14, 141.5, 'PROPOSED: BAND BATTERY SUPPLY (not yet built or tested)', 2.0, TITLE, 'start', 'bold')
battery_v(D, 'BT1', ['3.7V 1S Li-ion', '500-1000mAh'], 26, 150)
beige_module('U5', 'TP4056 CHARGER', 40, 148, 24, 18, left=[('3', 'B+', 153), ('4', 'B-', 156)],
             right=[('5', 'OUT+', 153), ('6', 'OUT-', 156)], top=[('1', 'IN+', 49), ('2', 'IN-', 55)])
D.text(64, 146.5, 'U5', 2.0, INK, 'end', 'bold')
D.nc_mark('U5', '1'); D.nc_mark('U5', '2')
D.wire(D.pins[('BT1', '1')], (26, 148), (33, 148), (33, 153), D.pins[('U5', '3')])
D.wire(D.pins[('BT1', '2')], (26, 168), (35, 168), (35, 156), D.pins[('U5', '4')])
switch_spdt(D, 'SW2', 'SLIDE SPDT', 76, 153)
D.wire(D.pins[('U5', '5')], D.pins[('SW2', '2')])
D.nc_mark('SW2', '3')
diode_h(D, 'D1', 'SS14', 98, 150)
D.wire(D.pins[('SW2', '1')], D.pins[('D1', '2')]); D.dot((93, 150))
D.wire(D.pins[('D1', '1')], (118, 150), (118, 146)); D.power('+5V_BAND', (118, 146))
D.wire(D.pins[('U5', '6')], (70, 156), (70, 162)); D.ground('GND_BAND', (70, 162))
resistor_v(D, 'R1', '100K', 93, 150, 12)
resistor_v(D, 'R2', '100K', 93, 166, 12)
D.wire(D.pins[('R1', '2')], D.pins[('R2', '1')]); D.dot((93, 164))
D.wire((93, 164), (104, 164)); D.terminal('BAT_SENSE', (104, 164), 'R', 1.4)
D.ground('GND_BAND', D.pins[('R2', '2')])
for k, ln in enumerate([
        'BT1: 1S Li-ion/LiPo with protection PCB. U5: TP4056 + DW01A module, charge from its USB-C (IN+/IN- pads unused).',
        'U5 charges at 1 A (R_PROG 1.2k): for a cell under 1000 mAh fit R_PROG 3k (about 400 mA).',
        'SW2 >= 0.5 A. D1 stops USB 5 V back-feeding the battery. Runs to about 3.6 V cell.',
        'R1/R2 (agreed, optional): battery sense. Fit both and set BAT_ADC_PIN 2 in Band_S3.ino.']):
    D.text(14, 184 + k * 2.6, ln, 1.35, '#333')

# ================================================================ HUB
# U6 DOIT ESP32 DevKit V1, 30-pin (antenna at top, USB at bottom)
HY = [64 + i * P for i in range(15)]
dk_left = [('L1', 'EN', HY[0]), ('L2', 'VP', HY[1]), ('L3', 'VN', HY[2]), ('L4', 'D34', HY[3]), ('L5', 'D35', HY[4]),
           ('L6', 'D32', HY[5]), ('L7', 'D33', HY[6]), ('L8', 'D25', HY[7]), ('L9', 'D26', HY[8]), ('L10', 'D27', HY[9]),
           ('L11', 'D14', HY[10]), ('L12', 'D12', HY[11]), ('L13', 'D13', HY[12]), ('L14', 'GND', HY[13]), ('L15', 'VIN', HY[14])]
dk_right = [('R1', 'D23', HY[0]), ('R2', 'D22', HY[1]), ('R3', 'TX0', HY[2]), ('R4', 'RX0', HY[3]), ('R5', 'D21', HY[4]),
            ('R6', 'D19', HY[5]), ('R7', 'D18', HY[6]), ('R8', 'D5', HY[7]), ('R9', 'TX2', HY[8]), ('R10', 'RX2', HY[9]),
            ('R11', 'D4', HY[10]), ('R12', 'D2', HY[11]), ('R13', 'D15', HY[12]), ('R14', 'GND', HY[13]), ('R15', '3V3', HY[14])]
board('U6', 268, 46, 34, 70, '#1b1b1b', left=dk_left, right=dk_right, nums=True)
D.line([(273, 52), (273, 48.5), (277, 48.5), (277, 52), (281, 52), (281, 48.5), (285, 48.5), (285, 52), (289, 52), (289, 48.5),
        (293, 48.5), (293, 52), (297, 52)], stroke='#d4a017', sw=0.6)
D.rect(277, 54.5, 16, 26, fill='#c4c4c4', stroke='#555', sw=0.35, rx=0.5)
D.text(285, 63, 'ESPRESSIF', 1.5, '#333', 'middle', 'bold'); D.text(285, 66, 'ESP32-', 1.4, '#333', 'middle')
D.text(285, 68.2, 'WROOM-32', 1.4, '#333', 'middle'); D.rect(281, 71, 8, 6, fill='none', stroke='#666', sw=0.25)
D.text(285, 74.6, 'CE', 1.6, '#666', 'middle', 'bold')
D.rect(280.5, 92, 9, 7, fill='#222', stroke='#555', sw=0.3); D.text(285, 96.2, 'CP2102', 1.1, '#aaa', 'middle')
D.rect(276.5, 106, 4.5, 4.5, fill='#888', stroke='#444', sw=0.25); D.circle(278.75, 108.25, 1.2, fill='#444', stroke='#222', sw=0.2)
D.rect(289, 106, 4.5, 4.5, fill='#888', stroke='#444', sw=0.25); D.circle(291.25, 108.25, 1.2, fill='#444', stroke='#222', sw=0.2)
D.text(278.75, 113.2, 'EN', 1.2, '#fff', 'middle'); D.text(291.25, 113.2, 'BOOT', 1.2, '#fff', 'middle')
D.rect(281.5, 114, 7, 4.2, fill='#c9c9c9', stroke='#555', sw=0.3, rx=0.6)
D.circle(276, 101, 0.8, fill='#3a78ff', stroke='#111', sw=0.2); D.text(276, 103.4, 'GPIO2', 0.9, '#aaa', 'middle')
title(D, 285, 42.0, 'ESP32 DEVKIT V1 (30-PIN)'); designator(D, 268, 39.0, 'U6')
for p in ('L1', 'L2', 'L3', 'L4', 'L5', 'L6', 'L7', 'L11', 'L12', 'L13', 'R1', 'R3', 'R4', 'R6', 'R7', 'R8', 'R11', 'R12', 'R13'):
    D.nc_mark('U6', p)
D.wire(D.pins[('U6', 'L14')], (257, HY[13])); D.terminal('GND_HUB', (257, HY[13]), 'L')
D.wire(D.pins[('U6', 'L15')], (257, HY[14])); D.terminal('+5V_HUB', (257, HY[14]), 'L')
D.wire(D.pins[('U6', 'R14')], (313, HY[13])); D.terminal('GND_HUB', (313, HY[13]), 'R')
D.wire(D.pins[('U6', 'R15')], (313, HY[14])); D.terminal('+3V3_HUB', (313, HY[14]), 'R')
D.wire(D.pins[('U6', 'R2')], (313, HY[1])); D.terminal('SCL_3V3', (313, HY[1]), 'R')
D.wire(D.pins[('U6', 'R5')], (313, HY[4])); D.terminal('SDA_3V3', (313, HY[4]), 'R')
D.text(285, 124.5, 'On-board BOOT (GPIO0) = HUB BUTTON: short = next LCD page / silence siren,', 1.35, '#333', 'middle')
D.text(285, 126.9, 'hold 2 s = acknowledge alert. TX0/RX0 = USB programming port, leave free.', 1.35, '#333', 'middle')

# U7 A9 GSM/GPRS dev board
board('U7', 192, 79, 34, 26, '#1e1e1e', left=[('5V', '5V', 84), ('GND', 'GND', 87), ('VBAT', 'VBAT', 90), ('HST_TX', 'HST_TX', 93),
      ('HST_RX', 'HST_RX', 96)], right=[('UTX', 'UTX', 88), ('URX', 'URX', 91)])
D.rect(204, 81.5, 11, 10, fill='#c4c4c4', stroke='#555', sw=0.3); D.text(209.5, 86, 'Ai-Thinker', 1.0, '#333', 'middle'); D.text(209.5, 88.6, 'A9', 2.0, '#333', 'middle', 'bold')
D.circle(220, 83.5, 1.4, fill='#d4a017', stroke='#6b5d00', sw=0.25); D.text(220, 86.9, 'ANT', 1.0, '#ddd', 'middle')
D.rect(204, 94, 11, 8, fill='#7a7a7a', stroke='#444', sw=0.3, rx=0.5); D.text(209.5, 98.8, 'SIM', 1.4, '#eee', 'middle', 'bold')
D.rect(217, 98, 3.2, 3.2, fill='#888', stroke='#444', sw=0.2); D.text(218.6, 104, 'PWR KEY', 0.9, '#ddd', 'middle')
title(D, 209, 76.0, 'A9 GSM/GPRS BOARD'); designator(D, 192, 73.0, 'U7')
for p in ('VBAT', 'HST_TX', 'HST_RX'): D.nc_mark('U7', p)
D.wire(D.pins[('U7', 'UTX')], D.pins[('U6', 'L9')]); D.text(232, 87.4, 'A9_TX', 1.2, '#4a4a4a')
resistor_h(D, 'R3', '1K', 242, 91, 12, p1='right', below=True)
D.wire(D.pins[('R3', '1')], D.pins[('U6', 'L10')])
D.wire(D.pins[('U7', 'URX')], (236, 91), D.pins[('R3', '2')]); D.dot((236, 91)); D.text(230, 93.6, 'A9_RX', 1.2, '#4a4a4a')
resistor_v(D, 'R4', '2K', 236, 91, 12)
D.ground('GND_HUB', D.pins[('R4', '2')])
D.wire(D.pins[('U7', '5V')], (172, 84), (172, 80)); D.power('+5V_HUB', (172, 80)); D.dot((180, 84))
cap_pol_v(D, 'C2', '1000uF 16V', 180, 84, 13, label_left=True)
D.wire(D.pins[('C2', '2')], (180, 100), (186, 100)); D.dot((186, 100))
D.wire(D.pins[('U7', 'GND')], (186, 87), (186, 104)); D.ground('GND_HUB', (186, 104))
for k, ln in enumerate(['A9: 2G GSM/GPRS, no GPS. 5 V input to its on-board DC-DC.',
                        'UART 2.8 V: R3/R4 divide ESP32 TX 3.3 V to 2.2 V. A9 TX read directly.',
                        'Fit GSM antenna before power-up. SIM with PIN disabled.',
                        'Header positions vary by board: wire by silkscreen label.']):
    D.text(170, 113 + k * 2.4, ln, 1.35, '#333')

# U11 buzzer module (I/O straight to D25)
board('U11', 210, 50, 18, 14, '#2350a8', left=[('1', 'VCC', 53), ('3', 'GND', 59)], right=[('2', 'I/O', 56)])
D.circle(220, 57, 3.4, fill='#111', stroke='#000', sw=0.3); D.circle(220, 57, 0.8, fill='#555', stroke='#000', sw=0.2)
title(D, 219, 47.5, 'ACTIVE BUZZER'); designator(D, 210, 44.5, 'U11')
D.wire(D.pins[('U11', '2')], (250, 56), (250, HY[7]), D.pins[('U6', 'L8')]); D.text(252, HY[7] - 0.6, 'BUZZER', 1.2, '#4a4a4a')
D.wire(D.pins[('U11', '1')], (201, 53)); D.terminal('+3V3_HUB', (201, 53), 'L', 1.4)
D.wire(D.pins[('U11', '3')], (203, 59), (203, 63)); D.ground('GND_HUB', (203, 63), caption=False)
D.text(176, 70, '3.3 V module. If it sounds on LOW, set BUZZER_ACTIVE_LOW 1.', 1.3, '#333')

# U8 GPS (physical order VCC, RX, TX, GND: straight wires to TX2/RX2)
board('U8', 346, 83, 30, 16, '#2350a8', left=[('1', 'VCC', 85), ('2', 'RX', HY[8]), ('3', 'TX', HY[9]), ('4', 'GND', 94)])
D.rect(357, 85, 11, 11, fill='#d6b98a', stroke='#7a6338', sw=0.3); D.circle(362.5, 90.5, 1.2, fill='#d9d9d9', stroke='#777', sw=0.2)
D.text(371.5, 97.6, 'AT6558', 1.1, '#e8e8e8', 'middle')
title(D, 361, 80.5, 'GPS MODULE'); designator(D, 346, 77.5, 'U8')
D.wire(D.pins[('U6', 'R9')], D.pins[('U8', '2')]); D.text(318, HY[8] - 0.6, 'GPS_RX', 1.2, '#4a4a4a')
D.wire(D.pins[('U6', 'R10')], D.pins[('U8', '3')]); D.text(318, HY[9] - 0.6, 'GPS_TX', 1.2, '#4a4a4a')
D.wire(D.pins[('U8', '1')], (338, 85)); D.terminal('+5V_HUB', (338, 85), 'L', 1.4)
D.wire(D.pins[('U8', '4')], (338, 94), (338, 97)); D.ground('GND_HUB', (338, 97), caption=False)
for k, ln in enumerate(['Sold as NEO-6M (GY-GPS6MV2 type), chip AT6558:', 'GPS + BeiDou, 9600 baud. VCC 5 V to its',
                        'on-board 3.3 V regulator; UART 3.3 V.']):
    D.text(346, 104 + k * 2.4, ln, 1.35, '#333')

# U9 I2C level shifter and U10 LCD with PCF8574 backpack
board('U9', 324, 37, 16, 20, '#b8352a', left=[('1', 'LV1', 40), ('2', 'LV2', 43), ('3', 'LV', 46), ('4', 'GND', 49), ('5', 'LV3', 52), ('6', 'LV4', 55)],
      right=[('7', 'HV1', 40), ('8', 'HV2', 43), ('9', 'HV', 46), ('10', 'GND', 49), ('11', 'HV3', 52), ('12', 'HV4', 55)])
for k in range(4): D.rect(330.6, 39.2 + k * 4.3, 2.8, 2, fill='#111', stroke='#000', sw=0.15)
title(D, 332, 34.0, 'I2C LEVEL SHIFTER'); designator(D, 324, 31.0, 'U9')
D.wire(D.pins[('U9', '1')], (316, 40)); D.terminal('SCL_3V3', (316, 40), 'L', 1.4)
D.wire(D.pins[('U9', '2')], (316, 43)); D.terminal('SDA_3V3', (316, 43), 'L', 1.4)
D.wire(D.pins[('U9', '3')], (316, 46)); D.terminal('+3V3_HUB', (316, 46), 'L', 1.4)
D.wire(D.pins[('U9', '4')], (316, 49)); D.terminal('GND_HUB', (316, 49), 'L', 1.4)
for p in ('5', '6', '11', '12'): D.nc_mark('U9', p)
board('U10', 358, 36, 7, 16, '#2350a8', left=[('4', 'SCL', 40), ('3', 'SDA', 43), ('2', 'VCC', 46), ('1', 'GND', 49)], rx=0.3)
D.rect(365, 33, 42, 22, fill='#cfd2c6', stroke='#333', sw=0.4, rx=0.6)
D.rect(368, 37, 36, 12, fill='#3c6b3c', stroke='#1f3f1f', sw=0.4)
D.text(386, 42.2, 'SMART SAFETY', 2.0, '#cde8b4', 'middle', family='Courier New, monospace')
D.text(386, 46.4, '9:41AM  ARMED', 2.0, '#cde8b4', 'middle', family='Courier New, monospace')
D.text(361.5, 54.5, 'PCF8574', 0.9, INK, 'middle'); D.text(386, 53.2, 'LCD 16X2  (LM016L / HD44780)', 1.2, '#333', 'middle')
title(D, 390, 30.5, 'LCD 16X2 + I2C BACKPACK'); designator(D, 358, 30.5, 'U10')
D.wire(D.pins[('U9', '7')], D.pins[('U10', '4')])
D.wire(D.pins[('U9', '8')], D.pins[('U10', '3')])
D.wire(D.pins[('U9', '9')], D.pins[('U10', '2')]); D.dot((350, 46))
D.wire((350, 46), (350, 62)); D.terminal('+5V_HUB', (350, 62), 'D', 1.4)
D.wire(D.pins[('U9', '10')], (346, 49), (346, 54)); D.ground('GND_HUB', (346, 54), caption=False)
D.wire(D.pins[('U10', '1')], (353, 49), (353, 54)); D.ground('GND_HUB', (353, 54), caption=False)
D.text(365, 59.5, 'LCD on the 5 V side only: its pull-ups', 1.3, '#333'); D.text(365, 61.8, 'never reach the ESP32. I2C 0x27 / 0x3F.', 1.3, '#333')

# ---- hub power (PROPOSED) ----
D.rect(169, 136, 160, 61, stroke='#b00000', sw=0.35, rx=1, dash='2,1.2')
D.text(172, 141.5, 'PROPOSED: HUB BATTERY SUPPLY (not yet built or tested)', 2.0, TITLE, 'start', 'bold')
battery_v(D, 'BT2', ['18650 3.7V', '>=2500mAh'], 186, 150)
beige_module('U12', 'TP4056 CHARGER', 200, 148, 24, 18, left=[('3', 'B+', 153), ('4', 'B-', 156)],
             right=[('5', 'OUT+', 153), ('6', 'OUT-', 156)], top=[('1', 'IN+', 209), ('2', 'IN-', 215)])
D.text(224, 146.5, 'U12', 2.0, INK, 'end', 'bold')
D.nc_mark('U12', '1'); D.nc_mark('U12', '2')
D.wire(D.pins[('BT2', '1')], (186, 148), (193, 148), (193, 153), D.pins[('U12', '3')])
D.wire(D.pins[('BT2', '2')], (186, 168), (195, 168), (195, 156), D.pins[('U12', '4')])
switch_spst(D, 'SW3', 'POWER SWITCH', 236, 153)
D.wire(D.pins[('U12', '5')], D.pins[('SW3', '1')])
D.wire(D.pins[('U12', '6')], (230, 156), (230, 162)); D.ground('GND_HUB', (230, 162))
beige_module('U13', '5V BOOST', 262, 148, 26, 18, left=[('1', 'VIN+', 153), ('2', 'VIN-', 156)], right=[('3', 'VOUT+', 153), ('4', 'VOUT-', 156)])
D.text(288, 146.5, 'U13', 2.0, INK, 'end', 'bold')
D.wire(D.pins[('SW3', '2')], D.pins[('U13', '1')])
D.wire(D.pins[('U13', '2')], (255, 156), (255, 162)); D.ground('GND_HUB', (255, 162))
D.wire(D.pins[('U13', '3')], (298, 153), (298, 146)); D.power('+5V_HUB', (298, 146))
D.wire(D.pins[('U13', '4')], (295, 156), (295, 162)); D.ground('GND_HUB', (295, 162))
for k, ln in enumerate([
        'BT2: 18650 Li-ion, protected, high-drain (>= 5 A). U12: TP4056 + DW01A, charge from its USB-C (IN+/IN- unused).',
        'SW3 >= 3 A DC. U13: 5 V boost, input 3.0-4.2 V, >= 2.5 A (e.g. TPS61088-based). Load: A9 bursts 2 A + 0.4 A.',
        'DW01A trips near 3 A: keep C2 at the A9. Switch the battery off while the DevKit USB is plugged in.']):
    D.text(172, 184 + k * 2.6, ln, 1.35, '#333')

# ================================================================ notes, signal map, title block
D.rect(8, 203, 296, 86, stroke='#9a9a9a', sw=0.3, rx=1.5)
notes = [
 'NOTES',
 '1. The band and the hub are separate units with no wires between them. They link by radio (ESP-NOW).',
 '   GND_BAND and GND_HUB are separate grounds. Names ending _BAND or _HUB exist only on that unit.',
 '2. Terminals (small circles with a name), supply arrows and ground symbols with the same name are connected,',
 '   as in Proteus. A green dot is a junction. Wires that cross without a dot are not connected.',
 '3. U1 header: component side up, USB-C at top. L1-L9 = left column top to bottom, R1-R9 = right column.',
 '   Silkscreen numbers are GPIO numbers. U6 header: antenna at top, L1 (EN) to L15 (VIN), R1 (D23) to R15 (3V3).',
 '4. Small grey numbers beside U1 and U6 pins are header positions. Other modules: wire by the printed pin name.',
 '   U4 OLED and U10 backpack pins are drawn on the side facing their wires; on the boards they sit along one edge.',
 '5. All ESP32 GPIO are 3.3 V and not 5 V tolerant. Never power the A9 from the ESP32 3V3 pin or a GPIO.',
 '6. X = pin left unconnected on purpose. Red dashed boxes = PROPOSED parts, not yet built or tested.',
 '7. Same designators and connections as the KiCad sheet Rev A (netlist-checked). This sheet is checked the same way.',
]
for k, ln in enumerate(notes):
    D.text(12, 209 + k * 6.4, ln, 1.85 if k else 2.4, INK, 'start', 'bold' if k == 0 else 'normal')

D.rect(308, 203, 104, 50, stroke='#9a9a9a', sw=0.3, rx=1.5)
smap = ['SIGNAL MAP (firmware 1.2.0)',
        'BAND  GPIO4 / 5 / 6   INMP441 SCK / WS / SD', 'BAND  GPIO7             panic button to GND',
        'BAND  GPIO8             vibration DO', 'BAND  GPIO9 / 10       OLED SDA / SCK',
        'BAND  GPIO2             battery sense (optional)', 'HUB   GPIO16 / 17     GPS TX / RX (UART2)',
        'HUB   GPIO26 / 27     A9 TX / RX (UART1)', 'HUB   GPIO21 / 22     I2C SDA / SCL to U9',
        'HUB   GPIO25           buzzer I/O', 'HUB   GPIO0             on-board BOOT button']
for k, ln in enumerate(smap):
    D.text(311, 209 + k * 4.0, ln, 1.6 if k else 2.0, INK, 'start', 'bold' if k == 0 else 'normal')

D.rect(308, 256, 104, 33, fill='white', stroke='#333', sw=0.4)
for yy in (264, 272, 280): D.line([(308, yy), (412, yy)], stroke='#333', sw=0.25)
D.line([(360, 272), (360, 289)], stroke='#333', sw=0.25)
D.text(310, 261.5, 'SMART SAFETY DEVICE', 2.6, TITLE, 'start', 'bold')
D.text(310, 269.5, 'Circuit diagram: Band + Hub (Proteus style)', 1.9, INK)
D.text(310, 277.5, 'Rev A   Firmware 1.2.0', 1.7, INK); D.text(362, 277.5, 'Date 2026-10-10', 1.7, INK)
D.text(310, 285.5, 'Sheet 1 of 1   A3', 1.7, INK); D.text(362, 285.5, 'Matches KiCad Rev A', 1.7, INK)

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'SmartSafetyDevice_Proteus_RevA')
open(OUT + '.svg', 'w').write(D.svg())
json.dump({'pins': {f'{r}|{p}': xy for (r, p), xy in D.pins.items()}, 'segs': D.segs, 'dots': sorted(D.dots),
           'terms': D.terms, 'nc': sorted(D.nc)}, open(OUT + '.geom.json', 'w'))
print('svg written', len(D.pins), 'pins', len(D.segs), 'segments')
