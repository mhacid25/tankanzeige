// anzeige.h - alles, was auf den Bildschirm gezeichnet wird.
// Glatte (anti-aliased) Schrift und runde Formen: Kanten werden mit der
// Hintergrundfarbe gemischt, dadurch wirkt nichts mehr treppig.
#pragma once
#include "schrift.h"

// ---------------- Leinwand ----------------
// Es wird nicht direkt auf den Bildschirm gemalt, sondern erst in einen
// Speicher-Streifen (320 x 120 Pixel). Ist der fertig, kommt er in einem
// Rutsch aufs Display. So sieht man keine Streifen beim Aufbau.
class Leinwand {
 public:
  uint16_t *buf = nullptr;
  int y0 = 0, h = 240;  // welcher Teil des Bildschirms gerade im Speicher liegt
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
  inline void drawPixel(int x, int y, uint16_t c) {
    y -= y0;
    if ((unsigned)x < 320u && (unsigned)y < (unsigned)h) buf[y * 320 + x] = c;
  }
  inline uint16_t getPixel(int x, int y) {
    y -= y0;
    if ((unsigned)x < 320u && (unsigned)y < (unsigned)h) return buf[y * 320 + x];
    return 0;
  }
  void fillRect(int x, int y, int w, int hh, uint16_t c) {
    int xa = x < 0 ? 0 : x, xb = x + w > 320 ? 320 : x + w;
    int ya = y < y0 ? y0 : y, yb = y + hh > y0 + h ? y0 + h : y + hh;
    for (int yy = ya; yy < yb; yy++) {
      uint16_t *p = buf + (yy - y0) * 320;
      for (int xx = xa; xx < xb; xx++) p[xx] = c;
    }
  }
  void fillScreen(uint16_t c) { for (int i = 0; i < 320 * h; i++) buf[i] = c; }
  void drawFastHLine(int x, int y, int w, uint16_t c) { fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int hh, uint16_t c) { fillRect(x, y, 1, hh, c); }
  void draw16bitRGBBitmap(int x, int y, const uint16_t *b, int w, int hh) {
    for (int j = 0; j < hh; j++) {
      int yy = y + j - y0;
      if ((unsigned)yy >= (unsigned)h) continue;
      for (int i = 0; i < w; i++) {
        int xx = x + i;
        if ((unsigned)xx < 320u) buf[yy * 320 + xx] = b[j * w + i];
      }
    }
  }
};
Leinwand lw;
Leinwand *gfx = &lw;

// ---------------- Zustand, den die Seiten anzeigen ----------------
const int HIST_MAX = 56;                              // 7 Tage, alle 3 Stunden
const unsigned long HIST_INTERVALL_MS = 10800000UL;
const int TAGE_MAX = 400;
const int SEITEN = 6;
enum { S_FUELL = 0, S_VERLAUF, S_WETTER, S_ZUFLUSS, S_STATISTIK, S_INFO };  // S_INFO = Einstellungen

const float ABSTAND_LEER_CM = 100.0;
const float ABSTAND_VOLL_CM = 25.0;
const float TANK_LITER = 1000.0;
// Regen vom Dach: 12 m x 15 m = 180 m². 1 mm Regen = 1 Liter je m².
// Nicht alles kommt an (Verdunstung, Spritzer, Filter, Überlauf der Rinne): wir rechnen mit 50 %.
const float DACH_M2 = 12.0 * 15.0;
const float DACH_FAKTOR = 0.5;

uint16_t cBg, cKarte, cText, cText2, cSpur, cBlau, cOrange, cRot, cGruen, cGelb, cWeiss;
bool dunkel = false;
int modus = 1;  // 0 Auto, 1 Hell, 2 Dunkel (Standard: Hell)
float lichtGlatt = -1;

int seite = 0;
float gutCm = -1;
int letzterCm = -999;
uint8_t hist[HIST_MAX];
int histAnzahl = 0;
uint8_t tagWert[TAGE_MAX];
uint16_t tagNr[TAGE_MAX];
int wahlTage = 7;
bool zeitOk = false;

// Wetter
bool wetterOk = false;
float wTemp = 0;
int wCode = 0;
float wRegen[7], wMax[7], wMin[7];
char wTag[7][4];

// WLAN / Info
char wlanName[33] = "";
char ortName[48] = "";
bool ortOk = false;
bool portalAktiv = false;
bool wlanVerbunden = false;
char ipText[20] = "";
char setupPass[16] = "";
char updateText[40] = "noch nicht geprüft";
int infoBestaetigen = 0;    // 0 nichts, 1 WLAN-Knopf, 2 Verlauf-Knopf: "nochmal tippen"
bool exportZeigen = false;   // Export-Knopf angetippt: QR-Code zur CSV-Datei zeigen
bool protokollVoll = false;   // Protokoll-Kachel angetippt: ganze Liste zeigen
char meldung1[40] = "", meldung2[48] = "";  // grosse Meldung (z. B. beim Update)
int verbindeZustand = 0;      // 0 nichts, 1 verbinde gerade, 2 Fehler, 3 geklappt
char verbindeText[64] = "";
extern const int FW_VERSION;

// Fehlerprotokoll: die letzten 40 Ereignisse (neuestes zuletzt)
const int LOG_MAX = 40, LOG_LEN = 60;
char logZeilen[LOG_MAX][LOG_LEN];
int logAnzahl = 0, logStart = 0;
const char *logZeile(int i) { return logZeilen[(logStart + i) % LOG_MAX]; }  // i = 0 aelteste
extern const char *SETUP_WLAN;

bool istFehlerZeile(const char *l);
void textGekuerzt(int x, int y, const AAFont &f, uint16_t farbe, const char *s, int maxB, uint16_t bg);
void textRechtsGekuerzt(int xr, int y, const AAFont &f, uint16_t farbe, const char *s, int maxB, uint16_t bg);

// ---------------- Rechnen ----------------
float prozentVon(float cm) {
  float p = (ABSTAND_LEER_CM - cm) / (ABSTAND_LEER_CM - ABSTAND_VOLL_CM) * 100.0;
  if (p < 0) p = 0;
  if (p > 100) p = 100;
  return p;
}
int literVon(int p) { return (int)(p * TANK_LITER / 100.0 + 0.5); }

long tageAusDatum(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
long heuteTag() {
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  return tageAusDatum(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
}
const char *WT[] = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
void datumText(long tag, char *out, size_t n) {
  time_t t = (time_t)tag * 86400 + 43200;
  struct tm g;
  gmtime_r(&t, &g);
  snprintf(out, n, "%s %02d.%02d.%04d", WT[g.tm_wday], g.tm_mday, g.tm_mon + 1, g.tm_year + 1900);
}
int wertAmTag(long tag) {
  int i = tag % TAGE_MAX;
  if (tagNr[i] == (uint16_t)(tag & 0xFFFF) && tagWert[i] != 255) return tagWert[i];
  return -1;
}
const char *wetterText(int c) {
  if (c == 0) return "Sonnig";
  if (c <= 2) return "Leicht bewölkt";
  if (c == 3) return "Bewölkt";
  if (c == 45 || c == 48) return "Nebel";
  if (c >= 51 && c <= 57) return "Nieselregen";
  if (c >= 61 && c <= 67) return "Regen";
  if (c >= 71 && c <= 77) return "Schnee";
  if (c >= 80 && c <= 82) return "Schauer";
  if (c >= 85 && c <= 86) return "Schneeschauer";
  if (c >= 95) return "Gewitter";
  return "–";
}

// ---------------- Farben mischen ----------------
// a = 0 (nur Hintergrund) bis 255 (nur Vordergrund)
uint16_t mische(uint16_t fg, uint16_t bg, int a) {
  if (a <= 0) return bg;
  if (a >= 255) return fg;
  int rf = fg >> 11, gf = (fg >> 5) & 63, bf = fg & 31;
  int rb = bg >> 11, gb = (bg >> 5) & 63, bb = bg & 31;
  int r = (rf * a + rb * (255 - a) + 127) / 255;
  int g = (gf * a + gb * (255 - a) + 127) / 255;
  int b = (bf * a + bb * (255 - a) + 127) / 255;
  return (r << 11) | (g << 5) | b;
}

void setzeFarben(bool d) {
  dunkel = d;
  cWeiss = gfx->color565(255, 255, 255);
  cBlau = d ? gfx->color565(10, 132, 255) : gfx->color565(0, 122, 255);
  cOrange = d ? gfx->color565(255, 159, 10) : gfx->color565(255, 149, 0);
  cRot = d ? gfx->color565(255, 69, 58) : gfx->color565(255, 59, 48);
  cGruen = d ? gfx->color565(48, 209, 88) : gfx->color565(52, 199, 89);
  cGelb = gfx->color565(255, 204, 0);
  if (d) {
    cBg = gfx->color565(0, 0, 0);
    cKarte = gfx->color565(28, 28, 30);
    cText = gfx->color565(255, 255, 255);
    cText2 = gfx->color565(152, 152, 157);
    cSpur = gfx->color565(50, 50, 53);
  } else {
    cBg = gfx->color565(242, 242, 247);
    cKarte = gfx->color565(255, 255, 255);
    cText = gfx->color565(0, 0, 0);
    cText2 = gfx->color565(128, 128, 133);
    cSpur = gfx->color565(229, 229, 234);
  }
}

uint16_t farbeFuer(int p) {
  if (p < 15) return cRot;
  if (p < 30) return cOrange;
  return cBlau;
}

// ---------------- Glatte Schrift ----------------
static uint16_t zeichenPuffer[64 * 64];

uint16_t naechsterCode(const char *&s) {
  uint8_t c = *s++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0) { uint16_t r = (c & 0x1F) << 6; r |= (*s++ & 0x3F); return r; }
  if ((c & 0xF0) == 0xE0) { uint16_t r = (c & 0x0F) << 12; r |= (*s++ & 0x3F) << 6; r |= (*s++ & 0x3F); return r; }
  return '?';
}

const AAGlyph *sucheGlyph(const AAFont &f, uint16_t code) {
  int lo = 0, hi = f.n - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    uint16_t c = f.gl[m].code;
    if (c == code) return &f.gl[m];
    if (c < code) lo = m + 1; else hi = m - 1;
  }
  return nullptr;
}

int textBreite(const AAFont &f, const char *s) {
  int w = 0;
  while (*s) {
    const AAGlyph *g = sucheGlyph(f, naechsterCode(s));
    if (!g) g = sucheGlyph(f, '?');
    if (g) w += g->adv;
  }
  return w;
}

#ifdef HOST
bool ueberlauf = false;
#endif
// y ist die Grundlinie (wie bei normaler Schrift)
int text(int x, int y, const AAFont &f, uint16_t farbe, const char *s, uint16_t bg) {
  while (*s) {
    const AAGlyph *g = sucheGlyph(f, naechsterCode(s));
    if (!g) g = sucheGlyph(f, '?');
    if (!g) continue;
    if (g->w && g->h && g->w * g->h <= (int)(sizeof(zeichenPuffer) / 2)) {
      const uint8_t *p = f.bmp + g->off;
      int n = g->w * g->h;
      for (int i = 0; i < n; i++) {
        uint8_t b = p[i >> 1];
        int a = (i & 1) ? (b & 15) : (b >> 4);
        zeichenPuffer[i] = mische(farbe, bg, a * 17);
      }
      gfx->draw16bitRGBBitmap(x + g->xo, y + g->yo, zeichenPuffer, g->w, g->h);
#ifdef HOST
      if (x + g->xo < 18 || x + g->xo + g->w > 302 || y + g->yo + g->h > 216) ueberlauf = true;
#endif
    }
    x += g->adv;
  }
  return x;
}
int text(int x, int y, const AAFont &f, uint16_t farbe, const char *s) { return text(x, y, f, farbe, s, cKarte); }
void textRechts(int xr, int y, const AAFont &f, uint16_t farbe, const char *s, uint16_t bg) { text(xr - textBreite(f, s), y, f, farbe, s, bg); }
void textRechts(int xr, int y, const AAFont &f, uint16_t farbe, const char *s) { textRechts(xr, y, f, farbe, s, cKarte); }
void textMitte(int xm, int y, const AAFont &f, uint16_t farbe, const char *s, uint16_t bg) { text(xm - textBreite(f, s) / 2, y, f, farbe, s, bg); }
void textMitte(int xm, int y, const AAFont &f, uint16_t farbe, const char *s) { textMitte(xm, y, f, farbe, s, cKarte); }

// ---------------- Glatte Formen ----------------
// Abgerundetes Rechteck mit weichen Ecken (bg = Farbe dahinter).
// abY: erst ab dieser Zeile zeichnen (fuer den Wasserstand im runden Tank).
void rundRechteckAb(int x, int y, int w, int h, int r, uint16_t farbe, uint16_t bg, int abY) {
  if (w <= 0 || h <= 0) return;
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  int y0 = abY > y ? abY : y;
  for (int yy = y0; yy < y + h; yy++) {
    int oben = yy - y, unten = y + h - 1 - yy;
    if (oben >= r && unten >= r) { gfx->drawFastHLine(x, yy, w, farbe); continue; }
    int dy = oben < r ? oben : unten;
    gfx->drawFastHLine(x + r, yy, w - 2 * r, farbe);
    float cy = r - (dy + 0.5f);
    for (int dx = 0; dx < r; dx++) {
      float cx = r - (dx + 0.5f);
      float d = sqrtf(cx * cx + cy * cy);
      int a = (int)((r - d + 0.5f) * 255);
      if (a < 0) a = 0;
      if (a > 255) a = 255;
      uint16_t c = mische(farbe, bg, a);
      gfx->drawPixel(x + dx, yy, c);
      gfx->drawPixel(x + w - 1 - dx, yy, c);
    }
  }
}
void rundRechteck(int x, int y, int w, int h, int r, uint16_t farbe, uint16_t bg) { rundRechteckAb(x, y, w, h, r, farbe, bg, y); }

void kreis(int cx, int cy, float r, uint16_t farbe, uint16_t bg) {
  int R = (int)r + 1;
  for (int y = -R; y <= R; y++)
    for (int x = -R; x <= R; x++) {
      float d = sqrtf((x) * (x) + (y) * (y));
      int a = (int)((r - d + 0.5f) * 255);
      if (a <= 0) continue;
      gfx->drawPixel(cx + x, cy + y, mische(farbe, bg, a > 255 ? 255 : a));
    }
}

// ---------------- Rahmen der Seiten ----------------
const int R_KARTE = 20;   // Rundung der Karten

void zeichnePunkte() {
  int x0 = 160 - (SEITEN - 1) * 7;
  gfx->fillRect(x0 - 8, 225, (SEITEN - 1) * 14 + 16, 14, cBg);
  for (int i = 0; i < SEITEN; i++) kreis(x0 + i * 14, 232, i == seite ? 3.6f : 2.8f, i == seite ? cText : cSpur, cBg);
}

void karteMitTitel(const char *titel) {
  gfx->fillScreen(cBg);
  rundRechteck(10, 10, 300, 212, R_KARTE, cKarte, cBg);
  text(26, 40, F_MITTEL, cText, titel);
}

// Pille: oben auf bgOben, unten auf bgUnten geglaettet (fuer Balken in einer Spur)
void pille(int x, int y, int w, int h, int r, uint16_t farbe, uint16_t bgOben, uint16_t bgUnten) {
  if (w <= 0 || h <= 0) return;
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  for (int yy = y; yy < y + h; yy++) {
    int oben = yy - y, unten = y + h - 1 - yy;
    if (oben >= r && unten >= r) { gfx->drawFastHLine(x, yy, w, farbe); continue; }
    int dy = oben < r ? oben : unten;
    uint16_t bg = oben < r ? bgOben : bgUnten;
    gfx->drawFastHLine(x + r, yy, w - 2 * r, farbe);
    float cy = r - (dy + 0.5f);
    for (int dx = 0; dx < r; dx++) {
      float cx = r - (dx + 0.5f);
      int a = (int)((r - sqrtf(cx * cx + cy * cy) + 0.5f) * 255);
      if (a < 0) a = 0;
      if (a > 255) a = 255;
      uint16_t c = mische(farbe, bg, a);
      gfx->drawPixel(x + dx, yy, c);
      gfx->drawPixel(x + w - 1 - dx, yy, c);
    }
  }
}

// Weiche, dicke Linie (fuer die Pfeile in den Knoepfen)
void linie(float x0, float y0, float x1, float y1, float dicke, uint16_t farbe, uint16_t bg) {
  int xa = (int)fminf(x0, x1) - 3, xb = (int)fmaxf(x0, x1) + 3;
  int ya = (int)fminf(y0, y1) - 3, yb = (int)fmaxf(y0, y1) + 3;
  float vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
  for (int y = ya; y <= yb; y++)
    for (int x = xa; x <= xb; x++) {
      float px = x + 0.5f - x0, py = y + 0.5f - y0;
      float t = l2 > 0 ? (px * vx + py * vy) / l2 : 0;
      if (t < 0) t = 0;
      if (t > 1) t = 1;
      float dx = px - t * vx, dy = py - t * vy;
      float a = dicke / 2 + 0.5f - sqrtf(dx * dx + dy * dy);
      if (a <= 0) continue;
      uint16_t alt = gfx->getPixel(x, y);
      gfx->drawPixel(x, y, mische(farbe, alt, a >= 1 ? 255 : (int)(a * 255)));
    }
}

void pfeilKnopf(int x, int y, int w, int h, bool links) {
  rundRechteck(x, y, w, h, h / 2, cSpur, cKarte);
  float cx = x + w / 2.0f, cy = y + h / 2.0f, s = 6;
  float sp = links ? cx - s / 2 : cx + s / 2, ende = links ? cx + s / 2 : cx - s / 2;
  linie(ende, cy - s, sp, cy, 2.6f, cText, cSpur);
  linie(sp, cy, ende, cy + s, 2.6f, cText, cSpur);
}

// Text kuerzen (mit "…"), damit er in maxB Pixel passt
void kuerze(const AAFont &f, const char *s, int maxB, char *out, size_t n) {
  snprintf(out, n, "%s", s);
  if (textBreite(f, out) <= maxB) return;
  char b[LOG_LEN + 8];
  snprintf(b, sizeof(b), "%s", s);
  int len = strlen(b);
  while (len > 0) {
    len--;
    while (len > 0 && (b[len] & 0xC0) == 0x80) len--;  // nicht mitten in einem Umlaut schneiden
    b[len] = 0;
    snprintf(out, n, "%s…", b);
    if (textBreite(f, out) <= maxB) return;
  }
}
void textGekuerzt(int x, int y, const AAFont &f, uint16_t farbe, const char *s, int maxB, uint16_t bg) {
  char t[LOG_LEN + 8];
  kuerze(f, s, maxB, t, sizeof(t));
  text(x, y, f, farbe, t, bg);
}
void textRechtsGekuerzt(int xr, int y, const AAFont &f, uint16_t farbe, const char *s, int maxB, uint16_t bg) {
  char t[LOG_LEN + 8];
  kuerze(f, s, maxB, t, sizeof(t));
  textRechts(xr, y, f, farbe, t, bg);
}

// ---------------- QR-Code ----------------
int qrX = 0, qrY = 0, qrPunkt = 3;
#ifndef HOST
void qrMalen(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q);
  int rand = 2 * qrPunkt;
  rundRechteck(qrX, qrY, n * qrPunkt + 2 * rand, n * qrPunkt + 2 * rand, 10, cWeiss, cKarte);
  uint16_t schwarz = gfx->color565(0, 0, 0);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(q, x, y)) gfx->fillRect(qrX + rand + x * qrPunkt, qrY + rand + y * qrPunkt, qrPunkt, qrPunkt, schwarz);
}
void zeichneQr(const char *inhalt, int x, int y, int punkt) {
  qrX = x; qrY = y; qrPunkt = punkt;
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = qrMalen;
  cfg.max_qrcode_version = 6;
  esp_qrcode_generate(&cfg, inhalt);
}
#else
void zeichneQr(const char *inhalt, int x, int y, int punkt) {  // Vorschau am PC: Platzhalter
  int n = 29;
  rundRechteck(x, y, n * punkt + 4 * punkt, n * punkt + 4 * punkt, 10, cWeiss, cKarte);
  for (int j = 0; j < n; j++)
    for (int i = 0; i < n; i++)
      if (((i * 7 + j * 13) ^ (i * j)) % 3 == 0 || (i < 7 && j < 7) || (i > n - 8 && j < 7) || (i < 7 && j > n - 8))
        gfx->fillRect(x + 2 * punkt + i * punkt, y + 2 * punkt + j * punkt, punkt, punkt, 0);
}
#endif

// =====================================================================
//  Seite 1: Füllstand
// =====================================================================
const int TANK_X = 26, TANK_Y = 24, TANK_W = 88, TANK_H = 184, TANK_R = 30;   // Tank

void zeichneTank(int p) {
  rundRechteck(TANK_X, TANK_Y, TANK_W, TANK_H, TANK_R, cSpur, cKarte);
  int h = (int)(p * (float)TANK_H / 100.0f + 0.5f);
  if (h < 1) return;
  int oben = TANK_Y + TANK_H - h;
  uint16_t f = farbeFuer(p);
  rundRechteckAb(TANK_X, TANK_Y, TANK_W, TANK_H, TANK_R, f, cKarte, oben);   // Wasser folgt der Tankform
  if (oben > TANK_Y + TANK_R && h > 3) gfx->drawFastHLine(TANK_X + 2, oben, TANK_W - 4, mische(cWeiss, f, 110));  // Wasseroberflaeche
}

void zeichneStatus(int status) {
  gfx->fillRect(152, 190, 148, 28, cKarte);
  uint16_t punkt = cGelb;
  const char *t = "Warte…";
  if (status == 1) { punkt = cGruen; t = "Funk ok"; }
  if (status == 2) { punkt = cRot; t = "Kein Echo"; }
  if (status == 3) { punkt = cRot; t = "Funk weg"; }
  kreis(162, 203, 5.0f, punkt, cKarte);
  text(176, 209, F_KLEIN, cText, t);
}

void zeichneWerte(float cm) {
  int cmI = (int)(cm + 0.5);
  if (cmI == letzterCm) return;
  letzterCm = cmI;
  int p = (int)(prozentVon(cm) + 0.5);
  char z[24];
  zeichneTank(p);

  rundRechteck(140, 10, 170, 124, R_KARTE, cKarte, cBg);
  const char *lab = "Füllstand";
  uint16_t lc = cText2;
  if (p < 15) { lab = "Bald leer"; lc = cRot; }
  else if (p < 30) { lab = "Wird knapp"; lc = cOrange; }
  text(156, 38, F_KLEIN, lc, lab);
  snprintf(z, sizeof(z), "%d", p);
  int x = text(154, 95, F_GROSS, cText, z);
  text(x + 3, 95, F_MITTEL, cText, "%");
  snprintf(z, sizeof(z), "%d Liter", literVon(p));
  text(156, 122, F_MITTEL, farbeFuer(p), z);

  gfx->fillRect(152, 154, 148, 26, cKarte);
  text(156, 173, F_KLEIN, cText2, "Abstand");
  snprintf(z, sizeof(z), "%d cm", cmI);
  textRechts(294, 173, F_KLEIN, cText, z);
}

void zeichneSeiteFuell(int status) {
  gfx->fillScreen(cBg);
  rundRechteck(10, 10, 120, 212, R_KARTE, cKarte, cBg);
  rundRechteck(140, 10, 170, 124, R_KARTE, cKarte, cBg);
  rundRechteck(140, 144, 170, 78, R_KARTE, cKarte, cBg);
  gfx->drawFastHLine(156, 184, 138, cSpur);
  letzterCm = -999;
  if (gutCm >= 0) zeichneWerte(gutCm);
  else {
    rundRechteck(TANK_X, TANK_Y, TANK_W, TANK_H, TANK_R, cSpur, cKarte);
    text(156, 38, F_KLEIN, cText2, "Füllstand");
    text(156, 95, F_GROSS, cText2, "–");
    text(156, 173, F_KLEIN, cText2, "Abstand");
  }
  zeichneStatus(status);
  zeichnePunkte();
}

// =====================================================================
//  Seite 2: Verlauf als weiche Kurve
// =====================================================================
const int KW = 234, KH = 112;          // Größe des Diagramms
const int KX = 58, KY = 54;            // Position auf dem Bildschirm

// Pixel im Diagramm mit dem vorhandenen Hintergrund mischen
inline void kpMisch(int x, int y, uint16_t farbe, int a) {
  if (x < 0 || y < 0 || x >= KW || y >= KH || a <= 0) return;
  int sx = KX + x, sy = KY + y;
  gfx->drawPixel(sx, sy, mische(farbe, gfx->getPixel(sx, sy), a > 255 ? 255 : a));
}

float kurveY(int i) { return (KH - 6) - hist[i] * (KH - 12) / 100.0f; }  // Prozent -> Pixel

float kurveBei(float f, int n) {  // weich (Catmull-Rom) zwischen den Messwerten
  if (f < 0) f = 0;
  int k = (int)f;
  if (k > n - 2) k = n - 2;
  float t = f - k;
  float p0 = kurveY(k > 0 ? k - 1 : k), p1 = kurveY(k), p2 = kurveY(k + 1), p3 = kurveY(k + 2 < n ? k + 2 : k + 1);
  float t2 = t * t, t3 = t2 * t;
  return 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
}

void zeichneVerlauf() {
  karteMitTitel("Verlauf");
  char z[64];
  int n = histAnzahl;
  if (n > 0) {
    int jetzt = hist[n - 1];
    snprintf(z, sizeof(z), "jetzt %d %%", jetzt);
    textRechts(294, 39, F_KLEIN, farbeFuer(jetzt), z);
  }

  // 1. Hintergrund und Hilfslinien (fein gepunktet)
  gfx->fillRect(KX, KY, KW, KH, cKarte);
  const int stufen[3] = { 100, 50, 0 };
  for (int s = 0; s < 3; s++) {
    int y = (int)((KH - 6) - stufen[s] * (KH - 12) / 100.0f + 0.5f);
    for (int x = 0; x < KW; x += 5) { kpMisch(x, y, cSpur, 255); kpMisch(x + 1, y, cSpur, 150); }
  }

  // 2. Tagesgrenzen
  float sx = (KW - 10) / (float)(HIST_MAX - 1);
  int tagAnSlot[HIST_MAX];
  time_t jetztT = time(nullptr);
  for (int s = 0; s < HIST_MAX; s++) {
    long vorher = (long)(HIST_MAX - 1 - s) * (long)(HIST_INTERVALL_MS / 1000);
    if (zeitOk) {
      time_t t = jetztT - vorher;
      struct tm lt;
      localtime_r(&t, &lt);
      tagAnSlot[s] = lt.tm_wday;
    } else tagAnSlot[s] = (HIST_MAX - 1 - s) / 8;
  }
  for (int s = 1; s < HIST_MAX; s++)
    if (tagAnSlot[s] != tagAnSlot[s - 1]) {
      int x = (int)(4 + (s - 0.5f) * sx);
      for (int y = 2; y < KH - 4; y += 4) kpMisch(x, y, cSpur, 180);
    }

  // 3. Fläche unter der Kurve und die Kurve selbst
  uint16_t lf = n ? farbeFuer(hist[n - 1]) : cBlau;
  if (n >= 2) {
    int i0 = HIST_MAX - n;  // erster belegter Platz
    float xa = 4 + i0 * sx, xb = 4 + (HIST_MAX - 1) * sx;
    for (int px = (int)xa; px <= (int)xb; px++) {
      float f = (px - 4) / sx - i0;
      float y = kurveBei(f, n);
      if (y < 2) y = 2;
      if (y > KH - 6) y = KH - 6;
      for (int py = (int)y + 1; py < KH - 5; py++) {   // Fläche: oben kräftiger, unten blasser
        float tief = (py - y) / (float)(KH - 6 - y + 1);
        kpMisch(px, py, lf, (int)(90 - 80 * tief));
      }
      float steig = kurveBei(f + 1.0f / sx, n) - y;   // Steigung für gleichmäßig dicke Linie
      float korr = 1.0f / sqrtf(1 + steig * steig);
      for (int py = (int)y - 5; py <= (int)y + 5; py++) {
        float d = fabsf(py + 0.5f - y) * korr;
        float a = 1.5f + 0.5f - d;  // Linie ca. 3 px dick
        if (a > 0) kpMisch(px, py, lf, (int)(a > 1 ? 255 : a * 255));
      }
    }
  }
  // 4. Punkt am neuesten Wert
  if (n >= 1) {
    float cx = 4 + (HIST_MAX - 1) * sx, cy = kurveY(n - 1);
    for (int y = -8; y <= 8; y++)
      for (int x = -8; x <= 8; x++) {
        float d = sqrtf(x * x + y * y);
        kpMisch((int)cx + x, (int)cy + y, cKarte, (int)((7.0f - d) * 255));
        kpMisch((int)cx + x, (int)cy + y, lf, (int)((4.6f - d) * 255));
      }
  }

  // 5. Beschriftung
  for (int s = 0; s < 3; s++) {
    int y = KY + (int)((KH - 6) - stufen[s] * (KH - 12) / 100.0f + 0.5f);
    snprintf(z, sizeof(z), "%d", stufen[s]);
    textRechts(KX - 8, y + 6, F_KLEIN, cText2, z);
  }
  int segStart = 0;
  for (int s = 1; s <= HIST_MAX; s++) {
    if (s == HIST_MAX || tagAnSlot[s] != tagAnSlot[s - 1]) {
      int xa = KX + (int)(4 + (segStart - 0.5f) * sx), xb = KX + (int)(4 + (s - 0.5f) * sx);
      const char *lab;
      char tmp[8];
      if (zeitOk) lab = (s == HIST_MAX) ? "heute" : WT[tagAnSlot[s - 1]];
      else {
        int d = tagAnSlot[s - 1];
        if (d == 0) lab = "heute"; else { snprintf(tmp, sizeof(tmp), "-%d T", d); lab = tmp; }
      }
      int xm = (xa + xb) / 2, b = textBreite(F_KLEIN, lab);
      if (xm + b / 2 > 294) xm = 294 - b / 2;
      if (xb - xa > b + 2) textMitte(xm, KY + KH + 18, F_KLEIN, cText2, lab);
      segStart = s;
    }
  }

  if (n == 0) {
    textMitte(KX + KW / 2, KY + KH / 2, F_KLEIN, cText2, "Noch keine Werte");
  } else {
    int minP = 101, maxP = -1;
    for (int i = 0; i < n; i++) { if (hist[i] < minP) minP = hist[i]; if (hist[i] > maxP) maxP = hist[i]; }
    int diff = literVon(hist[n - 1]) - literVon(hist[0]);
    snprintf(z, sizeof(z), "Min %d %%  ·  Max %d %%  ·  %+d L", minP, maxP, diff);
    textMitte(160, 208, F_KLEIN, cText2, z);
  }
  zeichnePunkte();
}

// Wie viel von einem Pixel in einem abgerundeten Rechteck liegt (0..1)
float abdeckung(float px, float py, float x, float y, float w, float h, float r) {
  float qx = fabsf(px - (x + w / 2)) - (w / 2 - r), qy = fabsf(py - (y + h / 2)) - (h / 2 - r);
  float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0;
  float d = sqrtf(ax * ax + ay * ay) + fminf(fmaxf(qx, qy), 0) - r;
  return fminf(fmaxf(0.5f - d, 0), 1);
}

// Blaue Fuellung in einer runden Spur: unten folgt sie der Spur, oben ist sie selbst rund
void balkenFuellung(int x, int y, int w, int h, int hf, uint16_t farbe) {
  int y0 = y + h - hf;
  float rf = hf < w ? hf / 2.0f : w / 2.0f;
  for (int yy = y0; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++) {
      float at = abdeckung(xx + 0.5f, yy + 0.5f, x, y, w, h, w / 2.0f);
      if (at <= 0) continue;
      float af = fminf(at, abdeckung(xx + 0.5f, yy + 0.5f, x, y0, w, hf, rf));
      if (af <= 0) continue;
      uint16_t spur = mische(cSpur, cKarte, (int)(at * 255));
      gfx->drawPixel(xx, yy, mische(farbe, spur, (int)(af * 255)));
    }
}

// =====================================================================
//  Seite 3: Wetter
// =====================================================================
void zeichneWetter() {
  karteMitTitel("Wetter");
  char z[48];
  if (ortOk) textRechtsGekuerzt(294, 39, F_KLEIN, cText2, ortName, 150, cKarte);
  if (!wetterOk) {
    const char *t1 = "Lade Wetter…", *t2 = "";
    if (portalAktiv || !wlanName[0]) { t1 = "Erst WLAN einrichten"; t2 = "(Seite Einstellungen)"; }
    else if (!wlanVerbunden) { t1 = "Kein WLAN"; t2 = "versuche es weiter…"; }
    else if (!ortOk) { t1 = "Ort nicht gefunden"; t2 = "bitte Ort prüfen"; }
    text(26, 100, F_MITTEL, cText, t1);
    text(26, 126, F_KLEIN, cText2, t2);
    zeichnePunkte();
    return;
  }
  float summe = 0, maxR = 4;
  for (int i = 0; i < 7; i++) { summe += wRegen[i]; if (wRegen[i] > maxR) maxR = wRegen[i]; }

  snprintf(z, sizeof(z), "%.0f°", wTemp);
  if (!strcmp(z, "-0°")) strcpy(z, "0°");
  int tx = text(22, 110, F_GROSS, cText, z);
  int x2 = tx + 16 > 136 ? tx + 16 : 136;
  textGekuerzt(x2, 78, F_MITTEL, cText, wetterText(wCode), 294 - x2, cKarte);
  snprintf(z, sizeof(z), "Heute %.0f° bis %.0f°", wMin[0], wMax[0]);
  textGekuerzt(x2, 100, F_KLEIN, cText2, z, 294 - x2, cKarte);
  snprintf(z, sizeof(z), "%.0f mm in 7 Tagen", summe);
  textGekuerzt(x2, 121, F_KLEIN, cBlau, z, 294 - x2, cKarte);

  const int gy = 134, gh = 38, bw = 20;
  for (int i = 0; i < 7; i++) {
    int cx = 43 + i * 39, x = cx - bw / 2;
    rundRechteck(x, gy, bw, gh, bw / 2, cSpur, cKarte);
    int h = (int)(wRegen[i] / maxR * gh + 0.5f);
    if (wRegen[i] > 0.05f && h < 5) h = 5;
    if (h > 0) balkenFuellung(x, gy, bw, gh, h, cBlau);
    snprintf(z, sizeof(z), wRegen[i] < 9.5f ? "%.1f" : "%.0f", wRegen[i]);
    for (char *c = z; *c; c++) if (*c == '.') *c = ',';   // deutsches Komma
    textMitte(cx, gy + gh + 18, F_KLEIN, cText, z);
    textMitte(cx, gy + gh + 38, F_KLEIN, cText2, wTag[i]);
  }
  zeichnePunkte();
}

// =====================================================================
//  Seite 4: Regen-Zufluss (Wie viel Wasser kommt vom Dach in den Tank?)
// =====================================================================
int literVomRegen(float mm) { return (int)(mm * DACH_M2 * DACH_FAKTOR + 0.5f); }

void zeichneZufluss() {
  karteMitTitel("Zufluss");
  char z[48];
  textRechts(294, 39, F_KLEIN, cText2, "Dach 180 m²");
  if (!wetterOk) {
    text(26, 100, F_MITTEL, cText, "Noch kein Wetter");
    text(26, 126, F_KLEIN, cText2, "Braucht WLAN und Ort");
    zeichnePunkte();
    return;
  }
  int summe = 0;
  for (int i = 0; i < 7; i++) summe += literVomRegen(wRegen[i]);
  text(26, 68, F_KLEIN, cText2, "Erwartet in 7 Tagen");
  snprintf(z, sizeof(z), "+%d", summe);
  int x = text(22, 116, F_GROSS, cBlau, z);
  text(x + 4, 116, F_MITTEL, cBlau, "L");

  // Rechts: wird der Tank voll – und wann?
  if (gutCm >= 0) {
    int liter = literVon((int)(prozentVon(gutCm) + 0.5));
    int frei = (int)TANK_LITER - liter;
    int stand = liter, vollTag = -1;
    for (int i = 0; i < 7 && vollTag < 0; i++) { stand += literVomRegen(wRegen[i]); if (stand >= TANK_LITER) vollTag = i; }
    if (vollTag >= 0) {
      textRechts(294, 90, F_KLEIN, cText2, "Tank voll");
      snprintf(z, sizeof(z), vollTag == 0 ? "heute" : "ab %s", wTag[vollTag]);
      textRechts(294, 116, F_MITTEL, cGruen, z);
    } else {
      textRechts(294, 90, F_KLEIN, cText2, "danach");
      snprintf(z, sizeof(z), "%d %%", (int)(stand * 100 / TANK_LITER + 0.5f));
      textRechts(294, 116, F_MITTEL, farbeFuer(stand * 100 / TANK_LITER), z);
    }
    gfx->drawFastHLine(26, 130, 268, cSpur);
    text(26, 156, F_KLEIN, cText2, "Platz im Tank");
    snprintf(z, sizeof(z), "%d L", frei < 0 ? 0 : frei);
    textRechts(294, 157, F_MITTEL, cText, z);
    int ueber = liter + summe - (int)TANK_LITER;
    if (ueber > 0) {
      text(26, 182, F_KLEIN, cText2, "Läuft über, ca.");
      snprintf(z, sizeof(z), "%d L", ueber);
    } else {
      text(26, 182, F_KLEIN, cText2, "Heute + morgen");
      snprintf(z, sizeof(z), "+%d L", literVomRegen(wRegen[0]) + literVomRegen(wRegen[1]));
    }
    textRechts(294, 183, F_MITTEL, cText, z);
  } else {
    gfx->drawFastHLine(26, 130, 268, cSpur);
    text(26, 156, F_KLEIN, cText2, "Füllstand fehlt noch");
  }
  snprintf(z, sizeof(z), "1 mm Regen  =  ca. %d L", literVomRegen(1));
  textMitte(160, 210, F_KLEIN, cText2, z);
  zeichnePunkte();
}

// =====================================================================
//  Seite 5: Statistik
// =====================================================================
void vergleichsZeile(const char *titel, int alt, int jetzt, int y) {
  char z[32];
  text(26, y, F_KLEIN, cText2, titel);
  if (alt < 0) { textRechts(294, y, F_KLEIN, cText2, "kein Wert"); return; }
  snprintf(z, sizeof(z), "%d %%", alt);
  text(150, y, F_KLEIN, cText, z);
  if (jetzt >= 0) {
    int d = literVon(jetzt) - literVon(alt);
    snprintf(z, sizeof(z), "%+d L", d);
    textRechts(294, y + 1, F_MITTEL, d >= 0 ? cGruen : cOrange, z);
  }
}

void zeichneStatistik() {
  karteMitTitel("Statistik");
  char z[64];
  int jetzt = gutCm >= 0 ? (int)(prozentVon(gutCm) + 0.5) : -1;
  text(26, 72, F_KLEIN, cText2, "Jetzt");
  if (jetzt >= 0) {
    snprintf(z, sizeof(z), "%d %%  ·  %d L", jetzt, literVon(jetzt));
    textRechts(294, 73, F_MITTEL, cText, z);
  } else textRechts(294, 72, F_KLEIN, cText2, "noch kein Wert");
  gfx->drawFastHLine(26, 86, 268, cSpur);

  if (!zeitOk) {
    text(26, 116, F_KLEIN, cText2, "Für Datum und Vergleich");
    text(26, 138, F_KLEIN, cText2, "braucht das Display WLAN.");
    zeichnePunkte();
    return;
  }
  long heute = heuteTag();
  vergleichsZeile("Gestern", wertAmTag(heute - 1), jetzt, 112);
  vergleichsZeile("Vor 7 Tagen", wertAmTag(heute - 7), jetzt, 138);
  gfx->drawFastHLine(26, 150, 268, cSpur);

  pfeilKnopf(24, 158, 50, 34, true);
  pfeilKnopf(246, 158, 50, 34, false);
  datumText(heute - wahlTage, z, sizeof(z));
  textMitte(160, 181, F_KLEIN, cText, z);

  int alt = wertAmTag(heute - wahlTage);
  if (alt < 0) snprintf(z, sizeof(z), "vor %d Tagen: kein Wert", wahlTage);
  else snprintf(z, sizeof(z), "Damals %d %%  ·  Änderung %+d L", alt, jetzt >= 0 ? literVon(jetzt) - literVon(alt) : 0);
  textMitte(160, 211, F_KLEIN, alt < 0 ? cText2 : cText, z);
  zeichnePunkte();
}

// =====================================================================
//  Seite 6: Einstellungen / Einrichten
// =====================================================================
void zeichneInfo() {
  char z[96];
  if (portalAktiv) {
    karteMitTitel("WLAN einrichten");
    snprintf(z, sizeof(z), "WIFI:T:WPA;S:%s;P:%s;;", SETUP_WLAN, setupPass);
    zeichneQr(z, 18, 52, 4);
    const int x = 160, mb = 296 - x;
    if (verbindeZustand == 1) {
      text(x, 76, F_KLEIN, cText2, "Verbinde mit");
      textGekuerzt(x, 102, F_MITTEL, cText, wlanName, mb, cKarte);
      text(x, 128, F_KLEIN, cText2, "kurz warten…");
    } else if (verbindeZustand == 2) {
      text(x, 76, F_MITTEL, cRot, "Hat nicht");
      text(x, 100, F_MITTEL, cRot, "geklappt");
      // Fehlertext: Zeilen sind mit | getrennt
      char zeile[40];
      const char *p = verbindeText;
      int y = 126;
      while (*p && y <= 182) {
        const char *e = strchr(p, '|');
        int len = e ? (int)(e - p) : (int)strlen(p);
        snprintf(zeile, sizeof(zeile), "%.*s", len, p);
        textGekuerzt(x, y, F_KLEIN, cText, zeile, mb, cKarte);
        y += 20;
        p += len + (e ? 1 : 0);
      }
    } else if (verbindeZustand == 3) {
      text(x, 86, F_MITTEL, cGruen, "Verbunden!");
      textGekuerzt(x, 112, F_KLEIN, cText, wlanName, mb, cKarte);
      text(x, 138, F_KLEIN, cText2, "Startet gleich");
    } else {
      text(x, 72, F_KLEIN, cText, "1. QR-Code");
      text(x + 18, 92, F_KLEIN, cText2, "scannen");
      text(x, 120, F_KLEIN, cText, "2. Seite öffnet");
      text(x + 18, 140, F_KLEIN, cText2, "sich");
      text(x, 168, F_KLEIN, cText, "3. WLAN + Ort");
      text(x + 18, 188, F_KLEIN, cText2, "eintragen");
    }
    snprintf(z, sizeof(z), "Passwort:  %s", setupPass);
    textMitte(160, 211, F_KLEIN, cText2, z);
  } else {
    karteMitTitel("Einstellungen");
    snprintf(z, sizeof(z), "v%d · %s", FW_VERSION, updateText);
    textRechtsGekuerzt(294, 39, F_KLEIN, cText2, z, 110, cKarte);
    // WLAN und Ort
    snprintf(z, sizeof(z), "WLAN  %s", wlanName[0] ? wlanName : "–");
    textGekuerzt(26, 68, F_KLEIN, cText, z, 268, cKarte);
    if (wlanVerbunden) snprintf(z, sizeof(z), "verbunden  ·  %s", ipText);
    else snprintf(z, sizeof(z), "nicht verbunden");
    textGekuerzt(26, 90, F_KLEIN, wlanVerbunden ? cGruen : cOrange, z, 268, cKarte);
    const char *m = modus == 0 ? "Auto" : (modus == 1 ? "Hell" : "Dunkel");
    snprintf(z, sizeof(z), "Ort  %s  ·  Anzeige %s", ortName[0] ? ortName : "–", m);
    textGekuerzt(26, 112, F_KLEIN, cText2, z, 268, cKarte);
    // Knopf
    // Drei Knoepfe. WLAN und Loeschen muss man zur Sicherheit zweimal tippen.
    uint16_t k1 = infoBestaetigen == 1 ? cOrange : cSpur, k3 = infoBestaetigen == 2 ? cRot : cSpur;
    rundRechteck(24, 122, 84, 34, 17, k1, cKarte);
    textMitte(66, 145, F_KLEIN, infoBestaetigen == 1 ? cWeiss : cText, infoBestaetigen == 1 ? "Nochmal" : "WLAN", k1);
    rundRechteck(118, 122, 84, 34, 17, cSpur, cKarte);
    textMitte(160, 145, F_KLEIN, cText, "Export", cSpur);
    rundRechteck(212, 122, 84, 34, 17, k3, cKarte);
    textMitte(254, 145, F_KLEIN, infoBestaetigen == 2 ? cWeiss : cText, infoBestaetigen == 2 ? "Nochmal" : "Löschen", k3);
    // Protokoll-Kachel: das letzte Ereignis
    rundRechteck(24, 164, 272, 50, 14, cSpur, cKarte);
    text(38, 182, F_KLEIN, cText2, "Protokoll", cSpur);
    textRechts(282, 182, F_KLEIN, cText2, "antippen", cSpur);
    if (logAnzahl > 0) {
      const char *l = logZeile(logAnzahl - 1);
      textGekuerzt(38, 204, F_KLEIN, istFehlerZeile(l) ? cOrange : cText, l, 244, cSpur);
    }
  }
  zeichnePunkte();
}

bool istFehlerZeile(const char *l) {
  return strstr(l, "Fehler") || strstr(l, "fehlgeschlagen") || strstr(l, "falsch") || strstr(l, "nicht");
}

// Export: QR-Code fuehrt zur CSV-Datei auf dem Display
void zeichneExport() {
  karteMitTitel("Export");
  textRechts(294, 39, F_KLEIN, cText2, "Tippen = zurück");
  if (!wlanVerbunden) {
    text(26, 100, F_MITTEL, cText, "Erst WLAN verbinden");
    text(26, 126, F_KLEIN, cText2, "Das Handy lädt die Datei übers WLAN.");
    return;
  }
  char z[64];
  snprintf(z, sizeof(z), "http://%s/export.csv", ipText);
  zeichneQr(z, 18, 52, 4);
  const int x = 160;
  text(x, 72, F_KLEIN, cText, "Mit dem Handy");
  text(x, 92, F_KLEIN, cText, "scannen");
  text(x, 120, F_KLEIN, cText2, "Lädt Verlauf");
  text(x, 140, F_KLEIN, cText2, "und Tageswerte");
  text(x, 160, F_KLEIN, cText2, "als Tabelle");
  text(x, 188, F_KLEIN, cText2, "(gleiches WLAN)");
  textMitte(160, 211, F_KLEIN, cText2, "tankanzeige.local/export.csv");
}

// Ganze Liste (nach Antippen der Protokoll-Kachel)
void zeichneProtokollVoll() {
  karteMitTitel("Protokoll");
  textRechts(294, 39, F_KLEIN, cText2, "Tippen = zurück");
  if (logAnzahl == 0) { text(26, 72, F_KLEIN, cText2, "Noch nichts passiert"); return; }
  int y = 70;
  for (int i = logAnzahl - 1; i >= 0 && y <= 210; i--, y += 23) {
    const char *l = logZeile(i);
    textGekuerzt(26, y, F_KLEIN, istFehlerZeile(l) ? cOrange : (i == logAnzahl - 1 ? cText : cText2), l, 268, cKarte);
  }
}

void zeichneMeldung() {
  gfx->fillScreen(cBg);
  rundRechteck(10, 66, 300, 108, R_KARTE, cKarte, cBg);
  textGekuerzt(26, 108, F_MITTEL, cText, meldung1, 268, cKarte);
  textGekuerzt(26, 140, F_KLEIN, cText2, meldung2, 268, cKarte);
}

void seiteZeichnen(int status) {
  if (meldung1[0]) { zeichneMeldung(); return; }
  if (seite == S_INFO && protokollVoll && !portalAktiv) { zeichneProtokollVoll(); zeichnePunkte(); return; }
  if (seite == S_INFO && exportZeigen && !portalAktiv) { zeichneExport(); zeichnePunkte(); return; }
  if (seite == S_FUELL) zeichneSeiteFuell(status);
  else if (seite == S_VERLAUF) zeichneVerlauf();
  else if (seite == S_STATISTIK) zeichneStatistik();
  else if (seite == S_WETTER) zeichneWetter();
  else if (seite == S_ZUFLUSS) zeichneZufluss();
  else zeichneInfo();
}
