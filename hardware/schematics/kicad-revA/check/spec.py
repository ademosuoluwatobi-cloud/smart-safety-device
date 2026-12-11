"""INDEPENDENT connection spec, written from the firmware pin map (v1.2.0) and the agreed wiring
(README / Stage 1 tests), NOT from the drawing. verify.py checks KiCad's exported netlist against it.
Each net: set of (reference, pin number). NC: pins that must carry a no-connect flag."""

NETS = {
  # ---------------- BAND (wearable, ESP32-S3 SuperMini) ----------------
  "I2S_SCK":   {("U1", "L6"), ("U2", "3")},          # GPIO4  -> INMP441 SCK
  "I2S_WS":    {("U1", "L7"), ("U2", "2")},          # GPIO5  -> INMP441 WS
  "I2S_SD":    {("U1", "L8"), ("U2", "4")},          # GPIO6  <- INMP441 SD
  "PANIC_BTN": {("U1", "L9"), ("SW1", "1")},         # GPIO7, internal pull-up, button to GND
  "OLED_SCL":  {("U1", "R7"), ("U4", "3")},          # GPIO10 -> OLED SCK
  "OLED_SDA":  {("U1", "R8"), ("U4", "4")},          # GPIO9  <> OLED SDA
  "VIB_DO":    {("U1", "R9"), ("U3", "3")},          # GPIO8  <- SW-420 DO
  "BAT_SENSE": {("U1", "L4"), ("R1", "2"), ("R2", "1")},   # GPIO2 ADC, 100k/100k (optional fit)
  "+3V3_BAND": {("U1", "R3"), ("U2", "5"), ("U3", "1"), ("U4", "1")},
  "GND_BAND":  {("U1", "R2"), ("U2", "1"), ("U2", "6"), ("U3", "2"), ("U4", "2"), ("SW1", "2"),
                ("R2", "2"), ("U5", "6")},           # INMP441 L/R tied to GND (left slot); U5 OUT- is system ground
  # band power (PROPOSED)
  "+5V_BAND":  {("U1", "R1"), ("D1", "1")},          # D1 cathode -> SuperMini 5V pin
  "VSW_BAND":  {("SW2", "1"), ("D1", "2"), ("R1", "1")},   # after the switch: diode anode + sense divider top
  "VOUT_BAND": {("U5", "5"), ("SW2", "2")},          # charger OUT+ -> switch common
  "CELL+_BAND": {("U5", "3"), ("BT1", "1")},
  "CELL-_BAND": {("U5", "4"), ("BT1", "2")},

  # ---------------- HUB (portable unit, DOIT ESP32 DevKit V1 30-pin) ----------------
  "BUZZER":    {("U6", "L8"), ("U11", "2")},         # D25 -> buzzer module I/O
  "A9_TX":     {("U6", "L9"), ("U7", "UTX")},        # A9 UART1 TX -> D26 (ESP32 RX)
  "A9_RX_3V3": {("U6", "L10"), ("R3", "1")},         # D27 (ESP32 TX) -> 1k
  "A9_RX":     {("R3", "2"), ("R4", "1"), ("U7", "URX")},   # divided 2.2 V -> A9 UART1 RX
  "GPS_RX":    {("U6", "R9"), ("U8", "2")},          # TX2 GPIO17 -> GPS RX
  "GPS_TX":    {("U6", "R10"), ("U8", "3")},         # GPS TX -> RX2 GPIO16
  "SCL_3V3":   {("U6", "R2"), ("U9", "1")},          # D22 -> level shifter LV1
  "SDA_3V3":   {("U6", "R5"), ("U9", "2")},          # D21 -> level shifter LV2
  "SCL_5V":    {("U9", "7"), ("U10", "4")},          # HV1 -> LCD backpack SCL
  "SDA_5V":    {("U9", "8"), ("U10", "3")},          # HV2 -> LCD backpack SDA
  "+3V3_HUB":  {("U6", "R15"), ("U9", "3"), ("U11", "1")},
  "+5V_HUB":   {("U6", "L15"), ("U7", "5V"), ("C2", "1"), ("U8", "1"), ("U9", "9"), ("U10", "2"), ("U13", "3")},
  "GND_HUB":   {("U6", "L14"), ("U6", "R14"), ("U7", "GND"), ("C2", "2"), ("R4", "2"), ("U8", "4"),
                ("U9", "4"), ("U9", "10"), ("U10", "1"), ("U11", "3"), ("U12", "6"), ("U13", "2"), ("U13", "4")},
  # hub power (PROPOSED)
  "VOUT_HUB":  {("U12", "5"), ("SW3", "1")},
  "VSW_HUB":   {("SW3", "2"), ("U13", "1")},
  "CELL+_HUB": {("U12", "3"), ("BT2", "1")},
  "CELL-_HUB": {("U12", "4"), ("BT2", "2")},
}

NC = {
  # band SuperMini unused header pins
  ("U1", "L1"), ("U1", "L2"), ("U1", "L3"), ("U1", "L5"), ("U1", "R4"), ("U1", "R5"), ("U1", "R6"),
  # charger input pads (USB-C connector on the module is used instead)
  ("U5", "1"), ("U5", "2"), ("U12", "1"), ("U12", "2"),
  # slide switch spare throw
  ("SW2", "3"),
  # DevKit unused
  ("U6", "L1"), ("U6", "L2"), ("U6", "L3"), ("U6", "L4"), ("U6", "L5"), ("U6", "L6"), ("U6", "L7"),
  ("U6", "L11"), ("U6", "L12"), ("U6", "L13"),
  ("U6", "R1"), ("U6", "R3"), ("U6", "R4"), ("U6", "R6"), ("U6", "R7"), ("U6", "R8"),
  ("U6", "R11"), ("U6", "R12"), ("U6", "R13"),
  # A9 board pins not used
  ("U7", "VBAT"), ("U7", "HST_TX"), ("U7", "HST_RX"),
  # level shifter spare channels
  ("U9", "5"), ("U9", "6"), ("U9", "11"), ("U9", "12"),
}
