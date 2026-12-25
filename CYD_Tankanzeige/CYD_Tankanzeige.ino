// =====================================================================
//  CYD_Tankanzeige  -  Fuellstandsanzeige fuer die Zisterne (Version 14)
//
//  Seiten (wischen oder am Rand antippen):
//    1 Fuellstand  2 Verlauf  3 Statistik  4 Wetter  5 Einstellungen (WLAN, Protokoll)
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
//  Dateien im Ordner: CYD_Tankanzeige.ino, anzeige.h, schrift.h
//  Fehlerprotokoll: Kachel auf der Einstellungsseite, im Browser /protokoll,
//  und im Serial Monitor (115200)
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
#include <stdarg.h>
#include <esp_system.h>
#include <esp_heap_caps.h>

// ---------------- Version und Update-Adressen ----------------
extern const int FW_VERSION = 14;  // bei jeder neuen Version um 1 erhoehen (und in version.txt)
const char *URL_VERSION = "https://raw.githubusercontent.com/mhacid25/tankanzeige/main/version.txt";
const char *URL_FIRMWARE = "https://raw.githubusercontent.com/mhacid25/tankanzeige/main/firmware/CYD_Tankanzeige.bin";
extern const char *SETUP_WLAN = "Tankanzeige-Setup";
const char *HOSTNAME = "tankanzeige";

// ---------------- Display und Touch ----------------
Arduino_DataBus *bus = new Arduino_ESP32SPI(2, 15, 14, 13, 12, HSPI);
Arduino_GFX *tft = new Arduino_ILI9341(bus, GFX_NOT_DEFINED, 1);  // der echte Bildschirm
#include "anzeige.h"

// Bild erst im Speicher malen, dann in wenigen Bloecken zeigen.
// Der Speicher wird beim Start geholt: 120 Zeilen (2 Bloecke), notfalls weniger.
uint16_t *streifen = nullptr;
int streifenH = 0;
void holeStreifen() {
  const int hoehen[] = { 120, 80, 60, 40 };
  for (int h : hoehen) {
    streifen = (uint16_t *)heap_caps_malloc(320 * h * 2, MALLOC_CAP_8BIT);
    if (streifen) { streifenH = h; return; }
  }
}
void zeigeSeite(int status) {
  if (!streifen) return;
  lw.buf = streifen;
  lw.h = streifenH;
  for (int y = 0; y < 240; y += streifenH) {
    lw.y0 = y;
    seiteZeichnen(status);
    tft->draw16bitRGBBitmap(0, y, streifen, 320, streifenH);
  }
}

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
unsigned long verbundenSeit = 0;   // wann das WLAN zuletzt verbunden wurde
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
bool logGeaendert = false;
unsigned long logGespeichert = 0;

// WLAN-Ereignisse kommen aus einem anderen Programmteil; sie werden hier
// kurz gesammelt und in loop() ins Protokoll geschrieben.
struct WlanEreignis { uint8_t art; uint8_t grund; };
volatile WlanEreignis ereignisse[16];
volatile uint8_t ereignisKopf = 0, ereignisFuss = 0;
struct Netz { char name[33]; int rssi; int kanal; int verschl; };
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
//  Fehlerprotokoll
// =====================================================================
void logEintrag(const char *fmt, ...) {
  char text[LOG_LEN];
  char zeit[12];
  if (zeitOk) {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    snprintf(zeit, sizeof(zeit), "%02d:%02d", lt.tm_hour, lt.tm_min);
  } else {
    unsigned long s = millis() / 1000;
    snprintf(zeit, sizeof(zeit), "+%lu:%02lu", s / 60, s % 60);
  }
  va_list a;
  va_start(a, fmt);
  char inhalt[LOG_LEN];
  vsnprintf(inhalt, sizeof(inhalt), fmt, a);
  va_end(a);
  snprintf(text, sizeof(text), "%s %s", zeit, inhalt);
  int i;
  if (logAnzahl < LOG_MAX) { i = (logStart + logAnzahl) % LOG_MAX; logAnzahl++; }
  else { i = logStart; logStart = (logStart + 1) % LOG_MAX; }
  snprintf(logZeilen[i], LOG_LEN, "%s", text);
  Serial.printf("[Protokoll] %s\n", text);
  logGeaendert = true;
}

void ladeProtokoll() {
  if (prefs.getBytesLength("log") == sizeof(logZeilen)) {
    prefs.getBytes("log", logZeilen, sizeof(logZeilen));
    logAnzahl = prefs.getInt("logN", 0);
    logStart = prefs.getInt("logS", 0);
    if (logAnzahl < 0 || logAnzahl > LOG_MAX || logStart < 0 || logStart >= LOG_MAX) { logAnzahl = 0; logStart = 0; }
  }
}

void speichereProtokoll() {
  prefs.putBytes("log", logZeilen, sizeof(logZeilen));
  prefs.putInt("logN", logAnzahl);
  prefs.putInt("logS", logStart);
  logGeaendert = false;
  logGespeichert = millis();
}

const char *grundText(int g) {
  switch (g) {
    case 0: return "keine Antwort";
    case 2: return "Anmeldung abgelaufen";
    case 4: return "Verbindung abgelaufen";
    case 6: return "nicht angemeldet";
    case 7: return "nicht verbunden";
    case 8: return "selbst getrennt";
    case 15: return "Passwort falsch? (Handshake)";
    case 23: return "Anmeldung abgelehnt";
    case 36: return "selbst getrennt";
    case 39: return "Zeitüberschreitung";
    case 200: return "Signal verloren";
    case 201: return "WLAN nicht gefunden";
    case 202: return "Anmeldung abgelehnt";
    case 203: return "Verbindung abgelehnt";
    case 204: return "Passwort falsch? (Handshake)";
    case 205: return "Verbindung fehlgeschlagen";
    case 210: case 211: return "WPA3/Sicherheit passt nicht";
    default: return "unbekannt";
  }
}

const char *verschlText(int v) {
  switch (v) {
    case WIFI_AUTH_OPEN: return "offen";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK: return "nur WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "Enterprise";
    default: return "?";
  }
}

void verarbeiteWlanEreignisse() {
  while (ereignisFuss != ereignisKopf) {
    WlanEreignis e;
    e.art = ereignisse[ereignisFuss].art;
    e.grund = ereignisse[ereignisFuss].grund;
    ereignisFuss = (ereignisFuss + 1) % 16;
    if (e.art == 1) logEintrag("WLAN getrennt: %d %s", e.grund, grundText(e.grund));
    else if (e.art == 2) logEintrag("WLAN angemeldet, warte auf IP");
    else if (e.art == 3) logEintrag("IP %s, Kanal %d, %d dBm", WiFi.localIP().toString().c_str(), WiFi.channel(), WiFi.RSSI());
    else if (e.art == 4) logEintrag("Handy mit Setup-WLAN verbunden");
    else if (e.art == 5) logEintrag("Handy vom Setup-WLAN getrennt");
  }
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
// Verlauf und Tageswerte auf null (z. B. wenn alles fertig eingebaut ist)
void loescheVerlauf() {
  memset(hist, 0, sizeof(hist));
  histAnzahl = 0;
  memset(tagWert, 255, sizeof(tagWert));
  memset(tagNr, 0, sizeof(tagNr));
  prefs.putBytes("hist", hist, HIST_MAX);
  prefs.putInt("n", 0);
  prefs.putBytes("tagW", tagWert, TAGE_MAX);
  prefs.putBytes("tagN", tagNr, sizeof(tagNr));
  logEintrag("Verlauf gelöscht (Knopf)");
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
  h += "<button type='submit'>Verbinden</button></form></div>";
  h += "<div class='k'><a class='b z' href='/protokoll'>Fehlerprotokoll ansehen</a></div></body></html>";
  server.send(200, "text/html", h);
}

void seiteWarten() {
  String h = FPSTR(HTML_KOPF);
  h += "<div class='k'><h1>Verbinde…</h1><p id='m' class='t'>Mit <b>" + htmlEsc(neuName) + "</b>, bitte kurz warten.</p>";
  h += "<a class='b z' href='/' id='zur' style='display:none'>Nochmal eingeben</a></div>";
  h += "<script>function f(){fetch('/status').then(r=>r.json()).then(j=>{var m=document.getElementById('m');"
       "if(j.z==3){m.innerHTML='<span class=ok>Verbunden!</span> Die Anzeige startet jetzt normal. Dieses Fenster kann zu.';}"
       "else if(j.z==2){m.innerHTML='<span class=f>Hat nicht geklappt.</span><br>'+j.t+'<br><a href=/protokoll>Protokoll ansehen</a>';document.getElementById('zur').style.display='block';}"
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
  h += "<div class='k'><a class='b z' href='/export.csv'>Verlauf als CSV laden</a><a class='b z' href='/einrichten'>WLAN oder Ort ändern</a><a class='b z' href='/protokoll'>Fehlerprotokoll</a></div></body></html>";
  server.send(200, "text/html", h);
}

// Verlauf als CSV-Tabelle (Semikolon, damit Excel sie direkt richtig oeffnet)
void sendeCsv() {
  String c = "\xEF\xBB\xBF";  // Kennung fuer Umlaute (UTF-8)
  c += "Art;Datum;Uhrzeit;Fuellstand %;Liter\r\n";
  char z[80], d[24];
  if (zeitOk) {
    long heute = heuteTag();
    for (int k = TAGE_MAX - 1; k >= 0; k--) {
      int v = wertAmTag(heute - k);
      if (v < 0) continue;
      time_t t = (time_t)(heute - k) * 86400 + 43200;
      struct tm g;
      gmtime_r(&t, &g);
      snprintf(z, sizeof(z), "Tageswert;%02d.%02d.%04d;;%d;%d\r\n", g.tm_mday, g.tm_mon + 1, g.tm_year + 1900, v, literVon(v));
      c += z;
    }
  }
  time_t jetzt = time(nullptr);
  for (int i = 0; i < histAnzahl; i++) {
    long vorher = (long)(histAnzahl - 1 - i) * (long)(HIST_INTERVALL_MS / 1000);
    if (zeitOk) {
      time_t t = jetzt - vorher;
      struct tm lt;
      localtime_r(&t, &lt);
      strftime(d, sizeof(d), "%d.%m.%Y;%H:%M", &lt);
    } else snprintf(d, sizeof(d), ";vor %ld h", vorher / 3600);
    snprintf(z, sizeof(z), "alle 3 Stunden;%s;%d;%d\r\n", d, hist[i], literVon(hist[i]));
    c += z;
  }
  server.sendHeader("Content-Disposition", "attachment; filename=tankanzeige-verlauf.csv");
  server.send(200, "text/csv; charset=utf-8", c);
  logEintrag("CSV-Export geladen");
}

void merkeFehlerText(char *aus, size_t n, bool kurz) {
  int g = trennGrund;
  if (g == 201) snprintf(aus, n, kurz ? "Nicht gefunden.|Hotspot auf 2,4 GHz|stellen?" : "WLAN nicht gefunden. Läuft es auf 5 GHz? Bitte auf 2,4 GHz stellen.");
  else if (g == 202 || g == 15 || g == 204 || g == 2 || g == 203)
    snprintf(aus, n, kurz ? "Passwort falsch?|Bitte nochmal|eingeben." : "Das Passwort scheint falsch zu sein.");
  else if (g == 210 || g == 211)
    snprintf(aus, n, kurz ? "WPA3 geht nicht.|Am Handy WPA2|einstellen." : "Das WLAN nutzt nur WPA3. Bitte WPA2 (oder WPA2/WPA3) einstellen.");
  else if (g == 0) snprintf(aus, n, kurz ? "Keine Antwort.|Hotspot an und|in der Nähe?" : "Keine Antwort vom WLAN. Ist es eingeschaltet und in der Nähe?");
  else snprintf(aus, n, kurz ? "Keine Verbindung|(Fehler %d)|siehe Protokoll" : "Keine Verbindung (Fehler %d). Details im Protokoll.", g);
}

void starteVerbindungsversuch() {
  verbindeZustand = 1;
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  delay(200);
  trennGrund = 0;
  int gefunden = -1;
  for (int i = 0; i < netzAnzahl; i++) if (strcmp(netze[i].name, neuName) == 0) gefunden = i;
  if (gefunden >= 0)
    logEintrag("%s: %s (Kanal %d, %d dBm, %s)", hintergrundVersuch ? "Probiere" : "Verbinde", neuName,
               netze[gefunden].kanal, netze[gefunden].rssi, verschlText(netze[gefunden].verschl));
  else
    logEintrag("%s: %s (nicht in der Liste)", hintergrundVersuch ? "Probiere" : "Verbinde", neuName);
  verbindeStart = millis();
  WiFi.begin(neuName, neuPass);
  if (seite == S_INFO) zeigeSeite(0);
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

void seiteProtokoll() {
  String h = FPSTR(HTML_KOPF);
  h += "<div class='k'><h1>Protokoll</h1><p class='t'>Neuestes oben. Version " + String(FW_VERSION) + "</p><pre style='white-space:pre-wrap;font-size:13px'>";
  for (int i = logAnzahl - 1; i >= 0; i--) { h += htmlEsc(logZeile(i)); h += "\n"; }
  h += "</pre><a class='b z' href='/'>Zurück</a></div></body></html>";
  server.send(200, "text/html", h);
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
  server.on("/protokoll", seiteProtokoll);
  server.on("/export.csv", sendeCsv);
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
    netze[netzAnzahl].kanal = WiFi.channel(i);
    netze[netzAnzahl].verschl = WiFi.encryptionType(i);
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
  WiFi.setAutoReconnect(false);  // sonst springt das Einrichtungs-WLAN dauernd den Kanal
  if (wlanName[0]) {             // klappt das gespeicherte WLAN doch noch, gilt das als Erfolg
    snprintf(neuName, sizeof(neuName), "%s", wlanName);
    snprintf(neuPass, sizeof(neuPass), "%s", wlanPass);
  }
  if (trennen) WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_WLAN, setupPass);
  dns.start(53, "*", WiFi.softAPIP());
  WiFi.scanNetworks(true);
  letzterScan = millis();
  letzterAltVersuch = millis();
  starteFunk();
  logEintrag("Einrichtung offen (%s)", SETUP_WLAN);
  seite = S_INFO;
}

void schliessePortal() {
  portalAktiv = false;
  verbindeZustand = 0;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  starteFunk();
  seite = S_FUELL;
  logEintrag("Einrichtung beendet");
}

// =====================================================================
//  Internet: Ort, Wetter, Update
// =====================================================================
bool holeJson(const String &url, JsonDocument &doc) {
  NetworkClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  h.useHTTP10(true);  // Antwort am Stueck, nicht in "Chunks" (sonst kann ArduinoJson sie nicht lesen)
  if (!h.begin(c, url)) return false;
  int code = h.GET();
  bool ok = false;
  DeserializationError fehler;
  if (code == 200) { fehler = deserializeJson(doc, h.getStream()); ok = !fehler; }
  h.end();
  const char *was = url.indexOf("geocoding") > 0 ? "Ort" : "Wetter";
  if (code != 200) logEintrag("Internet-Fehler %d (%s)", code, was);
  else if (!ok) logEintrag("%s: Antwort unlesbar (%s)", was, fehler.c_str());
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
  if (!doc["results"][0]["latitude"].is<float>()) { logEintrag("Ort nicht gefunden: %s", ortName); return; }
  ortLat = doc["results"][0]["latitude"];
  ortLon = doc["results"][0]["longitude"];
  ortOk = true;
  logEintrag("Ort gefunden: %s", ortName);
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
  if (!wetterOk) logEintrag("Wetter geladen");
  wetterOk = true;
}

void pruefeUpdate() {
  NetworkClientSecure c;
  c.setInsecure();
  HTTPClient h;
  h.setTimeout(8000);
  if (!h.begin(c, URL_VERSION)) return;
  int code = h.GET();
  if (code != 200) { h.end(); snprintf(updateText, sizeof(updateText), "Update-Check fehlgeschlagen"); logEintrag("Update-Check Fehler %d", code); return; }
  String s = h.getString();
  h.end();
  s.trim();
  int neueste = s.toInt();
  if (neueste <= FW_VERSION) { snprintf(updateText, sizeof(updateText), "aktuell"); logEintrag("Update-Check: aktuell (v%d)", FW_VERSION); return; }
  logEintrag("Update auf Version %d startet", neueste);
  speichereProtokoll();
  snprintf(meldung1, sizeof(meldung1), "Update…");
  snprintf(meldung2, sizeof(meldung2), "Version %d wird geladen", neueste);
  zeigeSeite(0);
  NetworkClientSecure c2;
  c2.setInsecure();
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(true);
  if (httpUpdate.update(c2, URL_FIRMWARE) != HTTP_UPDATE_OK) {
    snprintf(updateText, sizeof(updateText), "Update fehlgeschlagen");
    logEintrag("Update Fehler: %s", httpUpdate.getLastErrorString().c_str());
    meldung1[0] = 0;
    zeigeSeite(0);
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
  if (seite == S_STATISTIK && zeitOk && y > 150 && y < 204) {
    if (x < 80) { if (wahlTage < TAGE_MAX - 1) wahlTage++; return true; }
    if (x > 240) { if (wahlTage > 1) wahlTage--; return true; }
  }
  if (seite == S_INFO && !portalAktiv) {
    if (protokollVoll) { protokollVoll = false; return true; }  // ganze Liste: jedes Tippen = zurueck
    if (exportZeigen) { exportZeigen = false; return true; }    // Export-Ansicht: jedes Tippen = zurueck
    if (y > 114 && y < 160 && x > 24 && x < 296) {
      if (x >= 112 && x < 208) { infoBestaetigen = 0; exportZeigen = true; return true; }  // Mitte: Export
      int k = x < 112 ? 1 : 2;   // links WLAN, rechts Verlauf loeschen
      if (infoBestaetigen == k) {
        infoBestaetigen = 0;
        if (k == 1) { logEintrag("WLAN neu einrichten (Knopf)"); startePortal(true); }
        else loescheVerlauf();
      } else { infoBestaetigen = k; infoTippZeit = millis(); }
      return true;
    }
    if (y >= 160 && y < 224 && x > 24 && x < 296) { protokollVoll = true; return true; }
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
  holeStreifen();  // gleich am Anfang, solange noch viel Speicher am Stueck frei ist
  tft->begin();
  touchSpi.begin(T_CLK, T_MISO, T_MOSI, T_CS);
  ts.begin(touchSpi);
  ts.setRotation(1);
  setzeFarben(false);  // Standard: heller Modus (besser lesbar)
  ledcWrite(21, 255);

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
  ladeProtokoll();
  const char *rg = "?";
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: rg = "Strom an"; break;
    case ESP_RST_EXT: rg = "RST-Taste"; break;
    case ESP_RST_SW: rg = "Neustart"; break;
    case ESP_RST_PANIC: rg = "Absturz"; break;
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: rg = "hing fest (Watchdog)"; break;
    case ESP_RST_BROWNOUT: rg = "zu wenig Strom"; break;
    default: break;
  }
  logEintrag("Start v%d (%s)", FW_VERSION, rg);
  if (streifenH != 120) logEintrag("Bildspeicher klein: %d Zeilen", streifenH);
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
    uint8_t art = 0, grund = 0;
    if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      grund = info.wifi_sta_disconnected.reason;
      art = 1;
      if (grund != 8 && grund != 36) trennGrund = grund;  // 8/36 = wir haben selbst getrennt
    } else if (e == ARDUINO_EVENT_WIFI_STA_CONNECTED) art = 2;
    else if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) art = 3;
    else if (e == ARDUINO_EVENT_WIFI_AP_STACONNECTED) art = 4;
    else if (e == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) art = 5;
    if (art) {
      uint8_t k = ereignisKopf;
      ereignisse[k].art = art;
      ereignisse[k].grund = grund;
      ereignisKopf = (k + 1) % 16;
    }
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
  // Zeitserver als feste Adresse (ohne Namen): sonst kann die Namenssuche der Uhr
// mit der Wetter-Abfrage zusammenstossen und das Display stuerzt ab (Fehler im esp32-Core).
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "162.159.200.123", "162.159.200.1");
  richteWebserverEin();
  startZeit = millis();
  zeigeSeite(0);
}

// =====================================================================
//  Hauptschleife
// =====================================================================
void loop() {
  unsigned long jetzt = millis();
  bool neueWerte = false, histNeu = false, neuZeichnen = false;

  if (portalAktiv) dns.processNextRequest();
  server.handleClient();
  verarbeiteWlanEreignisse();
  if (logGeaendert && jetzt - logGespeichert > 10000) speichereProtokoll();
  static int logStandGezeigt = -1;
  if (seite == S_INFO && logAnzahl + logStart * 100 != logStandGezeigt) {
    static unsigned long z = 0;
    if (jetzt - z > 1000) { z = jetzt; logStandGezeigt = logAnzahl + logStart * 100; zeigeSeite(0); }
  }

  int status = 0;
  if (letzteZeit != 0) {
    if (millis() - letzteZeit > 30000) status = 3;
    else if (letzterAbstand < 0) status = 2;
    else status = 1;
  }

  bool verbunden = WiFi.status() == WL_CONNECTED;

  // ---- Einrichtung: Verbindungsversuch auswerten ----
  // Erfolg zaehlt immer, auch wenn die Verbindung erst nach Ablauf der Wartezeit kam.
  if (portalAktiv && verbunden && neuName[0] && verbindeZustand != 3) {
    verbindeZustand = 3;
    snprintf(wlanName, sizeof(wlanName), "%s", neuName);
    snprintf(wlanPass, sizeof(wlanPass), "%s", neuPass);
    prefs.putString("wlan", wlanName);
    prefs.putString("pass", wlanPass);
    logEintrag("Verbunden mit %s, gespeichert", wlanName);
    hintergrundVersuch = false;
    portalZuAb = jetzt + 8000;  // Handy bekommt noch kurz "Verbunden!" zu sehen
    neuZeichnen = true;
  } else if (portalAktiv && verbindeZustand == 1) {
    bool schlimm = trennGrund == 201 || trennGrund == 202 || trennGrund == 210 || trennGrund == 211 ||
                   trennGrund == 15 || trennGrund == 204;
    unsigned long dauer = millis() - verbindeStart;  // millis() statt "jetzt": der Versuch kann erst nach "jetzt" gestartet sein
    if (dauer > 45000 || (schlimm && dauer > 15000)) {
      merkeFehlerText(verbindeText, sizeof(verbindeText), true);
      logEintrag("Fehlgeschlagen: %d %s", trennGrund, grundText(trennGrund));
      WiFi.disconnect(false, false);
      verbindeZustand = hintergrundVersuch ? 0 : 2;
      if (hintergrundVersuch) neuName[0] = 0;
      hintergrundVersuch = false;
      neuZeichnen = true;
    }
  }
  if (portalAktiv && verbindeZustand == 3 && (long)(millis() - portalZuAb) > 0) { schliessePortal(); neuZeichnen = true; }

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
    else if (jetzt - ohneWlanSeit > 120000) { ohneWlanSeit = 0; logEintrag("%s 2 Min. nicht erreichbar", wlanName); startePortal(true); neuZeichnen = true; }
  }

  // ---- WLAN verbunden ----
  if (verbunden && !warVerbunden) {
    Serial.printf("WLAN verbunden, IP %s, Kanal %d\n", WiFi.localIP().toString().c_str(), WiFi.channel());
    snprintf(ipText, sizeof(ipText), "%s", WiFi.localIP().toString().c_str());
    verbundenSeit = millis();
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
  if (wlanVerbunden && (zeitOk || jetzt - verbundenSeit > 20000) && (letzteWetterAbfrage == 0 || jetzt - letzteWetterAbfrage > 1800000UL)) {
    letzteWetterAbfrage = jetzt;
    holeWetter();
    if (seite == S_WETTER || seite == S_ZUFLUSS) neuZeichnen = true;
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
  if (r == 1 || r == -1) { seite = (seite + r + SEITEN) % SEITEN; infoBestaetigen = 0; protokollVoll = false; exportZeigen = false; neuZeichnen = true; }
  if (r == 2) neuZeichnen = true;
  if (infoBestaetigen && jetzt - infoTippZeit > 4000) { infoBestaetigen = 0; if (seite == S_INFO) neuZeichnen = true; }

  // ---- BOOT-Taste: kurz = weiter, 1 s = Hell/Dunkel/Auto, 6 s = WLAN neu einrichten ----
  bool gedrueckt = (digitalRead(0) == LOW);
  if (gedrueckt && !tasteAlt) { tasteStart = jetzt; sehrLangErledigt = false; }
  if (gedrueckt && !sehrLangErledigt && jetzt - tasteStart >= 6000) {
    sehrLangErledigt = true;
    logEintrag("BOOT 6 s: WLAN neu einrichten");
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
      protokollVoll = false;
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

  // ---- Bildschirm: immer die ganze Seite im Speicher malen und in einem Rutsch zeigen ----
  static int gezeigtCm = -999;
  int cmJetzt = gutCm >= 0 ? (int)(gutCm + 0.5f) : -999;
  if (seite == S_FUELL && (cmJetzt != gezeigtCm || status != alterStatus)) neuZeichnen = true;
  if ((seite == S_STATISTIK || seite == S_ZUFLUSS) && cmJetzt != gezeigtCm) neuZeichnen = true;
  if (seite == S_VERLAUF && histNeu) neuZeichnen = true;
  if (neuZeichnen) {
    zeigeSeite(status);
    gezeigtCm = cmJetzt;
  }
  if (status != alterStatus) {
    if (status == 1 && alterStatus != 1) logEintrag("Sensor: Funk ok");
    if (status == 2) logEintrag("Sensor: kein Echo");
    if (status == 3) logEintrag("Sensor: Funk weg");
  }
  alterStatus = status;
  delay(5);
}
