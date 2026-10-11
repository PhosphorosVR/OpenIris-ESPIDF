# Setup-Modus bis zum Ausschalten: `switch_mode_once` (FaceFocusVR)

Stand: 2026-10-11. Zweig `feature/setup-mode-once` (von `feature/ov3660-fps` `1366444`, Version 1.3.1-rc1), Version **1.3.1-rc2**, noch nicht in `main`.

Belegstufen wie in `PRUEFUNG_UVC_TAKT.md`: **[M]** gemessen, **[C]** aus dem Code, **[A]** abgeleitet.

Gemessen auf der Rev.5-Testplatine aus `OV3660_BILDRATE.md`: face `907069F87690` und eye_L `907069F87654` mit OV3660, eye_R `907069F87670` mit OV2640.

---

## 1. Worum es geht

- Für ein Firmware-Update braucht das Web-Tool (FFVR Connect, `../ffvr-connect`) das Board als Setup-Gerät (USB 303A:1001). Bisher gab es dafür nur `switch_mode` mit `setup`: Der Modus wird gespeichert und gilt bei jedem Start, bis ein anderer gespeichert wird.
- Bricht ein Update danach ab, bleibt das Board im Setup-Modus, auch nach Aus- und Einschalten. Für den Kunden ist es dann keine Kamera mehr. Bei den ersten zehn Kunden ist das etwa dreimal passiert (Oktober 2026).
- Neu: Das Tool kann den Setup-Modus **für eine Stromsitzung** setzen. Er gilt, bis die Stromversorgung weg war. Der gespeicherte Modus bleibt dabei, wie er ist. Damit gilt: **Hardware aus und wieder an, und das Board ist wieder eine Kamera.**
- Es kommt nur etwas hinzu. Kein bestehender Befehl, kein Feld, kein Standardwert und kein Verhalten beim Start ist geändert. Ein Tool, das den neuen Befehl nie schickt, bemerkt keinen Unterschied zu 1.3.1-rc1 (Abnahme Nr. 8).
- Nur für die FFVR-Boards, hinter einem Kconfig-Schalter. Die Images aller anderen Boards sind bitgleich (Abschnitt 8).

---

## 2. Der Befehl `switch_mode_once`

```json
{"commands":[{"command":"switch_mode_once","data":{"mode":"setup"}}]}
```

| Anfrage | Antwort | Wirkung |
|---|---|---|
| `{"mode":"setup"}` | `"status":"success"`, Text `Setup mode set until power-off, restart to apply` | Setup-Modus auf Zeit gilt |
| `mode` fehlt oder ist kein Text | `"status":"error"`, `Invalid payload - missing mode` | nichts ändert sich |
| jeder andere Text (`uvc`, `wifi`, `auto`, `Setup`) | `"status":"error"`, `Invalid mode - only 'setup' can be set until power-off` | nichts ändert sich |

- Wie bei `switch_mode` wirkt der Befehl **ab dem nächsten Start**. Ein Board, das gerade streamt, streamt weiter. Das Tool schickt danach `restart_device`.
- Nur `setup`, klein geschrieben. `auto`, das `switch_mode` als anderen Namen für Setup annimmt, ist hier bewusst nicht erlaubt: Der Befehl hat genau einen Zweck.
- Ein zweites `switch_mode_once` ändert nichts und antwortet wieder mit Erfolg.
- Solange der Setup-Modus auf Zeit gilt, verhält sich das Board bei jedem Start so, als wäre `setup` gespeichert: Setup-Gerät am USB, Befehle werden beantwortet, kein UVC, und es bleibt dabei auch nach Ablauf der Wartezeit beim Start. **[M]** `start_streaming` startet in diesem Zustand nichts, genau wie bei gespeichertem Setup-Modus. **[C]**

---

## 3. Das Feld `once` in `get_device_mode`

```json
{"mode":"UVC","once":"setup","value":1}
```

- `mode` und `value` sind weiter der **gespeicherte** Modus.
- `once` gibt es nur, solange der Setup-Modus auf Zeit gilt, auch schon direkt nach dem Befehl vor dem Neustart. Der Wert ist immer `"setup"`, klein geschrieben.
- Gilt er nicht, sieht die Antwort genau wie bisher aus, ohne das Feld.
- Die Reihenfolge der Felder ist alphabetisch, wie bei allen Antworten der Firmware; `once` steht deshalb zwischen `mode` und `value`.

---

## 4. Wann er endet

| Ereignis | Setup-Modus auf Zeit | Beleg |
|---|---|---|
| Stromversorgung war weg und ist wieder da | **endet**; das Board startet im gespeicherten Modus | Abnahme Nr. 5 |
| Irgendein `switch_mode` mit gültigem Modus | **endet** sofort; es gilt, was `switch_mode` speichert | Abnahme Nr. 6 |
| `restart_device` | bleibt | Abnahme Nr. 2 |
| Neustart, den der USB-Serial/JTAG-Baustein auslöst, wenn ein Programm den Port öffnet (`rst:0x15`) | bleibt | Abnahme Nr. 3 |
| Ablauf der Wartezeit beim Start | bleibt | Abnahme Nr. 4 |
| Firmware über USB schreiben (ROM-Bootloader, danach Reset über RTS), ohne den Flash vorher zu löschen | bleibt | Abschnitt 7.2 |

Für die übrigen Neustarts gilt eine einfache Regel: **Der Setup-Modus auf Zeit übersteht genau die zwei Neustarts, die ein Update braucht, nämlich den Software-Neustart und den Reset über USB. Jeder andere Start beendet ihn.** Im Zweifel ist das Board also wieder eine Kamera.

| Ereignis | Setup-Modus auf Zeit | Beleg |
|---|---|---|
| Absturz (Panic) | endet | **[C]** |
| Task-, Interrupt- oder anderer Watchdog | endet | **[C]**; Reset durch den RTC-Watchdog **[M]**, Abschnitt 7.2 |
| Unterspannung (Brownout) | endet | **[C]** |
| Reset über den EN-Pin, Chip-Reset | endet; zählt für den Chip als Einschalten | **[C]** |
| Neustart durch die Kamera-Recovery (`CONFIG_CAMERA_RECOVERY_ESP_RESTART`, in den Produkt-Builds aus) | bleibt; es ist ein Software-Neustart | **[C]** |

Der Zustand hängt am Grund des Starts, nicht daran, ob der Speicher seinen Inhalt verloren hat (Abschnitt 6).

---

## 5. Der Kconfig-Schalter

`CONFIG_GENERAL_SETUP_MODE_ONCE` in `main/Kconfig.projbuild`, Menü „OpenIris: General Configuration". Ab Werk aus. Gesetzt nur in `boards/facefocusvr/eye_L`, `eye_R` und `face`.

| Schalter | Boards | Verhalten |
|---|---|---|
| aus | alle außer FFVR | Die Firmware kennt `switch_mode_once` nicht und antwortet wie auf jeden unbekannten Befehl: `{"command":"switch_mode_once","error":"Unknown command"}`. `get_device_mode` enthält nie `once`. Am Start ändert sich nichts. Es wird kein Code dafür übersetzt |
| an | Eye L, Face, Eye R | wie in den Abschnitten 2 bis 4 |

- Der Schalter hängt an `SOC_USB_SERIAL_JTAG_SUPPORTED`: Es gibt ihn nur für Chips mit eingebautem USB-Serial/JTAG. Auf Boards mit einem USB-UART-Wandler setzt das Verbinden üblicherweise über den EN-Pin zurück, und das zählt als Einschalten.
- Das Web-Tool fragt den Schalter nicht ab. Es schickt den Befehl an Firmware ab 1.3.1-rc2 und verlässt sich erst darauf, wenn `get_device_mode` `once` = `setup` meldet. Ein Build ohne den Schalter wird dadurch wie ältere Firmware behandelt.

---

## 6. Wie es gebaut ist

- **Merker im RTC-Speicher.** Ein 32-Bit-Wert (`RTC_NOINIT_ATTR`, „STO1") in `components/ProjectConfig/ProjectConfig/SetupOnce.cpp`. Dieser Speicher übersteht jeden Reset außer dem Einschalten und braucht keinen Schreibzugriff auf den Flash. Die gespeicherten Einstellungen (NVS) werden vom neuen Befehl nicht berührt. **[C]**
- **Zwei Prüfungen bei jedem Start.** Der Inhalt des Speichers allein reicht nicht: Nach einer kurzen Unterbrechung kann er noch stimmen. Deshalb entscheidet der Grund des Starts.
  1. Mit den globalen Konstruktoren, rund 0,85 s nach dem Reset und vor dem Logo: Meldet der Chip etwas anderes als Software-Reset oder USB-Reset, wird der Merker gelöscht. **[C]**
  2. In `ProjectConfig::load()`, rund 2,0 s nach dem Reset: dieselbe Frage mit `esp_reset_reason()`. Das unterscheidet zusätzlich Absturz, Watchdog und Unterspannung, die für den Chip selbst Software-Resets sind. **[C]**
  - Warum zwei: Zwischen Einschalten und `load()` liegen 2 s (das Logo allein braucht 1,1 s). Öffnet ein Programm in dieser Zeit den Port, startet der Chip neu, und der zweite Start sähe nur noch „Reset über USB". Die frühe Prüfung verkürzt dieses Fenster auf unter eine Sekunde; so schnell hat ein Rechner ein frisch eingeschaltetes USB-Gerät in aller Regel noch nicht erkannt. **[A]**; Zeiten aus dem Startprotokoll **[M]**
- **Einhängepunkte.** `main/openiris_main.cpp` ist nicht angefasst (Regel aus `UEBERGABE_KI.md`). Der Start fragt dort `ProjectConfig::getDeviceMode()`; diese Funktion antwortet mit SETUP, solange der Merker gilt. `ProjectConfig::setDeviceMode()` löscht den Merker, damit endet er bei jedem `switch_mode`. `get_device_mode` liest den gespeicherten Modus aus `getDeviceModeConfig()`. Alles unter `#if CONFIG_GENERAL_SETUP_MODE_ONCE`. **[C]**
- **Dateien:** `main/Kconfig.projbuild` (Schalter), `components/ProjectConfig/` (`SetupOnce.cpp` neu und nur mit dem Schalter übersetzt, `ProjectConfig.*`, `CMakeLists.txt`), `components/CommandManager/` (`CommandManager.*`, `commands/device_commands.*`), `boards/facefocusvr/*` (Schalter an, Version).
- **Im Startprotokoll** steht, wenn er gilt: `[SETUP_ONCE]: Setup mode until power-off holds, stored mode 1 stays`. Endet er durch einen Start, steht dort der Grund als Zahl.

---

## 7. Abnahme an Hardware

Am 2026-10-11 auf der Rev.5-Testplatine, mit den drei Release-Dateien aus Abschnitt 9, jede nach `erase_flash` an `0x0` geschrieben. Alles über die serielle Schnittstelle; welches USB-Gerät ein ESP gerade ist, wird an der USB-Seriennummer abgelesen. Die Bildrate zählt OpenCV über 3 s.

### 7.1 Die neun Schritte des Auftrags

| Nr. | Schritte | Erwartet | Ergebnis |
|---|---|---|---|
| 1 | `switch_mode_once setup`, dann `get_device_mode` | Erfolg; `mode` UVC, `value` 1, `once` setup; das Board streamt noch | **bestanden** (face): Antwort `success`; `{"mode":"UVC","once":"setup","value":1}`; weiter Kamera-Gerät, 58,1 Bilder/s. Vorher ohne `once`. Die Anfragen `{}`, `uvc`, `auto`, `0` und `Setup` werden abgelehnt und ändern nichts |
| 2 | danach `restart_device` | Setup-Gerät; `get_device_mode` wie in 1 | **bestanden** (face): Setup-Gerät (303A:1001), Antwort wie in 1; Grund des Starts `software` |
| 3 | Port mehrmals öffnen und schließen | bleibt Setup-Gerät | **bestanden** (face): fünfmal geöffnet wie ein Terminal oder Browser, jedes Mal genau ein `rst:0x15 (USB_UART_CHIP_RESET)`, im Startprotokoll steht jedes Mal `Setup mode until power-off holds`; danach Setup-Gerät, Antwort wie in 1, Grund des Starts `usb` |
| 4 | länger als die Wartezeit beim Start warten | bleibt Setup-Gerät, beantwortet Befehle | **bestanden** (face): Reset, dann 28 s nichts gesendet. Im Protokoll nach 20 s `Startup timer fired, startupCommandReceived=false, startupPaused=false` und `No mode was selected, staying in SETUP mode`; danach beantwortet es `get_device_mode` wie in 1 |
| 5 | Hardware mit dem Knopf aus- und einschalten | Kamera-Gerät, streamt; `get_device_mode` ohne `once` | **bestanden** (face, eye_L), Abschnitt 7.3: Kamera-Gerät, `{"mode":"UVC","value":1}`, 58,1 Bilder/s; Grund des Starts `power_on` |
| 6 | wie 1 und 2, dann `switch_mode uvc`, `get_device_mode`, `restart_device` | nach `switch_mode` kein `once` mehr; danach Kamera-Gerät | **bestanden** (face, eye_L, eye_R): gleich nach `switch_mode uvc` `{"mode":"UVC","value":1}`; nach dem Neustart Kamera-Gerät mit 58,1 / 57,8 / 62,5 Bildern/s |
| 7 | `switch_mode setup`, `restart_device`, Hardware aus und an | bleibt Setup-Gerät (dauerhaft gespeichert, wie bisher) | **bestanden** (eye_R), Abschnitt 7.3: Setup-Gerät, `{"mode":"Setup","value":0}`; Grund des Starts `power_on` |
| 8 | Board ohne den neuen Befehl: Start, `get_device_mode`, `get_who_am_i` | wie 1.3.1-rc1, nur die Version lautet `1.3.1-rc2` | **bestanden** (face): Antworten wortgleich zu 1.3.1-rc1 auf demselben ESP, bis auf `"version":"1.3.1-rc2"`. Startprotokoll im gespeicherten Setup-Modus verglichen, siehe unten |
| 9 | Board ohne Kamera, Modus UVC | wie bisher am Setup-Gerät; `get_device_mode` ohne `once` | **bestanden** (eye_L), **mit nachgestellter fehlender Kamera**, siehe unten: bleibt Setup-Gerät, `{"mode":"UVC","value":1}`, Kamerazustand `failed` (`ESP_ERR_NOT_FOUND`) |

**Zu Nr. 3:** Geöffnet mit pyserial, nicht mit Chrome. Der Reset kommt dabei nicht beim Öffnen selbst, sondern wenn DTR und RTS danach fallen. Für den Zustand ist das gleich; es ist derselbe Grund `rst:0x15`, den der Auftrag für Chrome nennt. **[M]**

**Zu Nr. 8, Vergleich der Startprotokolle** (1.3.1-rc1 gegen 1.3.1-rc2, derselbe ESP, je 189 Zeilen, Zeitstempel ausgeblendet). Es unterscheiden sich nur: **[M]**

- die sechs Zeilen mit Adressen und Größen der Image-Teile (das Image ist 928 Bytes größer),
- Version und ELF-Prüfsumme,
- zwei Messwerte, die von Start zu Start schwanken (Abgleich des PSRAM, ein Millivolt an der Reset-Leitung),
- der Wert `boot:` in der ersten Zeile des ROM (`0x2b` oder `0x8`). Er wechselt mit jedem Reset des ganzen Chips und nicht mit der Firmware: Auf demselben Image stand nach einem Watchdog-Reset der eine, nach dem nächsten der andere Wert.
- Direkt nach `erase_flash` stehen zusätzlich zwei Zeilen `nvs_get_str len fail: OTALogin/OTAPassword NOT_FOUND`. Sie verschwinden, sobald einmal eine Einstellung gespeichert wurde, und kommen vom gelöschten Speicher, nicht von der Version.

Keine Zeile der neuen Funktion erscheint, solange der Befehl nie geschickt wurde.

**Zu Nr. 9:** Es wurde keine Kamera abgezogen. Die fehlende Kamera ist mit einem Test-Image nachgestellt, das sich vom Release nur darin unterscheidet, dass die beiden SCCB-Leitungen vertauscht sind (`CONFIG_SIOD_GPIO_NUM=39`, `CONFIG_SIOC_GPIO_NUM=40`). Die Kamera kann dann nicht antworten, elektrisch ändert sich nichts. Ablauf im Protokoll: Kamera nicht gefunden, zwei Neustarts der Kamera mit Stromlos-Schalten ohne Erfolg, dann `Camera init failed, cannot start UVC mode`; das Board bleibt am Setup-Gerät. Auch dort wirkt der neue Befehl: `once` erscheint, bleibt über `restart_device`, und `switch_mode uvc` beendet ihn. Danach wurde wieder das Release-Image geschrieben. Wer die Probe mit wirklich abgezogener Kamera will: Platine stromlos machen, Kamera abziehen, einschalten, `get_device_mode` abfragen. **[M]** für die Nachstellung

Nebenbei: Das war das erste Mal, dass der Auslöser `boot_failure` der Kamera-Recovery auf Hardware lief (offener Punkt 2 in `UEBERGABE_KI.md`). Er hat zweimal neu gestartet und dann aufgegeben, wie vorgesehen.

### 7.2 Zwei Prüfungen darüber hinaus

| Prüfung | Ergebnis |
|---|---|
| **Update wie im Web-Tool** (face): `switch_mode_once setup`, `get_device_mode`, `restart_device`, Port öffnen (ein `rst:0x15`), mit esptool in den ROM-Bootloader, das Release-Image ab `0x0` schreiben **ohne** vorher zu löschen, Neustart | Das Board meldet sich als Setup-Gerät mit `{"mode":"UVC","once":"setup","value":1}`, Grund des Starts `usb`. Der Setup-Modus auf Zeit hat das Schreiben also überstanden; die Bedingung des Tools zum Zurückschalten (`mode` = Setup oder `once` = setup) trifft zu. `switch_mode uvc` und `restart_device`: Kamera-Gerät, 58,1 Bilder/s **[M]** |
| **Ein Reset, der weder Software noch USB ist** (face): Setup-Modus auf Zeit gesetzt und aktiv, dann esptool mit `--after watchdog_reset` | Das Board kommt als Kamera-Gerät zurück, `get_device_mode` ohne `once`. Der Chip meldet danach `power_on`. Die Stromversorgung war dabei nie weg, der Speicher hatte seinen Inhalt also noch; beendet hat ihn allein der Grund des Starts **[M]** |

Zum ersten Punkt: Dass der Merker das Schreiben übersteht, gilt, solange er im neuen Image an derselben Stelle des RTC-Speichers liegt. Bei einem anderen Firmware-Stand kann er verloren gehen; dann startet das Board gleich als Kamera. Das Tool kommt mit beidem zurecht. **[A]**

Hinweis zur Regel „vor jedem Flash löschen": Das Schreiben ohne Löschen war hier der Prüfgegenstand, weil das Web-Tool genau so arbeitet. Danach ist face wieder mit `erase_flash` und dem Release-Image beschrieben worden.

### 7.3 Aus- und Einschalten mit dem Knopf (Nr. 5 und Nr. 7)

Vorbereitet: face und eye_L im Setup-Modus auf Zeit (Setup-Gerät, `once` = setup), eye_R mit gespeichertem Setup-Modus (`switch_mode setup`, `restart_device`). Dann hat der Nutzer die Platine aus- und eingeschaltet (erbeten: mit dem Knopf, etwa 5 s aus). Alle drei ESPs waren 4,0 s lang gleichzeitig vom USB verschwunden. Abgefragt 30 s nach der Rückkehr: **[M]**

| ESP | vorher | nachher | Grund des Starts |
|---|---|---|---|
| face | Setup-Modus auf Zeit | Kamera-Gerät, `{"mode":"UVC","value":1}`, 58,1 Bilder/s | `power_on` |
| eye_L | Setup-Modus auf Zeit | Kamera-Gerät, `{"mode":"UVC","value":1}`, 58,1 Bilder/s | `power_on` |
| eye_R | Setup-Modus gespeichert | Setup-Gerät, `{"mode":"Setup","value":0}` | `power_on` |

- **Was die Firmware nach dem Aus- und Einschalten sieht:** auf allen drei ESPs `power_on` (`get_camera_status`, Feld `reset_reason`). Das ist der eindeutige Fall. Er allein genügt, um den Setup-Modus auf Zeit zu beenden; auf einen verlorenen Speicherinhalt kommt es nicht an (Abschnitt 7.2, zweite Prüfung).
- **Nicht gemessen: sehr kurzes Aus und An.** Eine zweite Runde „so schnell wie möglich" war vorbereitet und hat nicht stattgefunden. Aus dem Aufbau folgt: Startet der Chip dabei neu, dann mit `power_on` oder `brownout`, und beides beendet den Setup-Modus auf Zeit. Ist die Unterbrechung so kurz, dass der Chip gar nicht neu startet, ändert sich nichts und das Board bleibt, was es war. Für den Text an den Kunden heißt das: ein paar Sekunden ausgeschaltet lassen. **[A]**
- Am Ende tragen alle drei ESPs der Testplatine die Release-Dateien, gespeicherter Modus UVC, alle drei streamen (58,1 / 57,8 / 62,5 Bilder/s).

---

## 8. Die anderen Boards

Mit `tools/compare_builds.py`; maskiert sind nur ELF-Prüfsumme und Image-Prüfsummen. **[M]**

| Boards | verglichen mit | Ergebnis |
|---|---|---|
| `project_babble`, `wrooms3N8R2`, `esp_eye`, `seed_studio_xiao_esp32s3`, `venti_N8R8`, `wrooms3N8R8`, `wrooms3QION8R2`, `wrover` | Baseline 5 (`../OpenIris-refbuilds/baseline5/`) | App, Bootloader, Partitionstabelle und `sdkconfig.h` bei allen acht bitgleich; gebaut aus dem Code-Commit `f405f5d` |
| `esp32AIThinker`, `esp32Cam`, `esp32M5Stack` | derselbe Stand ohne diese Änderung: Arbeitskopie `wt32` auf `e54ab2d`, einmal ohne und einmal mit dieser Änderung gebaut | bei allen drei bitgleich |

- Im `sdkconfig` der acht S3-Boards steht der Schalter als „is not set", in dem der drei klassischen ESP32 kommt er nicht vor.
- Die drei FFVR-Boards sind nicht verglichen; sie ändern sich mit Absicht.

---

## 9. Release-Dateien

Gebaut am 2026-10-11 mit dem Board-Switch-Tool, `idf.py build` im Repository und `idf.py merge-bin -f raw`, aus dem Arbeitsstand, dessen Code dem Commit `f405f5d` entspricht, mit den Board-Dateien dieses Stands. Sie liegen ungetrackt im Hauptordner des Repositorys.

| Datei | Bytes | SHA-256 |
|---|---|---|
| `FFVR Eye L [1.3.1-rc2].bin` | 985200 | `6a267c2d4907e119387bba7ccec90a9ee9aa124445f0c4e173cae7e4abd2c4ee` |
| `FFVR Face [1.3.1-rc2].bin` | 985200 | `25e63195702cacaf72fd90edd6be9266d7388c78e9366bfe6bead40b9bdeb482` |
| `FFVR Eye R [1.3.1-rc2].bin` | 998272 | `d364f149971690be7bf61c095d21252b4649b14d8629b79b95ecfd550315606f` |

- Jede meldet `1.3.1-rc2`, enthält `switch_mode_once` und keinen Testbefehl. **[M]**
- Die Abnahme in Abschnitt 7 lief auf genau diesen Dateien.

---

## 10. Grenzen und offene Punkte

- Gemessen auf einer Rev.5-Platine. Die Funktion hängt an nichts, was sich zwischen den Revisionen unterscheidet; Rev.4 und Rev.4.5 sind trotzdem nicht geprüft.
- Aus- und Einschalten ist einmal gemessen, mit 4 s Pause. Sehr kurzes Aus und An steht aus (Abschnitt 7.3).
- Nr. 9 ist nachgestellt, nicht mit abgezogener Kamera geprüft (Abschnitt 7.1).
- Absturz, Watchdog im Betrieb und Unterspannung sind nicht ausgelöst worden; dass sie den Setup-Modus auf Zeit beenden, steht im Code. Gemessen ist der Reset durch den RTC-Watchdog.
- Nicht Teil dieses Stands, nur notiert: ein Befehl für den Gesamtzustand in einer Antwort, Fehler ab Werk aufzeichnen, eine feste maschinenlesbare Zeile zum Zustand der Kamera im Startprotokoll.
