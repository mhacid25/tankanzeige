# Tankanzeige

Füllstandsanzeige für eine 1000-Liter-Zisterne: Ein Ultraschallsensor misst den Wasserstand, ein ESP32 am Tank funkt den Wert per ESP-NOW an ein 2,8-Zoll-Touchdisplay (CYD, ESP32-2432S028R).

## Einrichten am neuen Standort

1. Display einstecken. Beim ersten Start zeigt es einen QR-Code.
2. QR-Code mit der Handy-Kamera scannen und dem WLAN **Tankanzeige-Setup** beitreten. Das Passwort steht auch unten auf dem Display (es wird aus der Chip-Nummer erzeugt und steht nirgends im Code).
3. Die Einrichtungsseite öffnet sich von selbst (sonst im Browser `192.168.4.1` öffnen).
4. Heim-WLAN, Passwort und Ort für das Wetter eintragen und auf **Verbinden** tippen. Das Display probiert die Verbindung sofort aus und zeigt, ob es geklappt hat (oder woran es lag, z. B. 5 GHz, falsches Passwort, WPA3).

Ist das gespeicherte WLAN 2 Minuten lang nicht erreichbar (z. B. nach einem Umzug), zeigt das Display von selbst wieder den QR-Code.

Neu einrichten: Auf der Seite **Info** zweimal auf „WLAN neu einrichten“ tippen oder die BOOT-Taste hinten 6 Sekunden halten.

Im Heimnetz ist die Anzeige unter `http://tankanzeige.local` erreichbar.

## Fehlerprotokoll

Das Display merkt sich die letzten 40 Ereignisse (Start, WLAN-Versuche mit Fehlergrund, Wetter, Updates, Sensor), auch über einen Neustart hinweg:

- auf dem Display: Seite „Einstellungen“, Kachel „Protokoll“ (antippen = ganze Liste)
- im Browser: `http://tankanzeige.local/protokoll` (bzw. `192.168.4.1/protokoll` während der Einrichtung)
- am PC: Serial Monitor mit 115200 Baud

## Updates aus der Ferne

Das Display prüft eine Minute nach dem Start und danach alle 24 Stunden die Datei `version.txt`. Ist die Zahl dort größer als die eigene Version, lädt es `firmware/CYD_Tankanzeige.bin` und startet neu.

So kommt eine neue Version aufs Display:

1. Im Sketch `FW_VERSION` um 1 erhöhen.
2. Arduino IDE: *Sketch → Export Compiled Binary*.
3. Die `.bin`-Datei als `firmware/CYD_Tankanzeige.bin` hier hochladen.
4. `version.txt` auf dieselbe Zahl setzen.

## Ordner

- `CYD_Tankanzeige/` – Sketch für das Display (drei Dateien: `.ino`, `anzeige.h`, `schrift.h`) (Board „ESP32 Dev Module“, Partition „Minimal SPIFFS (1.9MB APP with OTA)“)
- `Tank_Sender/` – Sketch für den Sender am Tank (Board „ESP32 Dev Module“). Der Sender sucht den Funkkanal selbst und kann nicht aus der Ferne aktualisiert werden.
- `firmware/` – fertige Datei für das Update aus der Ferne
- `version.txt` – aktuelle Versionsnummer

## Seiten (ab Version 14)
Füllstand · Verlauf · Wetter · Zufluss (Regen vom Dach 180 m², 50 % kommen an) · Statistik · Einstellungen.

## Export und Neustart des Verlaufs
- Einstellungen → **Export**: QR-Code mit dem Handy scannen, lädt `export.csv` (Tageswerte und 3-Stunden-Verlauf).
  Im Browser geht auch `http://tankanzeige.local/export.csv`.
- Einstellungen → **Löschen** (zweimal tippen): Verlauf und Tageswerte auf null. WLAN, Ort und Protokoll bleiben.

## Updates
Neue Firmware nach `firmware/CYD_Tankanzeige.bin` legen und die Zahl in `version.txt` erhöhen.
Das Display prüft 1 Minute nach dem Start und dann alle 24 Stunden.
