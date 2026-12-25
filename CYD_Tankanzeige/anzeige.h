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
const int SEITEN = 5;
enum { S_FUELL = 0, S_VERLAUF, S_STATISTIK, S_WETTER, S_INFO };  // S_INFO = Einstellungen

const float ABSTAND_LEER_CM = 100.0;
const float ABSTAND_VOLL_CM = 25.0;
const float TANK_LITER = 1000.0;

uint16_t cBg, cKarte, cText, cText2, cSpur, cBlau, cOrange, cRot, cGruen, cGelb, cWeiss;
bool dunkel = true;
int modus = 0;  // 0 Auto, 1 Hell, 2 Dunkel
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
bool infoBestaetigen = false;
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
void zeichnePunkte() {
  int x0 = 160 - (SEITEN - 1) * 6;
  gfx->fillRect(x0 - 8, 226, (SEITEN - 1) * 12 + 16, 12, cBg);
  for (int i = 0; i < SEITEN; i++) kreis(x0 + i * 12, 232, 3.2f, i == seite ? cText : cSpur, cBg);
}

void karteMitTitel(const char *titel) {
  gfx->fillScreen(cBg);
  rundRechteck(10, 10, 300, 212, 18, cKarte, cBg);
  text(24, 38, F_MITTEL, cText, titel);
}

// ---------------- QR-Code ----------------
int qrX = 0, qrY = 0, qrPunkt = 3;
#ifndef HOST
void qrMalen(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q);
  int rand = 2 * qrPunkt;
  rundRechteck(qrX, qrY, n * qrPunkt + 2 * rand, n * qrPunkt + 2 * rand, 6, cWeiss, cKarte);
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
  int n = strlen(inhalt) > 32 ? 29 : 25;
  rundRechteck(x, y, n * punkt + 4 * punkt, n * punkt + 4 * punkt, 6, cWeiss, cKarte);
  for (int j = 0; j < n; j++)
    for (int i = 0; i < n; i++)
      if (((i * 7 + j * 13) ^ (i * j)) % 3 == 0 || (i < 7 && j < 7) || (i > n - 8 && j < 7) || (i < 7 && j > n - 8))
        gfx->fillRect(x + 2 * punkt + i * punkt, y + 2 * punkt + j * punkt, punkt, punkt, 0);
}
#endif

// =====================================================================
//  Seite 1: Füllstand
// =====================================================================
void zeichneTank(int p) {
  rundRechteck(28, 24, 84, 184, 22, cSpur, cKarte);
  int h = (int)(p * 184.0f / 100.0f + 0.5f);
  if (h < 1) return;
  int oben = 24 + 184 - h;
  uint16_t f = farbeFuer(p);
  rundRechteckAb(28, 24, 84, 184, 22, f, cKarte, oben);   // Wasser folgt der Tankform
  if (oben > 24 + 22 && h > 3) gfx->drawFastHLine(30, oben, 80, mische(cWeiss, f, 110));  // Wasseroberflaeche
}

void zeichneStatus(int status) {
  gfx->fillRect(150, 190, 150, 26, cKarte);
  uint16_t punkt = cGelb;
  const char *t = "Warte auf Sensor…";
  if (status == 1) { punkt = cGruen; t = "Funk ok"; }
  if (status == 2) { punkt = cRot; t = "Sensor: kein Echo"; }
  if (status == 3) { punkt = cRot; t = "Funk weg"; }
  kreis(160, 204, 4.5f, punkt, cKarte);
  text(172, 209, F_KLEIN, cText, t);
}

void zeichneWerte(float cm) {
  int cmI = (int)(cm + 0.5);
  if (cmI == letzterCm) return;
  letzterCm = cmI;
  int p = (int)(prozentVon(cm) + 0.5);
  char z[24];
  zeichneTank(p);

  rundRechteck(140, 10, 170, 124, 18, cKarte, cBg);
  const char *lab = "Füllstand";
  uint16_t lc = cText2;
  if (p < 15) { lab = "Bald leer"; lc = cRot; }
  else if (p < 30) { lab = "Wird knapp"; lc = cOrange; }
  text(154, 34, F_KLEIN, lc, lab);
  snprintf(z, sizeof(z), "%d", p);
  int x = text(152, 88, F_GROSS, cText, z);
  text(x + 2, 88, F_MITTEL, cText, "%");
  snprintf(z, sizeof(z), "%d Liter", literVon(p));
  text(154, 118, F_MITTEL, farbeFuer(p), z);

  gfx->fillRect(150, 152, 150, 24, cKarte);
  text(154, 170, F_KLEIN, cText2, "Abstand");
  snprintf(z, sizeof(z), "%d cm", cmI);
  textRechts(296, 170, F_KLEIN, cText, z);
}

void zeichneSeiteFuell(int status) {
  gfx->fillScreen(cBg);
  rundRechteck(10, 10, 120, 212, 18, cKarte, cBg);
  rundRechteck(140, 10, 170, 124, 18, cKarte, cBg);
  rundRechteck(140, 144, 170, 78, 18, cKarte, cBg);
  gfx->drawFastHLine(154, 182, 142, cSpur);
  letzterCm = -999;
  if (gutCm >= 0) zeichneWerte(gutCm);
  else {
    rundRechteck(28, 24, 84, 184, 22, cSpur, cKarte);
    text(154, 34, F_KLEIN, cText2, "Füllstand");
    text(154, 88, F_GROSS, cText2, "–");
    text(154, 170, F_KLEIN, cText2, "Abstand");
  }
  zeichneStatus(status);
  zeichnePunkte();
}

// =====================================================================
//  Seite 2: Verlauf als weiche Kurve
// =====================================================================
const int KW = 236, KH = 116;          // Größe des Diagramms
const int KX = 56, KY = 54;            // Position auf dem Bildschirm

// Pixel im Diagramm mit dem vorhandenen Hintergrund mischen
inline void kpMisch(int x, int y, uint16_t farbe, int a) {
  if (x < 0 || y < 0 || x >= KW || y >= KH || a <= 0) return;
  int sx = KX + x, sy = KY + y;
  gfx->drawPixel(sx, sy, mische(farbe, gfx->getPixel(sx, sy), a > 255 ? 255 : a));
}

float kurveY(int i) { return (KH - 6) - hist[i] * (KH - 12) / 100.0f; }  // Prozent -> Pixel

void zeichneVerlauf() {
  karteMitTitel("Verlauf");
  char z[64];
  int n = histAnzahl;
  if (n > 0) {
    int jetzt = hist[n - 1];
    snprintf(z, sizeof(z), "jetzt %d %%", jetzt);
    textRechts(296, 36, F_KLEIN, farbeFuer(jetzt), z);
  }

  // 1. Hintergrund und Hilfslinien
  gfx->fillRect(KX, KY, KW, KH, cKarte);
  const int stufen[3] = { 100, 50, 0 };
  for (int s = 0; s < 3; s++) {
    int y = (int)((KH - 6) - stufen[s] * (KH - 12) / 100.0f + 0.5f);
    for (int x = 0; x < KW; x += 4) { kpMisch(x, y, cSpur, 255); kpMisch(x + 1, y, cSpur, 255); }
  }

  // 2. Tagesgrenzen (fein gepunktet)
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
      for (int y = 2; y < KH - 4; y += 3) kpMisch(x, y, cSpur, 200);
    }

  // 3. Fläche unter der Kurve und die Kurve selbst
  uint16_t lf = n ? farbeFuer(hist[n - 1]) : cBlau;
  if (n >= 2) {
    int i0 = HIST_MAX - n;  // erster belegter Platz
    float xa = 4 + i0 * sx, xb = 4 + (HIST_MAX - 1) * sx;
    for (int px = (int)xa; px <= (int)xb; px++) {
      // Position zwischen zwei Messwerten, weich (Catmull-Rom) verbunden
      float f = (px - 4) / sx - i0;
      if (f < 0) f = 0;
      int k = (int)f;
      if (k > n - 2) k = n - 2;
      float t = f - k;
      float p0 = kurveY(k > 0 ? k - 1 : k), p1 = kurveY(k), p2 = kurveY(k + 1), p3 = kurveY(k + 2 < n ? k + 2 : k + 1);
      float t2 = t * t, t3 = t2 * t;
      float y = 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
      if (y < 2) y = 2;
      if (y > KH - 6) y = KH - 6;
      // Fläche mit Verlauf: oben kräftiger, unten blasser
      for (int py = (int)y + 1; py < KH - 5; py++) {
        float tief = (py - y) / (float)(KH - 6 - y + 1);
        kpMisch(px, py, lf, (int)(95 - 80 * tief));
      }
      // Steigung für gleichmäßig dicke Linie
      float yN = y;
      {
        float f2 = f + 0.25f / sx * 4;
        int k2 = (int)f2;
        if (k2 > n - 2) k2 = n - 2;
        float tt = f2 - k2;
        float q0 = kurveY(k2 > 0 ? k2 - 1 : k2), q1 = kurveY(k2), q2 = kurveY(k2 + 1), q3 = kurveY(k2 + 2 < n ? k2 + 2 : k2 + 1);
        yN = 0.5f * ((2 * q1) + (-q0 + q2) * tt + (2 * q0 - 5 * q1 + 4 * q2 - q3) * tt * tt + (-q0 + 3 * q1 - 3 * q2 + q3) * tt * tt * tt);
      }
      float steig = (yN - y);
      float korr = 1.0f / sqrtf(1 + steig * steig);
      for (int py = (int)y - 4; py <= (int)y + 4; py++) {
        float d = fabsf(py + 0.5f - y) * korr;
        float a = 1.35f + 0.5f - d;  // Linie ca. 2,7 px dick
        if (a > 0) kpMisch(px, py, lf, (int)(a > 1 ? 255 : a * 255));
      }
    }
  }
  // 4. Punkt am neuesten Wert
  if (n >= 1) {
    float cx = 4 + (HIST_MAX - 1) * sx, cy = kurveY(n - 1);
    for (int y = -7; y <= 7; y++)
      for (int x = -7; x <= 7; x++) {
        float d = sqrtf(x * x + y * y);
        kpMisch((int)cx + x, (int)cy + y, cKarte, (int)((6.2f - d) * 255));
        kpMisch((int)cx + x, (int)cy + y, lf, (int)((4.2f - d) * 255));
      }
  }

  // 5. Beschriftung
  for (int s = 0; s < 3; s++) {
    int y = KY + (int)((KH - 6) - stufen[s] * (KH - 12) / 100.0f + 0.5f);
    snprintf(z, sizeof(z), "%d", stufen[s]);
    textRechts(KX - 8, y + 5, F_KLEIN, cText2, z);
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
      if (xb - xa > textBreite(F_KLEIN, lab) + 2) textMitte((xa + xb) / 2, KY + KH + 16, F_KLEIN, cText2, lab);
      segStart = s;
    }
  }

  if (n == 0) {
    textMitte(KX + KW / 2, KY + KH / 2, F_KLEIN, cText2, "Noch keine Werte gesammelt");
  } else {
    int minP = 101, maxP = -1;
    for (int i = 0; i < n; i++) { if (hist[i] < minP) minP = hist[i]; if (hist[i] > maxP) maxP = hist[i]; }
    int diff = literVon(hist[n - 1]) - literVon(hist[0]);
    snprintf(z, sizeof(z), "Min %d %%  ·  Max %d %%  ·  %+d L", minP, maxP, diff);
    textMitte(160, 212, F_KLEIN, cText2, z);
  }
  zeichnePunkte();
}

// =====================================================================
//  Seite 3: Statistik
// =====================================================================
void vergleichsZeile(const char *titel, int alt, int jetzt, int y) {
  char z[32];
  text(24, y, F_KLEIN, cText2, titel);
  if (alt < 0) { textRechts(296, y, F_KLEIN, cText2, "kein Wert"); return; }
  snprintf(z, sizeof(z), "%d %%", alt);
  text(150, y, F_KLEIN, cText, z);
  if (jetzt >= 0) {
    int d = literVon(jetzt) - literVon(alt);
    snprintf(z, sizeof(z), "%+d L", d);
    textRechts(296, y, F_MITTEL, d >= 0 ? cGruen : cOrange, z);
  }
}

void zeichneStatistik() {
  karteMitTitel("Statistik");
  char z[64];
  int jetzt = gutCm >= 0 ? (int)(prozentVon(gutCm) + 0.5) : -1;
  text(24, 66, F_KLEIN, cText2, "Jetzt");
  if (jetzt >= 0) {
    snprintf(z, sizeof(z), "%d %%  ·  %d L", jetzt, literVon(jetzt));
    textRechts(296, 67, F_MITTEL, cText, z);
  } else textRechts(296, 66, F_KLEIN, cText2, "noch kein Messwert");
  gfx->drawFastHLine(24, 80, 272, cSpur);

  if (!zeitOk) {
    text(24, 110, F_KLEIN, cText2, "Für Datum und Vergleich braucht");
    text(24, 132, F_KLEIN, cText2, "das Display einmal WLAN.");
    zeichnePunkte();
    return;
  }
  long heute = heuteTag();
  vergleichsZeile("Gestern", wertAmTag(heute - 1), jetzt, 106);
  vergleichsZeile("Vor 7 Tagen", wertAmTag(heute - 7), jetzt, 132);
  gfx->drawFastHLine(24, 144, 272, cSpur);

  rundRechteck(24, 152, 42, 34, 10, cSpur, cKarte);
  textMitte(45, 176, F_MITTEL, cText, "<", cSpur);
  rundRechteck(254, 152, 42, 34, 10, cSpur, cKarte);
  textMitte(275, 176, F_MITTEL, cText, ">", cSpur);
  datumText(heute - wahlTage, z, sizeof(z));
  textMitte(160, 175, F_KLEIN, cText, z);

  int alt = wertAmTag(heute - wahlTage);
  if (alt < 0) snprintf(z, sizeof(z), "vor %d Tagen: noch kein Wert", wahlTage);
  else snprintf(z, sizeof(z), "Damals %d %%  ·  Änderung %+d L", alt, jetzt >= 0 ? literVon(jetzt) - literVon(alt) : 0);
  textMitte(160, 210, F_KLEIN, alt < 0 ? cText2 : cText, z);
  zeichnePunkte();
}

// =====================================================================
//  Seite 4: Wetter
// =====================================================================
void zeichneWetter() {
  karteMitTitel("Wetter");
  char z[48];
  if (ortOk) text(24, 58, F_KLEIN, cText2, ortName);
  if (!wetterOk) {
    const char *t = "Lade Wetter…";
    if (portalAktiv || !wlanName[0]) t = "Erst WLAN einrichten (Seite Info)";
    else if (!wlanVerbunden) t = "Kein WLAN, versuche weiter…";
    else if (!ortOk) t = "Ort nicht gefunden, bitte prüfen";
    text(24, 100, F_KLEIN, cText2, t);
    zeichnePunkte();
    return;
  }
  float summe = 0, maxR = 4;
  for (int i = 0; i < 7; i++) { summe += wRegen[i]; if (wRegen[i] > maxR) maxR = wRegen[i]; }
  snprintf(z, sizeof(z), "Regen 7 Tage: %.0f mm", summe);
  textRechts(296, 36, F_KLEIN, cBlau, z);

  snprintf(z, sizeof(z), "%.0f°", wTemp);
  text(22, 116, F_GROSS, cText, z);
  text(128, 94, F_MITTEL, cText, wetterText(wCode));
  snprintf(z, sizeof(z), "Heute %.0f° bis %.0f°", wMin[0], wMax[0]);
  text(128, 116, F_KLEIN, cText2, z);

  const int gy = 130, gh = 54;
  for (int i = 0; i < 7; i++) {
    int x = 30 + i * 39;
    rundRechteck(x, gy, 24, gh, 8, cSpur, cKarte);
    int h = (int)(wRegen[i] / maxR * gh + 0.5f);
    if (wRegen[i] > 0.05f && h < 6) h = 6;
    if (h > 0) rundRechteck(x, gy + gh - h, 24, h, h < 16 ? h / 2 : 8, cBlau, cSpur);
    snprintf(z, sizeof(z), wRegen[i] < 9.5f ? "%.1f" : "%.0f", wRegen[i]);
    textMitte(x + 12, gy + gh + 16, F_KLEIN, cText, z);
    textMitte(x + 12, gy + gh + 34, F_KLEIN, cText2, wTag[i]);
  }
  zeichnePunkte();
}

// =====================================================================
//  Seite 5: Info / Einrichten
// =====================================================================
void zeichneInfo() {
  char z[96];
  if (portalAktiv) {
    karteMitTitel("WLAN einrichten");
    snprintf(z, sizeof(z), "WIFI:T:WPA;S:%s;P:%s;;", SETUP_WLAN, setupPass);
    zeichneQr(z, 20, 48, 4);
    int x = 162;
    if (verbindeZustand == 1) {
      text(x, 70, F_KLEIN, cText2, "Verbinde mit");
      text(x, 94, F_MITTEL, cText, wlanName);
      text(x, 124, F_KLEIN, cText2, "bitte kurz warten…");
    } else if (verbindeZustand == 2) {
      text(x, 70, F_MITTEL, cRot, "Hat nicht");
      text(x, 94, F_MITTEL, cRot, "geklappt");
      // Fehlertext: Zeilen sind mit | getrennt
      char zeile[40];
      const char *p = verbindeText;
      int y = 124;
      while (*p && y <= 168) {
        const char *e = strchr(p, '|');
        int len = e ? (int)(e - p) : (int)strlen(p);
        snprintf(zeile, sizeof(zeile), "%.*s", len, p);
        text(x, y, F_KLEIN, cText, zeile);
        y += 20;
        p += len + (e ? 1 : 0);
      }
    } else if (verbindeZustand == 3) {
      text(x, 80, F_MITTEL, cGruen, "Verbunden!");
      text(x, 108, F_KLEIN, cText, wlanName);
      text(x, 136, F_KLEIN, cText2, "Startet gleich");
    } else {
      text(x, 66, F_KLEIN, cText, "1. QR-Code mit der");
      text(x, 86, F_KLEIN, cText, "    Handy-Kamera");
      text(x, 106, F_KLEIN, cText, "    scannen");
      text(x, 132, F_KLEIN, cText, "2. Seite öffnet sich");
      text(x, 158, F_KLEIN, cText, "3. WLAN und Ort");
      text(x, 178, F_KLEIN, cText, "    eintragen");
    }
    snprintf(z, sizeof(z), "Ohne QR:  Passwort  %s", setupPass);
    textMitte(160, 212, F_KLEIN, cText2, z);
  } else {
    karteMitTitel("Einstellungen");
    snprintf(z, sizeof(z), "v%d · %s", FW_VERSION, updateText);
    textRechts(296, 36, F_KLEIN, cText2, z);
    // WLAN und Ort
    snprintf(z, sizeof(z), "WLAN  %s", wlanName[0] ? wlanName : "–");
    textGekuerzt(24, 62, F_KLEIN, cText, z, 272, cKarte);
    if (wlanVerbunden) snprintf(z, sizeof(z), "verbunden  ·  %s", ipText);
    else snprintf(z, sizeof(z), "nicht verbunden");
    text(24, 82, F_KLEIN, wlanVerbunden ? cGruen : cOrange, z);
    const char *m = modus == 0 ? "Auto" : (modus == 1 ? "Hell" : "Dunkel");
    snprintf(z, sizeof(z), "Ort  %s  ·  Anzeige %s", ortName[0] ? ortName : "–", m);
    textGekuerzt(24, 102, F_KLEIN, cText2, z, 272, cKarte);
    // Knopf
    uint16_t knopf = infoBestaetigen ? cOrange : cSpur;
    rundRechteck(24, 112, 272, 32, 10, knopf, cKarte);
    textMitte(160, 133, F_KLEIN, infoBestaetigen ? cWeiss : cText,
              infoBestaetigen ? "Nochmal tippen = neu einrichten" : "WLAN neu einrichten", knopf);
    // Protokoll-Kachel: die letzten drei Ereignisse
    rundRechteck(24, 150, 272, 68, 10, cSpur, cKarte);
    text(34, 167, F_KLEIN, cText2, "Protokoll", cSpur);
    textRechts(286, 167, F_KLEIN, cText2, "antippen", cSpur);
    int y = 186;
    for (int i = logAnzahl - 1; i >= 0 && i >= logAnzahl - 2; i--, y += 19) {
      const char *l = logZeile(i);
      textGekuerzt(34, y, F_KLEIN, istFehlerZeile(l) ? cOrange : cText, l, 252, cSpur);
    }
  }
  zeichnePunkte();
}

// Text, der zu lang ist, hinten mit "…" abschneiden
void textGekuerzt(int x, int y, const AAFont &f, uint16_t farbe, const char *s, int maxB, uint16_t bg) {
  char b[LOG_LEN + 4];
  snprintf(b, sizeof(b), "%s", s);
  if (textBreite(f, b) <= maxB) { text(x, y, f, farbe, b, bg); return; }
  int n = strlen(b);
  while (n > 0) {
    n--;
    while (n > 0 && (b[n] & 0xC0) == 0x80) n--;  // nicht mitten in einem Umlaut schneiden
    b[n] = 0;
    char t[LOG_LEN + 8];
    snprintf(t, sizeof(t), "%s…", b);
    if (textBreite(f, t) <= maxB) { text(x, y, f, farbe, t, bg); return; }
  }
}

bool istFehlerZeile(const char *l) {
  return strstr(l, "Fehler") || strstr(l, "fehlgeschlagen") || strstr(l, "falsch") || strstr(l, "nicht");
}

// Ganze Liste (nach Antippen der Protokoll-Kachel)
void zeichneProtokollVoll() {
  karteMitTitel("Protokoll");
  textRechts(296, 36, F_KLEIN, cText2, "Tippen = zurück");
  if (logAnzahl == 0) { text(24, 70, F_KLEIN, cText2, "Noch nichts passiert"); return; }
  int y = 62;
  for (int i = logAnzahl - 1; i >= 0 && y <= 212; i--, y += 19) {
    const char *l = logZeile(i);
    textGekuerzt(24, y, F_KLEIN, istFehlerZeile(l) ? cOrange : (i == logAnzahl - 1 ? cText : cText2), l, 272, cKarte);
  }
}

void zeichneMeldung() {
  gfx->fillScreen(cBg);
  rundRechteck(10, 70, 300, 100, 18, cKarte, cBg);
  text(24, 108, F_MITTEL, cText, meldung1);
  text(24, 140, F_KLEIN, cText2, meldung2);
}

void seiteZeichnen(int status) {
  if (meldung1[0]) { zeichneMeldung(); return; }
  if (seite == S_INFO && protokollVoll && !portalAktiv) { zeichneProtokollVoll(); zeichnePunkte(); return; }
  if (seite == S_FUELL) zeichneSeiteFuell(status);
  else if (seite == S_VERLAUF) zeichneVerlauf();
  else if (seite == S_STATISTIK) zeichneStatistik();
  else if (seite == S_WETTER) zeichneWetter();
  else zeichneInfo();
}
