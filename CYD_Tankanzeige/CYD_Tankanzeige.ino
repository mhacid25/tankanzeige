// =====================================================================
//  CYD_Tankanzeige7  -  Fuellstandsanzeige fuer die Zisterne
//
//  Seiten (wischen oder am Rand antippen):
//    1 Fuellstand  2 Verlauf  3 Statistik  4 Wetter  5 Info
//
//  Einrichten ohne PC: Ohne bekanntes WLAN zeigt das Display nach kurzer
//  Zeit einen QR-Code. Mit der Handy-Kamera scannen, verbinden, auf der
//  Seite WLAN, Passwort und Ort eintragen. Das Display probiert die
//  Verbindung sofort aus und sagt, ob es geklappt hat und woran es lag.
//
//  Updates kommen taeglich von GitHub (mhacid25/tankanzeige).
//  Im Heimnetz erreichbar unter  http://tankanzeige.local
//
//  Arduino IDE: Board "ESP32 Dev Module",
//  Partition Scheme "Minimal SPIFFS (1.9MB APP with OTA/128KB SPIFFS)"
//  Bibliotheken: GFX Library for Arduino, XPT2046_Touchscreen, ArduinoJson
//  Dateien im Ordner: CYD_Tankanzeige7.ino, anzeige.h, schrift.h
// =====================================================================
#include <Arduino_GFX_Library.h>
#include <XPT2046_Touchscreen.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <NetworkClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include "qrcode.h"

// ---------------- Version und Update-Adressen ----------------
extern const int FW_VERSION = 7;  // bei jeder neuen Version um 1 erhoehen (und in version.txt)
const char *URL_VERSION = "https://raw.githubusercontent.com/mhacid25/tankanzeige/main/version.txt";
const char *URL_FIRMWARE = "https://raw.githubusercontent.com/mhacid25/tankanzeige/main/firmware/CYD_Tankanzeige.bin";
extern const char *SETUP_WLAN = "Tankanzeige-Setup";
const char *HOSTNAME = "tankanzeige";

// ---------------- Display und Touch ----------------
Arduino_DataBus *bus = new Arduino_ESP32SPI(2, 15, 14, 13, 12, HSPI);
Arduino_GFX *gfx = new Arduino_ILI9341(bus, GFX_NOT_DEFINED, 1);
#include "anzeige.h"

const int T_CLK = 25, T_MISO = 39, T_MOSI = 32, T_CS = 33, T_IRQ = 36;
SPIClass touchSpi(VSPI);
XPT2046_Touchscreen ts(T_CS, T_IRQ);
const bool TOUCH_X_UMKEHREN = false;
const int WISCH_MIN = 60;

const int LICHT_PIN = 34;
const bool LICHT_UMKEHREN = false;
const float DUNKEL_AB = 2800;
const float HELL_AB = 2000;

// ---------------- Zustand ----------------
struct Paket { float cm; };
volatile float letzterAbstand = -1;
volatile unsigned long letzteZeit = 0;
volatile bool neu = false;

int lichtRoh = 0;
unsigned long letzteLichtMessung = 0;
int alterStatus = -1;
Preferences prefs;
unsigned long letzteProbe = 0;
bool ersteProbe = false;
unsigned long letzteTagSpeicherung = 0;

bool tasteAlt = false, sehrLangErledigt = false;
unsigned long tasteStart = 0;
bool fingerDrauf = false;
int startX = 0, startY = 0, letztX = 0, letztY = 0;
unsigned long fingerZeit = 0;
unsigned long infoTippZeit = 0;

char wlanPass[65] = "";
float ortLat = 0, ortLon = 0;
bool warVerbunden = false;
unsigned long startZeit = 0;
unsigned long letzteWetterAbfrage = 0;
unsigned long letzteUpdatePruefung = 0;
bool updateGeprueft = false;

// Einrichtung
WebServer server(80);
DNSServer dns;
char neuName[33] = "", neuPass[65] = "", neuOrt[48] = "";
unsigned long verbindeStart = 0;
unsigned long portalZuAb = 0;        // wann das Einrichtungs-WLAN nach Erfolg schliesst
unsigned long letzterScan = 0;
unsigned long letzterAltVersuch = 0;  // im Portal: gespeichertes WLAN ab und zu probieren
volatile uint8_t trennGrund = 0;
bool hintergrundVersuch = false;      // stiller Versuch mit dem gespeicherten WLAN
struct Netz { char name[33]; int rssi; };
Netz netze[30];
int netzAnzahl = 0;

void startePortal(bool trennen);

// =====================================================================
//  Funk (ESP-NOW)
// =====================================================================
void beiEmpfang(const esp_now_recv_info_t *info, const uint8_t *daten, int laenge) {
  if (laenge == sizeof(Paket)) {
    Paket p;
    memcpy(&p, daten, sizeof(p));
    letzterAbstand = p.cm;
    letzteZeit = millis();
    neu = true;
  }
}
void starteFunk() {
  esp_now_deinit();
  if (esp_now_init() == ESP_OK) esp_now_register_recv_cb(beiEmpfang);
}

// =====================================================================
//  Speichern
// =====================================================================
void speichereProbe(float cm) {
  int p = (int)(prozentVon(cm) + 0.5);
  if (histAnzahl < HIST_MAX) hist[histAnzahl++] = p;
  else { memmove(hist, hist + 1, HIST_MAX - 1); hist[HIST_MAX - 1] = p; }
  prefs.putBytes("hist", hist, HIST_MAX);
  prefs.putInt("n", histAnzahl);
}
void speichereTag(float cm) {
  if (!zeitOk) return;
  long tag = heuteTag();
  int i = tag % TAGE_MAX;
  uint8_t p = (uint8_t)(prozentVon(cm) + 0.5);
  if (tagNr[i] == (uint16_t)(tag & 0xFFFF) && tagWert[i] == p) return;
  tagNr[i] = (uint16_t)(tag & 0xFFFF);
  tagWert[i] = p;
  prefs.putBytes("tagW", tagWert, TAGE_MAX);
  prefs.putBytes("tagN", tagNr, sizeof(tagNr));
}

// =====================================================================
//  WLAN-Einrichtung
// =====================================================================
const char HTML_KOPF[] PROGMEM = R"(<!DOCTYPE html><html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Tankanzeige</title><style>
body{font-family:-apple-system,Roboto,Helvetica,sans-serif;background:#f2f2f7;margin:0;padding:18px;color:#000}
.k{background:#fff;border-radius:16px;padding:16px 18px;margin:0 auto 14px;max-width:440px}
h1{font-size:24px;margin:2px 0 12px}label{display:block;font-size:14px;color:#6e6e73;margin:14px 0 5px}
input,select{width:100%;box-sizing:border-box;font-size:17px;padding:12px;border:1px solid #d1d1d6;border-radius:12px;background:#fff;color:#000}
button,.b{display:block;width:100%;box-sizing:border-box;text-align:center;margin-top:18px;font-size:17px;padding:14px;border:0;border-radius:14px;background:#0a84ff;color:#fff;text-decoration:none}
.z{background:#e5e5ea;color:#000}.t{color:#6e6e73;font-size:14px;line-height:1.4}.g{font-size:52px;font-weight:700}
.ok{color:#34c759}.f{color:#ff3b30}
</style></head><body>)";

String htmlEsc(const char *s) {
  String o;
  for (; *s; s++) {
    if (*s == '<') o += "&lt;"; else if (*s == '>') o += "&gt;"; else if (*s == '&') o += "&amp;";
    else if (*s == '"') o += "&quot;"; else if (*s == '\'') o += "&#39;"; else o += *s;
  }
  return o;
}

void seiteEinrichtung() {
  String h = FPSTR(HTML_KOPF);
  h += "<div class='k'><h1>Tankanzeige einrichten</h1><form method='post' action='/speichern'>";
  h += "<label>WLAN auswählen</label><select name='s'>";
  int anzahl = 0;
  for (int i = 0; i < netzAnzahl; i++) {
    int r = netze[i].rssi;
    const char *balken = r > -55 ? "▂▄▆█" : r > -67 ? "▂▄▆" : r > -78 ? "▂▄" : "▂";
    String nm = htmlEsc(netze[i].name);
    h += "<option value='" + nm + "'" + (strcmp(netze[i].name, wlanName) == 0 ? " selected" : "") + ">" + nm + "  " + balken + "</option>";
    anzahl++;
  }
  if (anzahl == 0) h += "<option value=''>(suche noch, gleich neu laden)</option>";
  h += "</select><p class='t'>Nicht dabei? Handy-Hotspot auf <b>2,4 GHz</b> und <b>WPA2</b> stellen, dann ";
  h += "<a href='/'>Liste neu laden</a>.</p>";
  h += "<label>...oder WLAN-Name eintippen</label><input name='s2' autocapitalize='none' autocorrect='off'>";
  h += "<label>WLAN-Passwort</label><input name='p' type='password' autocapitalize='none' autocorrect='off'>";
  h += "<label>Ort für das Wetter</label><input name='o' placeholder='z. B. Biebertal' value='" + htmlEsc(ortName) + "'>";
  h += "<button type='submit'>Verbinden</button></form></div></body></html>";
  server.send(200, "text/html", h);
}

void seiteWarten() {
  String h = FPSTR(HTML_KOPF);
  h += "<div class='k'><h1>Verbinde…</h1><p id='m' class='t'>Mit <b>" + htmlEsc(neuName) + "</b>, bitte kurz warten.</p>";
  h += "<a class='b z' href='/' id='zur' style='display:none'>Nochmal eingeben</a></div>";
  h += "<script>function f(){fetch('/status').then(r=>r.json()).then(j=>{var m=document.getElementById('m');"
       "if(j.z==3){m.innerHTML='<span class=ok>Verbunden!</span> Die Anzeige startet jetzt normal. Dieses Fenster kann zu.';}"
       "else if(j.z==2){m.innerHTML='<span class=f>Hat nicht geklappt.</span><br>'+j.t;document.getElementById('zur').style.display='block';}"
       "else setTimeout(f,1500);}).catch(()=>setTimeout(f,2000));}setTimeout(f,2000);</script></body></html>";
  server.send(200, "text/html", h);
}

void seiteStatus() {
  String h = FPSTR(HTML_KOPF);
  int p = gutCm >= 0 ? (int)(prozentVon(gutCm) + 0.5) : -1;
  h += "<div class='k'><h1>Zisterne</h1>";
  if (p >= 0) h += "<div class='g'>" + String(p) + " %</div><div>" + String(literVon(p)) + " Liter</div>";
  else h += "<p class='t'>Noch kein Messwert vom Sensor</p>";
  if (zeitOk && p >= 0) {
    int a = wertAmTag(heuteTag() - 7);
    if (a >= 0) h += "<p class='t'>Änderung seit 7 Tagen: " + String(literVon(p) - literVon(a)) + " Liter</p>";
  }
  if (wetterOk) h += "<p class='t'>Wetter " + htmlEsc(ortName) + ": " + String(wTemp, 0) + " °C, " + wetterText(wCode) + "</p>";
  h += "<p class='t'>Version " + String(FW_VERSION) + "</p></div>";
  h += "<div class='k'><a class='b z' href='/einrichten'>WLAN oder Ort ändern</a></div></body></html>";
  server.send(200, "text/html", h);
}

void merkeFehlerText(char *aus, size_t n, bool kurz) {
  int g = trennGrund;
  if (g == 201) snprintf(aus, n, kurz ? "Nicht gefunden.|Hotspot auf 2,4 GHz|stellen?" : "WLAN nicht gefunden. Läuft es auf 5 GHz? Bitte auf 2,4 GHz stellen.");
  else if (g == 202 || g == 15 || g == 204 || g == 2 || g == 203)
    snprintf(aus, n, kurz ? "Passwort falsch?|Bitte nochmal|eingeben." : "Das Passwort scheint falsch zu sein.");
  else if (g == 210 || g == 211)
    snprintf(aus, n, kurz ? "WPA3 geht nicht.|Am Handy WPA2|einstellen." : "Das WLAN nutzt nur WPA3. Bitte WPA2 (oder WPA2/WPA3) einstellen.");
  else snprintf(aus, n, kurz ? "Keine Verbindung|(Fehler %d)" : "Keine Verbindung (Fehler %d).", g);
}

void starteVerbindungsversuch() {
  trennGrund = 0;
  verbindeZustand = 1;
  verbindeStart = millis();
  WiFi.disconnect(false, false);
  delay(50);
  WiFi.begin(neuName, neuPass);
  if (seite == S_INFO) seiteZeichnen(0);
}

void speichern() {
  String s = server.arg("s2");
  s.trim();
  if (s.length() == 0) s = server.arg("s");
  String p = server.arg("p");
  String o = server.arg("o");
  o.trim();
  if (s.length() == 0) {
    server.send(200, "text/html", String(FPSTR(HTML_KOPF)) + "<div class='k'>Bitte ein WLAN wählen.<a class='b z' href='/'>Zurück</a></div>");
    return;
  }
  // Ort sofort uebernehmen
  if (o != ortName) {
    snprintf(ortName, sizeof(ortName), "%s", o.c_str());
    prefs.putString("ort", ortName);
    prefs.putBool("ortOk", false);
    ortOk = false;
    wetterOk = false;
    letzteWetterAbfrage = 0;
  }
  // nur Ort geaendert (im Heimnetz, ohne neues Passwort)? Dann nicht neu verbinden.
  if (!portalAktiv && s == wlanName && p.length() == 0) {
    server.send(200, "text/html", String(FPSTR(HTML_KOPF)) + "<div class='k'><h1>Gespeichert</h1><p class='t'>Der Ort wurde geändert.</p><a class='b z' href='/'>Zurück</a></div>");
    return;
  }
  snprintf(neuName, sizeof(neuName), "%s", s.c_str());
  snprintf(neuPass, sizeof(neuPass), "%s", p.c_str());
  snprintf(neuOrt, sizeof(neuOrt), "%s", o.c_str());
  if (!portalAktiv) {  // Aenderung aus dem Heimnetz: Einrichtungs-WLAN dazu oeffnen, falls es schiefgeht
    startePortal(false);
  }
  seiteWarten();
  hintergrundVersuch = false;
  starteVerbindungsversuch();
}

void sendeStatus() {
  char t[120];
  if (verbindeZustand == 2) merkeFehlerText(t, sizeof(t), false); else t[0] = 0;
  server.send(200, "application/json", String("{\"z\":") + verbindeZustand + ",\"t\":\"" + t + "\"}");
}

void richteWebserverEin() {
  server.on("/", []() { if (portalAktiv) seiteEinrichtung(); else seiteStatus(); });
  server.on("/einrichten", seiteEinrichtung);
  server.on("/speichern", HTTP_POST, speichern);
  server.on("/status", sendeStatus);
  server.on("/wert.json", []() {
    int p = gutCm >= 0 ? (int)(prozentVon(gutCm) + 0.5) : -1;
    server.send(200, "application/json", "{\"prozent\":" + String(p) + ",\"liter\":" + String(p >= 0 ? literVon(p) : -1) + "}");
  });
  server.onNotFound([]() {
    if (portalAktiv) {  // Handys fragen beim Verbinden eine Testseite ab -> Einrichtung zeigen
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    } else server.send(404, "text/plain", "Nicht gefunden");
  });
  server.begin();
}

// fertige WLAN-Suche in eine eigene Liste kopieren (nach Empfang sortiert, ohne doppelte Namen)
void uebernehmeScan() {
  int n = WiFi.scanComplete();
  if (n < 0) return;
  netzAnzahl = 0;
  for (int i = 0; i < n; i++) {
    String nm = WiFi.SSID(i);
    if (nm.length() == 0 || nm == SETUP_WLAN) continue;
    int r = WiFi.RSSI(i);
    int gefunden = -1;
    for (int j = 0; j < netzAnzahl; j++) if (nm == netze[j].name) gefunden = j;
    if (gefunden >= 0) { if (r > netze[gefunden].rssi) netze[gefunden].rssi = r; continue; }
    if (netzAnzahl >= 30) continue;
    snprintf(netze[netzAnzahl].name, sizeof(netze[0].name), "%s", nm.c_str());
    netze[netzAnzahl].rssi = r;
    netzAnzahl++;
  }
  for (int i = 0; i < netzAnzahl; i++)
    for (int j = i + 1; j < netzAnzahl; j++)
      if (netze[j].rssi > netze[i].rssi) { Netz t = netze[i]; netze[i] = netze[j]; netze[j] = t; }
  WiFi.scanDelete();
}

void startePortal(bool trennen) {
  portalAktiv = true;
  verbindeZustand = 0;
  if (trennen) WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_WLAN, setupPass);
  dns.start(53, "*", WiFi.softAPIP());
  WiFi.scanNetworks(true);
  letzterScan = millis();
  letzterAltVersuch = millis();
  starteFunk();
  Serial.printf("Einrichtung aktiv: WLAN %s, Passwort %s\n", SETUP_WLAN, setupPass);
  seite = S_INFO;
}

void schliessePortal() {
  portalAktiv = false;
  verbindeZustand = 0;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  starteFunk();
  seite = S_FUELL;
  Serial.println("Einrichtung beendet");
}

// =====================================================================
//  Internet: Ort, Wetter, Update
// =====================================================================
bool holeJson(const String &url, JsonDocument &doc) {
  NetworkClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  if (!h.begin(c, url)) return false;
  int code = h.GET();
  bool ok = false;
  if (code == 200) ok = !deserializeJson(doc, h.getStream());
  h.end();
  return ok;
}

String urlKodieren(const char *s) {
  String o;
  const char *hex = "0123456789ABCDEF";
  for (; *s; s++) {
    uint8_t c = *s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.') o += (char)c;
    else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
  }
  return o;
}

void sucheOrt() {
  if (!ortName[0]) return;
  JsonDocument doc;
  String url = "https://geocoding-api.open-meteo.com/v1/search?count=1&language=de&format=json&name=" + urlKodieren(ortName);
  if (!holeJson(url, doc)) return;
  if (!doc["results"][0]["latitude"].is<float>()) { Serial.println("Ort nicht gefunden"); return; }
  ortLat = doc["results"][0]["latitude"];
  ortLon = doc["results"][0]["longitude"];
  ortOk = true;
  prefs.putFloat("lat", ortLat);
  prefs.putFloat("lon", ortLon);
  prefs.putBool("ortOk", true);
}

void holeWetter() {
  if (!ortOk) { sucheOrt(); if (!ortOk) return; }
  JsonDocument doc;
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(ortLat, 3) + "&longitude=" + String(ortLon, 3) +
               "&current=temperature_2m,weather_code&daily=precipitation_sum,temperature_2m_max,temperature_2m_min"
               "&timezone=Europe%2FBerlin&forecast_days=7";
  if (!holeJson(url, doc)) return;
  wTemp = doc["current"]["temperature_2m"] | 0.0;
  wCode = doc["current"]["weather_code"] | 0;
  for (int i = 0; i < 7; i++) {
    wRegen[i] = doc["daily"]["precipitation_sum"][i] | 0.0;
    wMax[i] = doc["daily"]["temperature_2m_max"][i] | 0.0;
    wMin[i] = doc["daily"]["temperature_2m_min"][i] | 0.0;
    const char *d = doc["daily"]["time"][i] | "2026-01-01";
    long tag = tageAusDatum(atoi(d), atoi(d + 5), atoi(d + 8));
    snprintf(wTag[i], sizeof(wTag[i]), "%s", i == 0 ? "Heu" : WT[(tag + 4) % 7]);
  }
  wetterOk = true;
}

void pruefeUpdate() {
  NetworkClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  if (!h.begin(c, URL_VERSION)) return;
  int code = h.GET();
  if (code != 200) { h.end(); snprintf(updateText, sizeof(updateText), "Update-Check fehlgeschlagen"); return; }
  String s = h.getString();
  h.end();
  s.trim();
  int neueste = s.toInt();
  Serial.printf("Version hier %d, bei GitHub %d\n", FW_VERSION, neueste);
  if (neueste <= FW_VERSION) { snprintf(updateText, sizeof(updateText), "aktuell"); return; }
  char z[40];
  snprintf(z, sizeof(z), "Version %d wird geladen", neueste);
  meldung("Update…", z);
  NetworkClientSecure c2;
  c2.setInsecure();
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(true);
  if (httpUpdate.update(c2, URL_FIRMWARE) != HTTP_UPDATE_OK) {
    snprintf(updateText, sizeof(updateText), "Update fehlgeschlagen");
    Serial.println(httpUpdate.getLastErrorString());
    seiteZeichnen(0);
  }
}

// =====================================================================
//  Touch
// =====================================================================
bool leseTouch(int &x, int &y) {
  if (!ts.tirqTouched() || !ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (p.z < 200) return false;
  x = map(p.x, 200, 3700, 0, 319);
  y = map(p.y, 240, 3800, 0, 239);
  if (TOUCH_X_UMKEHREN) x = 319 - x;
  x = constrain(x, 0, 319);
  y = constrain(y, 0, 239);
  return true;
}

bool tippAufKnopf(int x, int y) {
  if (seite == S_STATISTIK && zeitOk && y > 146 && y < 192) {
    if (x < 80) { if (wahlTage < TAGE_MAX - 1) wahlTage++; return true; }
    if (x > 240) { if (wahlTage > 1) wahlTage--; return true; }
  }
  if (seite == S_INFO && !portalAktiv && y > 158 && y < 210 && x > 24 && x < 296) {
    if (infoBestaetigen) { infoBestaetigen = false; startePortal(true); }
    else { infoBestaetigen = true; infoTippZeit = millis(); }
    return true;
  }
  return false;
}

int pruefeTouch(unsigned long jetzt) {
  int x, y;
  if (leseTouch(x, y)) {
    if (!fingerDrauf) { startX = x; startY = y; fingerDrauf = true; }
    letztX = x; letztY = y;
    fingerZeit = jetzt;
    return 0;
  }
  if (fingerDrauf && jetzt - fingerZeit > 80) {
    fingerDrauf = false;
    int dx = letztX - startX, dy = letztY - startY;
    if (abs(dx) >= WISCH_MIN && abs(dx) > abs(dy)) return dx < 0 ? 1 : -1;
    if (abs(dx) < 20 && abs(dy) < 20) {
      if (tippAufKnopf(startX, startY)) return 2;
      if (startX > 250) return 1;
      if (startX < 70) return -1;
    }
  }
  return 0;
}

// =====================================================================
//  Start
// =====================================================================
void setup() {
  Serial.begin(115200);
  pinMode(0, INPUT_PULLUP);
  pinMode(LICHT_PIN, INPUT);
  ledcAttach(21, 5000, 8);
  ledcWrite(21, 255);
  gfx->begin();
  touchSpi.begin(T_CLK, T_MISO, T_MOSI, T_CS);
  ts.begin(touchSpi);
  ts.setRotation(1);
  setzeFarben(true);
  ledcWrite(21, 70);

  // Einrichtungs-Passwort aus der Chip-Nummer: steht nirgends im Code
  uint64_t mac = ESP.getEfuseMac();
  snprintf(setupPass, sizeof(setupPass), "tank-%02x%02x%02x", (uint8_t)(mac >> 24), (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));

  memset(hist, 0, sizeof(hist));
  memset(tagWert, 255, sizeof(tagWert));
  memset(tagNr, 0, sizeof(tagNr));
  prefs.begin("tank", false);
  if (prefs.getULong("iv", 0) != HIST_INTERVALL_MS) {
    prefs.putULong("iv", HIST_INTERVALL_MS);
    prefs.putInt("n", 0);
  } else {
    histAnzahl = prefs.getInt("n", 0);
    if (histAnzahl < 0 || histAnzahl > HIST_MAX) histAnzahl = 0;
    prefs.getBytes("hist", hist, HIST_MAX);
  }
  prefs.getBytes("tagW", tagWert, TAGE_MAX);
  prefs.getBytes("tagN", tagNr, sizeof(tagNr));
  prefs.getString("wlan", wlanName, sizeof(wlanName));
  prefs.getString("pass", wlanPass, sizeof(wlanPass));
  prefs.getString("ort", ortName, sizeof(ortName));
  ortOk = prefs.getBool("ortOk", false);
  ortLat = prefs.getFloat("lat", 0);
  ortLon = prefs.getFloat("lon", 0);

  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  WiFi.onEvent([](arduino_event_id_t e, arduino_event_info_t info) {
    if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) trennGrund = info.wifi_sta_disconnected.reason;
  });
  if (!wlanName[0]) {
    startePortal(false);
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);  // sonst gehen Funkpakete vom Sender verloren
    WiFi.setAutoReconnect(true);
    WiFi.begin(wlanName, wlanPass);
    starteFunk();
  }
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
  richteWebserverEin();
  startZeit = millis();
  seiteZeichnen(0);
}

// =====================================================================
//  Hauptschleife
// =====================================================================
void loop() {
  unsigned long jetzt = millis();
  bool neueWerte = false, histNeu = false, neuZeichnen = false;

  if (portalAktiv) dns.processNextRequest();
  server.handleClient();

  int status = 0;
  if (letzteZeit != 0) {
    if (jetzt - letzteZeit > 15000) status = 3;
    else if (letzterAbstand < 0) status = 2;
    else status = 1;
  }

  bool verbunden = WiFi.status() == WL_CONNECTED;

  // ---- Einrichtung: Verbindungsversuch auswerten ----
  if (portalAktiv && verbindeZustand == 1) {
    bool schlimm = trennGrund == 201 || trennGrund == 202 || trennGrund == 210 || trennGrund == 211 || trennGrund == 15;
    if (verbunden) {
      verbindeZustand = 3;
      snprintf(wlanName, sizeof(wlanName), "%s", neuName);
      snprintf(wlanPass, sizeof(wlanPass), "%s", neuPass);
      prefs.putString("wlan", wlanName);
      prefs.putString("pass", wlanPass);
      portalZuAb = jetzt + 8000;  // Handy bekommt noch kurz "Verbunden!" zu sehen
      neuZeichnen = true;
    } else if (jetzt - verbindeStart > 25000 || (schlimm && jetzt - verbindeStart > 6000)) {
      verbindeZustand = hintergrundVersuch ? 0 : 2;
      merkeFehlerText(verbindeText, sizeof(verbindeText), true);
      WiFi.disconnect(false, false);
      hintergrundVersuch = false;
      Serial.printf("Verbindung fehlgeschlagen, Grund %d\n", trennGrund);
      neuZeichnen = true;
    }
  }
  if (portalAktiv && verbindeZustand == 3 && jetzt > portalZuAb) { schliessePortal(); neuZeichnen = true; }

  // ---- Einrichtung: WLAN-Liste aktuell halten, gespeichertes WLAN ab und zu probieren ----
  if (portalAktiv && verbindeZustand != 1) {
    if (WiFi.scanComplete() >= 0) uebernehmeScan();
    if (jetzt - letzterScan > 20000 && WiFi.scanComplete() != WIFI_SCAN_RUNNING) { WiFi.scanNetworks(true); letzterScan = jetzt; }
    // gespeichertes WLAN still nochmal probieren, aber nur wenn gerade kein Handy verbunden ist
    if (wlanName[0] && verbindeZustand == 0 && WiFi.softAPgetStationNum() == 0 && jetzt - letzterAltVersuch > 120000) {
      letzterAltVersuch = jetzt;
      hintergrundVersuch = true;
      snprintf(neuName, sizeof(neuName), "%s", wlanName);
      snprintf(neuPass, sizeof(neuPass), "%s", wlanPass);
      starteVerbindungsversuch();
    }
  }

  // ---- Bekanntes WLAN weg? Nach 2 Minuten Einrichtung mit QR-Code anbieten ----
  static unsigned long ohneWlanSeit = 0;
  if (!portalAktiv && wlanName[0]) {
    if (verbunden) ohneWlanSeit = 0;
    else if (ohneWlanSeit == 0) ohneWlanSeit = jetzt;
    else if (jetzt - ohneWlanSeit > 120000) { ohneWlanSeit = 0; startePortal(true); neuZeichnen = true; }
  }

  // ---- WLAN verbunden ----
  if (verbunden && !warVerbunden) {
    Serial.printf("WLAN verbunden, IP %s, Kanal %d\n", WiFi.localIP().toString().c_str(), WiFi.channel());
    snprintf(ipText, sizeof(ipText), "%s", WiFi.localIP().toString().c_str());
    MDNS.begin(HOSTNAME);
    MDNS.addService("http", "tcp", 80);
    letzteWetterAbfrage = 0;
    if (seite == S_INFO || seite == S_WETTER) neuZeichnen = true;
  }
  if (!verbunden && warVerbunden && (seite == S_INFO)) neuZeichnen = true;
  wlanVerbunden = verbunden && !portalAktiv;
  warVerbunden = verbunden;

  if (!zeitOk && time(nullptr) > 1700000000) {
    zeitOk = true;
    if (seite == S_STATISTIK || seite == S_VERLAUF) neuZeichnen = true;
  }

  // ---- Wetter alle 30 Minuten, Update 1 Minute nach Start und dann alle 24 Stunden ----
  if (wlanVerbunden && (letzteWetterAbfrage == 0 || jetzt - letzteWetterAbfrage > 1800000UL)) {
    letzteWetterAbfrage = jetzt;
    holeWetter();
    if (seite == S_WETTER) neuZeichnen = true;
  }
  if (wlanVerbunden && jetzt - startZeit > 60000 && (!updateGeprueft || jetzt - letzteUpdatePruefung > 86400000UL)) {
    updateGeprueft = true;
    letzteUpdatePruefung = jetzt;
    pruefeUpdate();
    if (seite == S_INFO) neuZeichnen = true;
  }

  // ---- Licht ----
  if (jetzt - letzteLichtMessung > 200) {
    letzteLichtMessung = jetzt;
    lichtRoh = analogRead(LICHT_PIN);
    float v = LICHT_UMKEHREN ? 4095 - lichtRoh : lichtRoh;
    lichtGlatt = (lichtGlatt < 0) ? v : lichtGlatt * 0.9f + v * 0.1f;
    if (modus == 0) {
      if (!dunkel && lichtGlatt > DUNKEL_AB) { setzeFarben(true); ledcWrite(21, 70); neuZeichnen = true; }
      else if (dunkel && lichtGlatt < HELL_AB) { setzeFarben(false); ledcWrite(21, 255); neuZeichnen = true; }
    }
  }

  // ---- Touch ----
  int r = pruefeTouch(jetzt);
  if (r == 1 || r == -1) { seite = (seite + r + SEITEN) % SEITEN; infoBestaetigen = false; neuZeichnen = true; }
  if (r == 2) neuZeichnen = true;
  if (infoBestaetigen && jetzt - infoTippZeit > 4000) { infoBestaetigen = false; if (seite == S_INFO) neuZeichnen = true; }

  // ---- BOOT-Taste: kurz = weiter, 1 s = Hell/Dunkel/Auto, 6 s = WLAN neu einrichten ----
  bool gedrueckt = (digitalRead(0) == LOW);
  if (gedrueckt && !tasteAlt) { tasteStart = jetzt; sehrLangErledigt = false; }
  if (gedrueckt && !sehrLangErledigt && jetzt - tasteStart >= 6000) {
    sehrLangErledigt = true;
    startePortal(true);
    neuZeichnen = true;
  }
  if (!gedrueckt && tasteAlt && !sehrLangErledigt) {
    unsigned long d = jetzt - tasteStart;
    if (d >= 1000) {
      modus = (modus + 1) % 3;
      bool dk = modus == 2 || (modus == 0 && lichtGlatt > (DUNKEL_AB + HELL_AB) / 2);
      setzeFarben(dk);
      ledcWrite(21, dk ? 70 : 255);
      neuZeichnen = true;
    } else if (d >= 40) {
      seite = (seite + 1) % SEITEN;
      neuZeichnen = true;
    }
  }
  tasteAlt = gedrueckt;

  // ---- Messwerte ----
  if (neu) {
    neu = false;
    if (letzterAbstand >= 0) gutCm = letzterAbstand;
    neueWerte = true;
  }
  if (status == 1 && gutCm >= 0 && (!ersteProbe || jetzt - letzteProbe >= HIST_INTERVALL_MS)) {
    speichereProbe(gutCm);
    ersteProbe = true;
    letzteProbe = jetzt;
    histNeu = true;
  }
  if (status == 1 && gutCm >= 0 && zeitOk && (letzteTagSpeicherung == 0 || jetzt - letzteTagSpeicherung > 3600000UL)) {
    letzteTagSpeicherung = jetzt;
    speichereTag(gutCm);
  }

  // ---- Bildschirm ----
  if (neuZeichnen) {
    seiteZeichnen(status);
  } else {
    if (seite == S_FUELL) {
      if (neueWerte && gutCm >= 0) zeichneWerte(gutCm);
      if (status != alterStatus) zeichneStatus(status);
    }
    if (seite == S_VERLAUF && histNeu) zeichneVerlauf();
  }
  alterStatus = status;
  delay(5);
}
