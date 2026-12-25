// Tank_Sender2: misst den Abstand mit dem AJ-SR04M und funkt ihn per ESP-NOW an das CYD.
// NEU: sucht den Funkkanal selbst. Das Display haengt spaeter im WLAN der Beschenkten
// und funkt dann auf dem Kanal ihres Routers. Der Sender probiert so lange Kanal 1 bis 13,
// bis das Display den Empfang bestaetigt, und merkt sich den Kanal.
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>

const int TRIG_PIN = 25;
const int ECHO_PIN = 26;
uint8_t cydMac[] = { 0xB4, 0xA6, 0x4A, 0xA0, 0xBD, 0x8C };  // MAC-Adresse vom CYD

struct Paket {
  float cm;
};

Preferences prefs;
int kanal = 1;
int fehlerInFolge = 0;
volatile bool antwortDa = false;
volatile bool angekommen = false;

void beiGesendet(const esp_now_send_info_t *info, esp_now_send_status_t status) {
  angekommen = (status == ESP_NOW_SEND_SUCCESS);
  antwortDa = true;
}

float messeEinmal() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(15);
  digitalWrite(TRIG_PIN, LOW);
  long dauer = pulseIn(ECHO_PIN, HIGH, 40000);
  if (dauer == 0) return -1;
  return dauer * 0.0343 / 2.0;
}

float messeMedian() {
  float werte[5];
  int n = 0;
  for (int i = 0; i < 5; i++) {
    float cm = messeEinmal();
    if (cm > 0) {
      werte[n] = cm;
      n++;
    }
    delay(100);
  }
  if (n == 0) return -1;
  for (int i = 0; i < n - 1; i++) {
    for (int j = i + 1; j < n; j++) {
      if (werte[j] < werte[i]) {
        float t = werte[i];
        werte[i] = werte[j];
        werte[j] = t;
      }
    }
  }
  return werte[n / 2];
}

void setzeKanal(int k) {
  kanal = k;
  esp_wifi_set_channel(kanal, WIFI_SECOND_CHAN_NONE);
}

// sendet ein Paket und wartet kurz auf die Bestaetigung vom Display
bool sendeUndWarte(const Paket &p) {
  antwortDa = false;
  angekommen = false;
  if (esp_now_send(cydMac, (const uint8_t *)&p, sizeof(p)) != ESP_OK) return false;
  unsigned long t0 = millis();
  while (!antwortDa && millis() - t0 < 200) delay(2);
  return angekommen;
}

// probiert alle Kanaele durch, bis das Display antwortet
bool sucheKanal(const Paket &p) {
  for (int k = 1; k <= 13; k++) {
    setzeKanal(k);
    delay(20);
    for (int versuch = 0; versuch < 2; versuch++) {
      if (sendeUndWarte(p)) {
        prefs.putInt("kanal", k);
        Serial.printf("Display gefunden auf Kanal %d\n", k);
        return true;
      }
    }
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  prefs.begin("sender", false);
  kanal = prefs.getInt("kanal", 1);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Fehler");
    return;
  }
  esp_now_register_send_cb(beiGesendet);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, cydMac, 6);
  peer.channel = 0;  // 0 = immer der gerade eingestellte Kanal
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("Empfaenger konnte nicht eingetragen werden");
  }
  setzeKanal(kanal);
}

void loop() {
  Paket p;
  p.cm = messeMedian();

  bool ok = sendeUndWarte(p);
  if (ok) {
    fehlerInFolge = 0;
  } else {
    fehlerInFolge++;
    // nach 3 Fehlversuchen alle Kanaele absuchen
    if (fehlerInFolge >= 3) {
      Serial.println("Kein Kontakt, suche Kanal...");
      if (sucheKanal(p)) {
        ok = true;
        fehlerInFolge = 0;
      } else {
        setzeKanal(prefs.getInt("kanal", 1));
      }
    }
  }

  Serial.printf("Abstand: %.1f cm, Kanal %d, %s\n", p.cm, kanal, ok ? "angekommen" : "keine Antwort");
  delay(2500);
}
