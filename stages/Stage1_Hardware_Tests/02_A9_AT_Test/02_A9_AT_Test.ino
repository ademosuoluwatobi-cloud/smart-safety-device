/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 02  |  A9 / A9G MODULE (AT COMMANDS)
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  LIBRARIES:    none (uses the built-in HardwareSerial)

  POWER FIRST (read the guide section 02 before wiring):
    The A9 draws current spikes of up to about 2 A while it transmits.
    Do NOT power it from the ESP32 3V3 pin or any GPIO.
    Use: the A9 board's own USB/5V input from a 5 V 2 A supply, OR a 3.7 V
    Li-ion cell on its VBAT input. Then join A9 GND to ESP32 GND.

  WIRING (A9 board  ->  ESP32-WROOM-32)
    GND          -> GND          (common ground is mandatory)
    UTX / TX     -> GPIO26       A9 transmits, ESP32 receives (UART1 RX)
    URX / RX     <- GPIO27       ESP32 transmits, A9 receives (UART1 TX)
                                 through a divider: GPIO27 -- 1k --+-- A9 RX
                                                                   |
                                                                  2k
                                                                   |
                                                                  GND
                                 (A9 I/O is 2.8 V logic; this drops 3.3 V to 2.2 V)
    Use the main "UART" / "UART1" pins of the A9 board, NOT "GPS_TX", "HST"
    or "UART2" pins.

  WHY GPIO26/27: not strapping pins, not flash pins, not used by the GPS test
  (GPIO16/17), so GPS and A9 can later stay wired at the same time.

  SERIAL MONITOR: 115200 baud, line ending "Both NL & CR".
  Type any AT command (e.g. AT, ATI, AT+CSQ) and it is sent to the module.
  Local helper commands start with '#':
     #probe   find the module's baud rate and check it answers "OK"
     #basic   BASIC HARDWARE TEST (no SIM needed)
     #id      identify variant: A9 (GSM only) or A9G (GSM + GPS)
     #net     OPTIONAL: SIM + signal + network registration (SIM needed)
     #gps     OPTIONAL: A9G only, turn GPS on and stream NMEA every 5 s
     #gpsoff  stop the A9G GPS stream and turn GPS off
     #sms +NUMBER   OPTIONAL: send ONE harmless test SMS to your own phone
     #help    show this list
  ============================================================================
*/

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This test is for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int A9_RX_PIN = 26;   // ESP32 RX  <- A9 TX
const int A9_TX_PIN = 27;   // ESP32 TX  -> A9 RX (via 1k/2k divider)
HardwareSerial A9(1);       // hardware UART1, remapped to GPIO26/27

uint32_t a9Baud = 115200;   // A9 factory default (it also auto-detects baud on "AT")

// ---------------------------------------------------------------------------
// sendAT(): send one command, print everything the module says, and report
// whether it ended with OK. Returns the collected response text.
// ---------------------------------------------------------------------------
String sendAT(const String &cmd, uint32_t timeoutMs = 2000, bool quiet = false) {
  while (A9.available()) A9.read();          // clear old bytes so we only see this reply
  A9.print(cmd);
  A9.print("\r\n");                          // AT commands end with carriage return
  String resp;
  unsigned long t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (A9.available()) {
      char c = A9.read();
      resp += c;
    }
    // stop early once a final result code arrived
    if (resp.indexOf("\r\nOK\r\n") >= 0 || resp.endsWith("OK\r\n") || resp.indexOf("ERROR") >= 0) break;
    delay(5);
  }
  if (!quiet) {
    Serial.printf(">> %s\n", cmd.c_str());
    String shown = resp;
    shown.trim();
    Serial.println(shown.length() ? shown : String("(no reply)"));
  }
  return resp;
}

bool isOK(const String &r) { return r.indexOf("OK") >= 0; }

// ---------------------------------------------------------------------------
// probeBaud(): try common baud rates until the module answers "OK" to "AT".
// ---------------------------------------------------------------------------
bool probeBaud() {
  const uint32_t rates[] = { 115200, 9600, 57600, 38400, 19200 };
  for (uint32_t r : rates) {
    A9.updateBaudRate(r);
    Serial.printf("Trying %lu baud ... ", (unsigned long)r);
    // Send AT a few times: the A9 auto-baud needs a couple of "AT" to lock on.
    for (int i = 0; i < 4; i++) {
      if (isOK(sendAT("AT", 600, true))) {
        a9Baud = r;
        Serial.println(F("OK  -> MODULE IS ALIVE"));
        return true;
      }
    }
    Serial.println(F("no answer"));
  }
  Serial.println(F("RESULT: no answer at any baud. See troubleshooting in the guide (power, PWR key, TX/RX swap)."));
  return false;
}

void basicTest() {
  Serial.println(F("\n=== BASIC HARDWARE TEST (no SIM needed) ==="));
  bool ok = isOK(sendAT("AT"));
  sendAT("ATE0");            // echo off: replies become cleaner
  sendAT("ATI");             // manufacturer / model / firmware text
  sendAT("AT+CGMR");         // firmware revision
  sendAT("AT+GSN");          // IMEI (15 digits). A real IMEI proves the GSM part is present.
  Serial.println(ok ? F("BASIC RESULT: PASS (module answers AT with OK)")
                    : F("BASIC RESULT: FAIL (no OK). Run #probe."));
}

void identify() {
  Serial.println(F("\n=== VARIANT IDENTIFICATION ==="));
  sendAT("ATI");
  String r = sendAT("AT+GPS?");
  if (r.indexOf("+GPS") >= 0) Serial.println(F("VERDICT: GPS commands accepted -> this is an A9G (GSM/GPRS + GPS)."));
  else Serial.println(F("VERDICT: GPS command rejected -> plain A9 (GSM/GPRS only) or firmware without GPS."));
  Serial.println(F("Confirm with the text printed on the metal shield: 'A9' or 'A9G'."));
}

void networkTest() {
  Serial.println(F("\n=== OPTIONAL NETWORK TEST (SIM inserted, antenna connected) ==="));
  sendAT("AT+CPIN?");        // +CPIN: READY means SIM OK and no PIN lock
  sendAT("AT+CCID");         // SIM serial number (ICCID)
  sendAT("AT+CSQ");          // signal: +CSQ: <rssi>,<ber>. rssi 10..31 good, 99 = unknown
  sendAT("AT+CREG?");        // +CREG: 0,1 = home network, 0,5 = roaming, 0,2 = searching
  sendAT("AT+COPS?", 5000);  // operator name
  sendAT("AT+CGATT?", 3000); // 1 = attached to GPRS
  Serial.println(F("Registration can take 10 to 60 s after power-up. Repeat #net if +CREG shows 0,2."));
}

void gpsOn() {
  Serial.println(F("\n=== OPTIONAL A9G GPS TEST ==="));
  sendAT("AT+GPS=1", 3000);   // power the GPS part
  sendAT("AT+GPSRD=5", 2000); // print NMEA on this UART every 5 seconds
  Serial.println(F("NMEA lines ($GNGGA / $GPRMC ...) will now appear every 5 s. Type #gpsoff to stop."));
}

void gpsOff() {
  sendAT("AT+GPSRD=0");
  sendAT("AT+GPS=0");
}

void sendTestSMS(String number) {
  number.trim();
  if (number.length() < 6) { Serial.println(F("Usage: #sms +2348031234567 (your own number)")); return; }
  Serial.printf("\n=== OPTIONAL SMS TEST to %s ===\n", number.c_str());
  sendAT("AT+CSCA?");                                // SMS centre number stored on SIM (must not be empty)
  sendAT("AT+CSCS=\"GSM\"");                         // plain GSM character set
  sendAT("AT+CSMP=17,167,0,0");                      // standard text-SMS parameters (fixes +CMS ERROR: 500 on many A9s)
  sendAT("AT+CMGF=1");                               // text mode
  while (A9.available()) A9.read();
  A9.printf("AT+CMGS=\"%s\"\r\n", number.c_str());   // module answers with a "> " prompt
  unsigned long t0 = millis();
  String r;
  while (millis() - t0 < 5000 && r.indexOf('>') < 0) { while (A9.available()) r += (char)A9.read(); delay(5); }
  if (r.indexOf('>') < 0) { Serial.println(F("No '>' prompt. SMS aborted.")); A9.write(0x1B); return; }
  A9.print("Smart Safety Device: A9 SMS test. Please ignore.");
  A9.write(0x1A);                                    // Ctrl+Z = send
  r = "";
  t0 = millis();
  while (millis() - t0 < 30000 && r.indexOf("OK") < 0 && r.indexOf("ERROR") < 0) {
    while (A9.available()) r += (char)A9.read();
    delay(10);
  }
  r.trim();
  Serial.println(r);
  Serial.println(r.indexOf("+CMGS") >= 0 ? F("SMS RESULT: SENT") : F("SMS RESULT: FAILED (check #net first)"));
}

void help() {
  Serial.println(F("Commands: #probe #basic #id #net #gps #gpsoff #sms +NUMBER #help, or type any AT command."));
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  A9.begin(a9Baud, SERIAL_8N1, A9_RX_PIN, A9_TX_PIN);
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 02: A9/A9G on ESP32-WROOM-32 ==="));
  Serial.printf("UART1 RX=GPIO%d (from A9 TX)  TX=GPIO%d (to A9 RX)\n", A9_RX_PIN, A9_TX_PIN);
  Serial.println(F("Power the A9 (hold its PWR key about 3 s if it has one), wait 10 s, then:"));
  help();
  delay(3000);
  probeBaud();
}

void loop() {
  // Anything the module sends on its own (URCs like +CREG, RING, NMEA) is shown.
  while (A9.available()) Serial.write(A9.read());

  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (!line.length()) return;
    if      (line == "#probe")        probeBaud();
    else if (line == "#basic")        basicTest();
    else if (line == "#id")           identify();
    else if (line == "#net")          networkTest();
    else if (line == "#gps")          gpsOn();
    else if (line == "#gpsoff")       gpsOff();
    else if (line.startsWith("#sms")) sendTestSMS(line.substring(4));
    else if (line == "#help")         help();
    else                              sendAT(line, 5000);   // raw AT passthrough
  }
}
