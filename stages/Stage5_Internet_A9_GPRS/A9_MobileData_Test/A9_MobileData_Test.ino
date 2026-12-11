/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 5 TEST  |  A9 MOBILE DATA (GPRS) FOR THE CLOUD
  ============================================================================
  QUESTION THIS ANSWERS: can the hub reach the internet over the A9's mobile data,
  so events upload to Google Sheets even with no Wi-Fi?

  HOW: the A9's own firmware cannot do HTTPS, so we don't use its HTTP commands.
  Instead the ESP32 dials a PPP data call through the A9 (like an old USB modem)
  and does HTTPS itself. If this test passes, the hub firmware can use the same
  path; the Google Sheets code does not change.

  BOARD:   ESP32 Dev Module (the hub WROOM-32), core 3.3.x. No extra libraries.
  WIRING:  same as the hub. A9 UTX -> GPIO26, A9 URX <- GPIO27, own 5 V 2 A supply,
           GND common. Upload with the hub's GPS/LCD connected or not, it does not matter.
  SIM:     data bundle active (a few MB is plenty), PIN disabled.

  WHAT IT DOES (about 1-2 minutes):
    1. Talks to the A9, waits for network registration
    2. Dials mobile data (PPP) with the APN below
    3. HTTPS request to Google (and to your Apps Script URL if you fill it in)
    4. Hangs up data and checks the A9 answers AT again (needed so SMS still works)
    5. Prints a one-line verdict. Paste the whole Serial Monitor output back to me.
  Serial Monitor: 115200 baud.
  ============================================================================
*/
#include <PPP.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include "esp_netif_ppp.h"

// ---------- edit these ----------
#define APN        "web.gprs.mtnnigeria.net"   // MTN Nigeria
#define APN_USER   "web"                       // A9 family needs a non-empty user/password (MTN uses web/web)
#define APN_PASS   "web"
#define SHEETS_URL ""                          // optional: your Apps Script /exec URL to prove TLS to Google Scripts
// --------------------------------

#define A9_TX_PIN  27   // ESP32 TX -> A9 URX
#define A9_RX_PIN  26   // ESP32 RX <- A9 UTX
#define A9_UART    1

bool gotIp = false;
unsigned long tStart;

void onEvent(arduino_event_id_t event, arduino_event_info_t) {
  switch (event) {
    case ARDUINO_EVENT_PPP_CONNECTED:    Serial.println("   [ppp] link up"); break;
    case ARDUINO_EVENT_PPP_GOT_IP:       Serial.printf("   [ppp] got IP %s\n", PPP.localIP().toString().c_str()); gotIp = true; break;
    case ARDUINO_EVENT_PPP_LOST_IP:      Serial.println("   [ppp] lost IP"); gotIp = false; break;
    case ARDUINO_EVENT_PPP_DISCONNECTED: Serial.println("   [ppp] disconnected"); gotIp = false; break;
    default: break;
  }
}

void verdict(const char *v) {
  Serial.printf("\n==================== VERDICT: %s ====================\n", v);
  Serial.println("Paste everything above back into the chat.");
  while (true) delay(1000);
}

// One HTTPS request. Certificates are verified with the built-in root bundle (no setInsecure).
bool httpsGet(const char *url, int expect) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  tls.setTimeout(30);
  HTTPClient http;
  http.setConnectTimeout(30000);
  http.setTimeout(30000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  unsigned long t0 = millis();
  if (!http.begin(tls, url)) { Serial.printf("   %s -> could not start\n", url); return false; }
  int code = http.GET();
  size_t bytes = code > 0 ? http.getSize() : 0;
  http.end();
  Serial.printf("   %s -> HTTP %d in %.1f s (%d bytes)\n", url, code, (millis() - t0) / 1000.0, (int)bytes);
  return code == expect || (expect == 0 && code > 0);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  tStart = millis();
  Serial.println("\n=== Smart Safety Device | A9 mobile data test ===");
  Network.onEvent(onEvent);

  Serial.println("1) Starting the A9 (if nothing happens for 30 s: check power and TX/RX)...");
  PPP.setApn(APN);
  PPP.setPins(A9_TX_PIN, A9_RX_PIN);          // no RTS/CTS on the A9 board
  if (!PPP.begin(PPP_MODEM_GENERIC, A9_UART, 115200)) verdict("FAIL at step 1: A9 not answering AT");
  Serial.printf("   module: %s   IMEI: %s\n", PPP.moduleName().c_str(), PPP.IMEI().c_str());

  Serial.print("   waiting for the network");
  unsigned long t0 = millis();
  while (!PPP.attached() && millis() - t0 < 90000) { Serial.print('.'); delay(1000); }
  Serial.println();
  if (!PPP.attached()) verdict("FAIL at step 1: not registered / no data attach (SIM, coverage, data bundle)");
  Serial.printf("   operator: %s   RSSI: %d\n", PPP.operatorName().c_str(), PPP.RSSI());

  Serial.println("2) Dialling mobile data (PPP)...");
  esp_netif_ppp_set_auth(PPP.netif(), NETIF_PPP_AUTHTYPE_PAP, APN_USER, APN_PASS);
  if (!PPP.mode(ESP_MODEM_MODE_DATA)) verdict("FAIL at step 2: A9 refused data mode (ATD*99#)");
  t0 = millis();
  while (!gotIp && millis() - t0 < 60000) delay(200);
  if (!gotIp) verdict("FAIL at step 2: no IP address (APN, user/password or data bundle)");
  Serial.printf("   online after %.1f s\n", (millis() - t0) / 1000.0);

  Serial.println("3) HTTPS over mobile data...");
  bool google = httpsGet("https://www.google.com/generate_204", 204);
  bool script = true;
  if (strlen(SHEETS_URL)) script = httpsGet(SHEETS_URL, 0);    // any HTTP answer proves TLS to script.google.com
  else Serial.println("   (SHEETS_URL empty: skipped the Apps Script check)");

  Serial.println("4) Leaving data mode and checking SMS commands still work...");
  bool back = PPP.mode(ESP_MODEM_MODE_COMMAND);
  String csq = back ? PPP.cmd("AT+CSQ", 3000) : String("");
  Serial.printf("   command mode: %s   AT+CSQ -> %s\n", back ? "yes" : "NO", csq.c_str());

  Serial.printf("   total test time %.0f s\n", (millis() - tStart) / 1000.0);
  if (google && script && back) verdict("PASS: mobile data works, HTTPS ok, A9 returns to SMS mode");
  if (google && script) verdict("PARTIAL: HTTPS ok but the A9 did not return to command mode (SMS would need a modem restart)");
  verdict("FAIL at step 3: online but HTTPS failed (time, TLS or very weak signal)");
}

void loop() {}
