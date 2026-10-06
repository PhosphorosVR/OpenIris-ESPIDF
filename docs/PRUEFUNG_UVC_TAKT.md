# Prüfung vor EMI/ESD: Kamerataktung und UVC-Modus (FaceFocusVR)

Stand 2026-10-04, fünfte Fassung. Ausgangspunkt war `main` bei `345878f`.
Die Arbeit ist in `main` übernommen (lokal, nicht gepusht) und trägt die Version **1.3.0**; Abschnitt 7.1 nennt die Commits.

**Zur Versionsnummer:** 1.3.1, 1.3.2 und 1.3.3 waren interne Teststände und nie auf ausgelieferten Geräten; im Feld läuft 1.2.4. Wo dieses Dokument „1.3.3" nennt, ist der Stand vor dieser Arbeit gemeint. Alle Test- und Produkt-Builds der Messungen melden sich noch als 1.3.3, weil sie vor dem Versions-Commit gebaut wurden.

**Nachtrag 2026-10-06:**

- Die Release-Images für 1.3.0 sind gebaut (aus `03cae52`) und auf einer Rev.5 geprüft. Wo dieses Dokument schreibt, sie stünden noch aus (hier unten, 7.4 und 8), ist das überholt.
- Die Arbeit an der Bildrate der OV3660 steht in `OV3660_BILDRATE.md`. Dabei aufgefallen und auch für 1.3.0 gültig: Einzelne Bilder gehen verloren, ohne dass ein Treiberzähler anschlägt, je nach Stream rund 0,1 % und in einzelnen Streams mehr (dort Abschnitt 4), und die letzte JPEG-Zeile endet mit der Einstellung von 1.3.0 nur 50 bis 100 µs vor dem nächsten Bildanfang.

**Neu in dieser Fassung:**

- **Schritt 5 ist abgeschlossen und committet (7.3).** Die FFVR-Boards starten die Kamera jetzt mit 20 MHz. Bei jedem Kamerastart liegen an der OV3660 vom ersten Takt an 20,00 MHz am Pin; die Phase mit 26,67 MHz ist weg. Die OV2640 läuft wie bisher mit 26,67 MHz.
- Zwei Beobachtungen aus diesen Läufen: Ein Kamerastart ist einmal an fehlendem Speicher gescheitert (B4, 5.7). Bei eingeschaltetem Debug-Log gehen im Takt der Log-Schreibvorgänge einzelne Bilder verloren (B5, 5.8). Beides ist festgehalten, nicht geändert.
- **Schritt 6 ist erledigt (7.4):** Alle 14 Konfigurationen bauen, die Referenz-Boards sind bitgleich, und der Dauerlauf mit Produkt-Images lief 30 Minuten ohne Treiberfehler. Die Version **1.3.0** ist in den Board-Dateien eingetragen. Die Release-Images baust du selbst.
- **Gegenprobe auf Rev.4.5 (7.6):** Die Kamerastarts laufen dort wie auf Rev.5. Dabei ist ein Randfall aufgefallen, der nur die Rev.4.5 trifft: Nach sehr vielen Kamera-Neustarts in einer Laufzeit kommen ihre ESPs nach einem ESP-Neustart nicht mehr an den USB, bis die Platine stromlos war. **Die Rev.5 besteht denselben Ablauf mit derselben Firmware.** Die Ursache auf der Rev.4.5 ist nicht gefunden; auf deine Entscheidung hin verfolge ich sie nicht weiter.

Aus der vierten Fassung: Ursache der ausbleibenden seriellen Antworten (U10, 5.3), Abstürze bei eingeschaltetem Debug-Log (U11, U12), Panic-Aufzeichnung `last_panic` und die Messergebnisse zu S1 bis S4 (7.2).

**Belegstufen**, die bei jeder Aussage dabeistehen:

- **[M]** auf der angeschlossenen Platine gemessen
- **[C]** eindeutig aus dem Code (mit Fundstelle)
- **[A]** abgeleitet oder abgeschätzt, nicht gemessen

---

## 1. Ergebnis in Kürze

### Kamerataktung

1. **Im Dauerbetrieb stimmt die Frequenz.** Die OV3660 läuft mit 20,000 MHz XCLK. Dreifach belegt: über die Bildperiode (32,010 ms), über den zurückgelesenen Teiler des Taktgenerators (8) und über einen Flankenzähler am XCLK-Pin (19,98 bis 20,01 MHz). **[M]** (3.4)
2. **Die Ursache des alten Problems „27 MHz eingestellt, 32 MHz gemessen" ist gefunden.** Auf dem ESP32-S3 teilt der Kameratreiber 160 MHz durch eine ganze Zahl und schneidet ab. Die echte Frequenz liegt immer **auf oder über** dem Wunschwert: 27 MHz ergibt 160 / 5 = 32,00 MHz. **[C]** (3.1)
3. **Die Falle hat die FFVR-Boards getroffen.** Der bisherige Boot-Wert „23 MHz" ergibt real **26,67 MHz**:
   - Bei jedem Kamerastart (Boot und jede Recovery) liegen 0,27 bis 0,29 s lang 26,67 MHz am Pin, danach 20 MHz. **[M]** (3.3)
   - Die OV2640 an eye_R läuft dauerhaft mit 26,67 MHz: Teiler 6 im Register, 66,65 Bilder/s vom Sensor. **[M]** Das ist der Zustand der Feldgeräte und bleibt so.
   - Log, Kconfig-Hilfetext und Doku nannten überall den Wunschwert. Seit Stufe 1 gibt `get_camera_clock` die echte Frequenz aus, und das Log nennt sie bei jedem Kamerastart. **[C]**
   - **Behoben (Schritt 5):** Der Boot-Wert der FFVR-Boards ist jetzt 20 MHz. Beide OV3660 starten damit zuverlässig und sehen nie mehr als 20 MHz. **[M]** (7.3) Die drei Punkte darüber beschreiben den Stand davor; für die OV2640 gelten sie weiter.

### Bildverluste der OV3660 (neu, für den Stream der wichtigste Befund)

4. **Die OV3660 lässt Bildwechsel-Impulse aus, abhängig vom Bildinhalt.** Der Sensor gibt das JPEG in Zeilen zu 1024 Byte aus. Liegt die Bildgröße knapp an einem Vielfachen von 1024 Byte, fehlt der VSYNC-Impuls zwischen zwei Bildern. Dann landen mehrere JPEGs in einem Puffer, bis hin zum Pufferüberlauf, und der Host sieht einen stockenden Stream. Im ungünstigsten gefundenen Fall fehlen 55 % der Bildanfänge (13 statt 31 Bilder/s). **[M]** (5.1)
   - Das erklärt die bekannte „Bildrate 27 bis 31 fps je nach Szene". Es ist kein USB-Engpass und keine Folge der reduzierten Treiberstärken; mit 1.2.4 tritt es genauso auf.
   - **Behoben (S1):** VSYNC am Bildanfang statt am Bildende (`0x471D = 0x02`). An je 40 Bildgrößen pro Kamera fehlt kein Bildanfang mehr, mit dem alten Wert fehlten an denselben Punkten bis zu 68 %. Auch in 30 Minuten Dauerlauf mit wechselnden Bildgrößen fehlt keiner. **[M]** (7.2)

### UVC-Modus und USB

Sechs Befunde. Alle sind behoben und auf der Platine nachgemessen (7.2):

| Nr. | Befund | Folge | Nachweis des Fehlers |
|---|---|---|---|
| **U10** (neu) | Der USB-Treiber verliert unter Last die Sendefreigabe eines Endpunkts | Die seriellen Antworten **oder der Videostream** bleiben stehen, bis der ESP neu startet | Mit Kommandos bei laufendem Stream 6 Ausfälle in 50 s **[M]** |
| U1 | Der LED-Fehlerzustand rastet ein, eine gelungene Kamera-Recovery hebt ihn nicht auf | IR-Beleuchtung blinkt bis zum Neustart des ESP (50 % / aus), obwohl die Kamera wieder läuft | Mit Test-Haken ausgelöst **[M]** |
| U2 | Nach einem USB-Suspend-Ereignis ohne Resume bleibt die Firmware „suspendiert" | Der Stream steht bis zum nächsten Stream-Start, die seriellen Antworten bleiben aus | Mit nachgestelltem Ereignis ausgelöst **[M]** |
| U3 | Der Kameratreiber ruft sich bei jedem Bild ohne JPEG-Ende selbst auf | Nach etwa 2 s solcher Bilder läuft der Stack des UVC-Tasks über, der ESP startet neu | Auf der Platine ausgelöst **[M]** |
| **U11** (neu) | Bei eingeschaltetem Debug-Log läuft der Stack der Log-Task über, sobald das Log gewachsen ist | Der ESP startet neu (Panic) | Dreimal aufgetreten **[M]** |
| **U12** (neu) | Bei eingeschaltetem Debug-Log kostete jede Log-Zeile die aufrufende Task rund 1 kB Stack | Der TinyUSB-Task hatte beim Stream-Start noch 680 Byte Reserve | Gemessen **[M]** |

U10 ist der wichtigste: Er erklärt die ausbleibenden Antworten aus 5.3, und er kann im Labor einen stehenden Stream erzeugen, der wie ein ESD-Schaden aussieht. Jede Statusabfrage während des Streams ist eine Gelegenheit dafür.

### Stand der Umsetzung

- **Umgesetzt, geprüft und committet:** Stufe 1 (echte XCLK, Zähler, Werkzeug), S1 bis S4, U10 bis U12 und eine Aufzeichnung, die nach einer Panic festhält, wo sie passiert ist.
- **Dazu seit der fünften Fassung:** Schritt 5, die Startphase ohne 26,67 MHz (7.3).
- **Schritt 6:** alle Konfigurationen und Dauerlauf erledigt (7.4), Version 1.3.0 eingetragen. Es fehlen nur die Release-Images; die baust du.

---

## 2. Was geprüft wurde

- **Taktpfad:** `boards/facefocusvr/*`, `main/Kconfig.projbuild`, `CameraManager.cpp`, die Projektkopie von `esp32-camera` (`esp_camera.c`, `cam_hal.c`, `target/esp32s3/ll_cam.c`, `target/xclk.c`, `sensors/ov3660.c`, `ov3660_settings.h`), dazu die Registerbeschreibung in ESP-IDF v5.4.2 (`lcd_cam_struct.h`) und die PLL-Wahl in `rtc_clk.c`.
- **UVC-Pfad:** `UVCStream.cpp`, `usb_device_uvc.c`, Deskriptoren und `tusb_config.h`, die TinyUSB-Videoklasse (`video_device.c`, 0.15.0~10), `usbd.c`, `dcd_dwc2.c`, CDC in `SerialManager_esp32s3.cpp` und `cdc_device.c`, Frame-Gate, Recovery, Zyklus, `LEDManager`, `StateManager`, `openiris_main.cpp`.
- **Auf Hardware (Rev.5, zwei OV3660 an face und eye_L, eine OV2640 an eye_R):** Bildperiode mit 1.2.4 und 1.3.3, zurückgelesene Taktregister, Flankenzähler an XCLK und VSYNC, Zähler für Bildgrößen und Übertragungszeiten, Sensorregister im laufenden Stream umgestellt (nur im Test-Build), Gegenprobe 1.2.4.
- **Seit der vierten Fassung dazu:** der Zugriff von `dcd_dwc2.c` auf Register, die sich alle Endpunkte teilen; `LogManager.cpp`; die Stackreserven der Tasks, auf der Platine gemessen; jede Änderung aus Abschnitt 7.2 mit einem Vorher-Nachher-Versuch.
- **Nicht geprüft:** WLAN-Pfad, Lüfter, andere Boards (außer wo sie denselben Fehler zeigen), Schaltplan und Layout.

Die Projektkopie von `esp32-camera` wich vom Original 2.0.15 nur in drei Dateien ab: `ov3660.c`, `ov3660_settings.h`, `target/xclk.c`. **[C]** Mit Stufe 1 kommen Zähler in `cam_hal.c` dazu.

---

## 3. Kamerataktung

### 3.1 Wie XCLK auf dem ESP32-S3 entsteht

- XCLK kommt aus dem LCD_CAM-Block, nicht aus LEDC. `target/xclk.c` wird für den S3 gar nicht übersetzt (`CMakeLists.txt:72-75`; im Build gibt es kein `xclk.c.obj`). **[C]**
- Quelle ist `PLL_F160M_CLK` mit festen 160 MHz (`cam_clk_sel = 3`; der Kommentar im Treiber „3: no clock" ist falsch, laut `lcd_cam_struct.h` ist 3 = PLL_F160M). Die PLL läuft immer mit 480 MHz, Power-Management ist aus. **[C]**
- Der Teiler ist ganzzahlig, der gebrochene Anteil steht auf 0:

  ```c
  LCD_CAM.cam_ctrl.cam_clkm_div_b   = 0;
  LCD_CAM.cam_ctrl.cam_clkm_div_a   = 0;
  LCD_CAM.cam_ctrl.cam_clkm_div_num = 160000000 / xclk_freq_hz;   // Ganzzahldivision
  ```

  So in `ll_cam.c:315-318` (Init) und in `ll_cam.c:594-602` (`xclk_timer_conf`, das `set_xclk` zur Laufzeit aufruft). **[C]**
- Erreichbar sind deshalb nur 160 MHz / N: 32,000 · 26,667 · 22,857 · 20,000 · 17,778 · 16,000 MHz …

### 3.2 Wunschwert und echte Frequenz

| Angefordert | Teiler N | Echt | Abweichung |
|---|---|---|---|
| 16 MHz | 10 | 16,000 MHz | 0 |
| 17 MHz | 9 | 17,778 MHz | +4,6 % |
| 18–19 MHz | 8 | 20,000 MHz | +11 % / +5 % |
| **20 MHz** | 8 | **20,000 MHz** | **0** |
| 21–22 MHz | 7 | 22,857 MHz | +8,8 % / +3,9 % |
| **23 MHz** | 6 | **26,667 MHz** | **+15,9 %** |
| 24–26 MHz | 6 | 26,667 MHz | +11 % … +2,6 % |
| **27 MHz** | 5 | **32,000 MHz** | **+18,5 %** |
| 28–32 MHz | 5 | 32,000 MHz | |

Die Zeile 27 MHz ist das alte EMV-Problem. Laut Release-Text wurde die OV3660 später „von 27 auf 20 MHz" gesenkt; real war das ein Schritt von 32 auf 20 MHz.

### 3.3 Was die FFVR-Konfiguration real ergibt

Dieser Abschnitt beschreibt den Stand vor Schritt 5 (bis `937d336`). Seit `47c43fe` ist der Boot-Wert 20 MHz, und für die OV3660 entfallen die Phasen A und B (7.3).

Konfiguration aller drei Boards bis dahin (`boards/facefocusvr/*:58-60`): Boot 23 MHz, OV2640-Override 23 MHz, OV3660-Override 20 MHz.

Ablauf bei **jedem** Kamerastart, also beim Boot und in jeder Recovery, weil `runCycle()` wieder `setupCamera()` aufruft (`CameraCycle.cpp:412-413`):

| Phase | Dauer | XCLK echt | Firmware glaubt | Sensor |
|---|---|---|---|---|
| A: `esp_camera_init()` | **0,27 bis 0,29 s [M]** | **26,667 MHz [M]** | 23 MHz | Reset und Grundregister; in den letzten 20 ms PLL mit Multiplikator 17: SYSCLK 56,7 MHz, PCLK 11,3 MHz |
| B: nach `set_xclk(20)`, 100 ms Wartezeit und Profil | **0,16 s [M]** | 20,000 MHz | 20 MHz | noch Multiplikator 17: SYSCLK 42,5 MHz, PCLK 8,5 MHz |
| C: Dauerbetrieb | – | **20,000 MHz** | 20 MHz | Multiplikator 20: VCO 200 MHz, **SYSCLK 50,0 MHz, PCLK 10,0 MHz** |

- **Am Pin gemessen** (Flankenzähler im Test-Build, face, ein `recover_camera` mit `reinit` im UVC-Modus, 10-ms-Fenster) **[M]**:

  | Zeit seit Start der Aufzeichnung | Frequenz am XCLK-Pin | Teiler |
  |---|---|---|
  | 0 bis 100 ms | 19,99 bis 20,00 MHz | 8 |
  | 110 bis 270 ms | 0 (Pin geparkt, Treiber unten) | 8 |
  | 280 bis 550 ms | **26,64 bis 26,69 MHz** | **6** |
  | ab 560 ms | 19,98 bis 20,01 MHz | 8 |

- **Dauern aus den Zeitstempeln des Logs** (face, 1.3.3, Setup-Modus, `reinit` und `power_cycle`): von „DMA Channel" (Takt an) bis „applied XCLK override" 287 und 288 ms, von dort bis „Setting up camera sensor done" 156 ms. **[M]** Der Boot nimmt denselben Code.
- **Das Log zeigt den Irrtum selbst.** In Phase A schreibt der Sensortreiber „Calculated VCO: 195500000 Hz, SYSCLK: 48875000 Hz, PCLK: 9775000 Hz". Das ist für 23 MHz gerechnet; real liegt alles um den Faktor 26,667 / 23 höher. **[M]** Log, **[C]** Faktor
- **Sensor-Formeln** aus `ov3660.c:128-148` und `:411-444`: Vorteiler 2, VCO = XCLK × Multiplikator / 2, SYSCLK = VCO / 4, PCLK = VCO / 20. In Phase A liegt der PLL-Eingang bei 13,3 MHz; der Treiberkommentar nennt 13,5 MHz als Grenze.
- **Dauerzustand C:** Bildrate 50 MHz / (2044 × 783) = **31,241 Bilder/s**, Zeilenfrequenz 24,5 kHz.

### 3.4 Messung im Dauerbetrieb

**Methode.** Die Bildrate der OV3660 ist SYSCLK / (HTS × VTS). Bei 320×320 sind HTS = 2044 und VTS = 783 (`ov3660_settings.h:18`, `ov3660.c:385-387`). SYSCLK hängt fest an XCLK. Die Bildperiode zeigt also, welchen Takt der Sensor wirklich bekommt. Jeden Stream 30 s lang mit OpenCV (DirectShow) gelesen, Ankunftszeit jedes Bildes notiert, 3 s Vorlauf verworfen.

**Erwartung je Hypothese:**

| XCLK echt | PLL-Multiplikator | Bildperiode | Bildrate |
|---|---|---|---|
| 20,000 MHz | 20 (Soll) | **32,009 ms** | 31,241 /s |
| 26,667 MHz | 17 (Umschaltung hätte nicht stattgefunden) | 28,243 ms | 35,407 /s |
| 26,667 MHz | 20 (Teiler falsch, Firmware glaubt 20) | 24,007 ms | 41,655 /s |
| 22,857 MHz | 20 | 28,008 ms | 35,704 /s |

**Ergebnis**, jede Kamera einzeln **[M]**:

| Kamera | 1.2.4: Bildperiode gemittelt | 1.3.3: Bildperiode | Median des Bildabstands |
|---|---|---|---|
| eye_R | 32,0096 ms | Mittelwert wegen Bildverlusten (B1) nicht verwertbar | 32,01 ms |
| face | 32,0099 ms | 32,0099 ms | 32,01 ms |
| eye_L | 32,0093 ms | 32,0089 ms | 32,01 ms |

- Abweichung vom Sollwert 32,0090 ms: höchstens 28 ppm. Das liegt in der Toleranz von Quarz und PC-Uhr.
- Rückgerechnet: XCLK = 19,9995 bis 20,0001 MHz.
- Die Zuordnung der Streams zu den ESPs habe ich erst mit 1.3.3 bestimmt (Abschnitt 5) und für die 1.2.4-Spalte übernommen.
- Die anderen Hypothesen lägen 12 bis 25 % daneben und sind damit ausgeschlossen.
- Der Taktpfad ist zwischen 1.2.4 und `HEAD` unverändert (`ll_cam.c`, PLL-Logik in `ov3660.c`, die drei Frequenzwerte). **[C]** Die Messung bestätigt das.

**Zweiter und dritter Beleg, aus der Firmware selbst** (`get_camera_clock`, Stufe 1) **[M]**:

| Board | angefordert | echt | Quelle / Teiler | Sensor |
|---|---|---|---|---|
| face, eye_L (OV3660) | 20,000 MHz | 20,000 MHz | 160 MHz / 8 | Register 0x303a–0x303d, 0x3824, 0x460c = 00 14 21 20 0a 22: VCO 200 MHz, SYSCLK 50 MHz, PCLK 10 MHz; 2044 × 783, Bildperiode 32,009 ms |
| eye_R (OV2640) | 23,000 MHz | **26,667 MHz** | 160 MHz / 6 | CLKRC 0x00: interner Takt 26,67 MHz; 66,65 Bilder/s am VSYNC |

Der XCLK-Pin ist getrieben, Treiberstärke 0. Der Flankenzähler am Pin bestätigt die 20 MHz und zeigt die Phasen A und B (3.3).

### 3.5 Befunde zur Taktung

**T1 – „23 MHz" gibt es physikalisch nicht (mittel).**
Jeder Kamerastart beginnt mit 0,27 bis 0,29 s bei 26,67 MHz. Für eine Emissionsmessung im eingeschwungenen Betrieb ist das ohne Bedeutung. Es zählt, wenn das Labor über Einschalten, Neustart oder Recovery hinweg mit Max-Hold misst.
Dazu gehört: Scheitert der Init, bleibt XCLK aktiv. `esp_camera_deinit()` schaltet den Takt auf dem S3 nicht ab (`esp_camera.c:93-95`), und nach einem gescheiterten Zyklus wird nicht geparkt (`CameraCycle.cpp:453-458`). Eine Kamera im Zustand `failed` bekommt dauerhaft 26,67 MHz (Init gescheitert) oder 20 MHz (erstes Bild gescheitert). **[C]**
Die im Feld bewährte Folge ist real „26,67 MHz → 20,00 MHz", nicht „23 → 20". Das ist der Ausgangspunkt für die Versuchsreihe in Abschnitt 7.3.
**Behoben mit Schritt 5 (7.3):** Der Kamerastart einer OV3660 läuft jetzt von Anfang an mit 20,00 MHz. Dass der Takt nach einem gescheiterten Init anbleibt, ist unverändert; er hat dann aber ebenfalls 20 MHz.

**T2 – OV2640 an FFVR läuft dauerhaft mit 26,67 MHz (Kenntnisnahme).**
Override 23 MHz = Boot 23 MHz, also der Zweig „XCLK already at 23000000 Hz, no switch needed" (`CameraManager.cpp:342-348`). Das Log meldet 23 MHz, real sind es 26,67 MHz. **[C]**, an eye_R gemessen **[M]**
Nach deiner Antwort gibt es wenige Feldgeräte mit OV2640, geprüft wird nur die OV3660, die OV2640 muss weiter funktionieren. Folge für den Plan: Die echte Frequenz und der Ablauf der OV2640 bleiben, wie sie sind. Geändert wird nur, was Log und Doku darüber sagen.

**T3 – Nichts schützt vor einer Wiederholung (hoch, als Prozessrisiko).**
- `CAMERA_USB_XCLK_FREQ` nimmt jeden Wert von 1 bis 40 MHz an (`main/Kconfig.projbuild:73-82`).
- Der Hilfetext sagt „FaceFocusVR boots at 23 MHz".
- Das Log schreibt den Wunschwert („applied XCLK override 20000000 Hz").
- Der Sensortreiber rechnet seine PLL mit dem Wunschwert.
- Kein Befehl gibt die echte Frequenz aus.

Wer morgen 24 MHz einträgt, bekommt 26,67 MHz und merkt es erst im Labor. **[C]**

Stand jetzt: Die letzten beiden Punkte sind mit Stufe 1 erledigt (`get_camera_clock`, Log-Zeile „XCLK asked … Hz, real … Hz"). Der Hilfetext mit der Rundungsregel ist mit Schritt 5 dazugekommen.

**T4 – Die XTAL-Änderung in `xclk.c` wirkt auf FFVR nicht (niedrig).**
`xclk.c:32-50` wählt den Quarz als LEDC-Quelle. Die Datei gehört auf dem S3 nicht zum Build. `UPSTREAM_ANGLEICHUNG_PLAN.md` führt „XCLK aus XTAL" als Eigenschaft der Kopie (Zeilen 224 und 450). Für alle S3-Boards trifft das nicht zu: XCLK kommt dort aus der PLL. **[C]**

**T5 – Die XCLK-Treiberstärke greift beim ersten Start spät (niedrig).**
`gpio_set_drive_capability(…, GPIO_DRIVE_CAP_0)` steht am Ende von `setupCamera()` (`CameraManager.cpp:404-405`). Beim ersten Start nach einem ESP-Reset laufen die Phasen A und B deshalb mit Standard-Treiberstärke, und nach einem gescheiterten Init wird sie nie gesetzt. Spätere Neustarts behalten den Wert. **[C]**

**T6 – Zwei Fallen bei künftigen Werten (Hinweis).**
- Genau 16 000 000 Hz als Init-Wert schaltet den Treiber in einen anderen DMA-Modus (`cam_hal.c:371`).
- `set_xclk` nimmt nur ganze MHz an. Ein Wert wie 26,67 MHz lässt sich als Override gar nicht ausdrücken.

**T7 – Andere Boards (nicht FFVR, nur zur Kenntnis).**
`project_babble` und `seed_studio/xiao_esp32s3` setzen für die OV3660 27 MHz und laufen damit real mit 32 MHz. `venti_N8R8` ohne Override bleibt auf 26,67 MHz.

### 3.6 Taktinventar im Dauerbetrieb (für das Prüfprotokoll)

| Quelle | Frequenz | Beleg |
|---|---|---|
| XCLK (GPIO10) | 20,000 MHz | **[M]** indirekt |
| OV3660 VCO / SYSCLK / PCLK | 200 / 50 / 10 MHz | **[A]** Treiberformel; SYSCLK über die Bildrate **[M]** |
| Bild / Zeile | 31,24 Hz / 24,5 kHz | **[M]** / **[A]** |
| Quarz, PLL, CPU, APB | 40 / 480 / 240 / 80 MHz | **[C]** sdkconfig |
| Flash (QIO) und PSRAM (Octal) | je 80 MHz | **[C]** |
| USB Full Speed | 12 Mbit/s | **[C]** |
| IR-LED-PWM, Lüfter-PWM (nur eye_R) | 20 kHz, 25 kHz auf Rev.5 | **[C]** |
| SCCB | 100 kHz, nur beim Konfigurieren | **[C]** |

XCLK, Sensor-PLL, Flash und PSRAM liegen alle auf einem 10-MHz-Raster und hängen am selben Quarz. Ihre Oberwellen fallen bei 40, 80, 120, 160, 200 und 240 MHz zusammen und sind phasenstarr. **[A]**

**Treiberstärken** (ab 1.2.5): XCLK-Pad `GPIO_DRIVE_CAP_0`, DVP-Ausgänge der OV3660 auf 1× (`0x302c = 0x03`). **[C]**

---

## 4. UVC-Modus: Befunde aus dem Code

**U1 – LED-Fehlerzustand rastet ein (hoch).**
- **Wo:** `LEDManager.cpp:135-136` verlässt einen Fehlerzustand nie. `CameraManager.cpp:284-291` sendet `Camera_Error` bei jedem gescheiterten `esp_camera_init()`, auch innerhalb einer Recovery. `StateManager.cpp:47-51` macht daraus den LED-Zustand `CameraError`. `Camera_Success` setzt nichts zurück. Der Code zum Wiederherstellen der Helligkeit (`LEDManager.cpp:163-172`) ist unerreichbar.
- **Wirkung auf FFVR:** Mit `CONFIG_LED_EXTERNAL_AS_DEBUG=y` spiegelt die IR-Beleuchtung das Fehlermuster: 300 ms an mit 50 %, 300 ms aus, 300 ms an, 700 ms aus (`LEDManager.cpp:186-195`). Das bleibt bis zum Neustart des ESP.
- **Auslöser:** (a) Der Init scheitert beim Boot und `boot_failure` holt die Kamera zurück. (b) In einer Recovery scheitert ein Init, etwa durch einen SCCB-NACK, und ein späterer Versuch gelingt. Dass NACKs auf dieser Platine vorkommen, zeigt B2.
- **Folge im ESD-Test:** Die Zähler melden eine gelungene Recovery, das Bild ist aber dunkel und flackert.
- **Beleg:** **[C]**, und auf der Platine mit einem Test-Haken ausgelöst, der den nächsten Kamerastart scheitern lässt. **[M]** (7.2) Ein Init, der nur am ersten Bild scheitert, sendet kein `Camera_Error` und löst U1 nicht aus.
- **Entschieden:** `CONFIG_LED_EXTERNAL_AS_DEBUG` bleibt, das Blinken bei einem echten Kameraausfall hat sich bewährt. Behoben ist nur das Einrasten: Die IR-LED blinkt, solange die Kamera ausgefallen ist, und kehrt auf den eingestellten Wert zurück, sobald ein Kamerastart gelingt (S3, 7.2).

**U2 – Suspend ohne ordentliches Resume legt Stream und serielle Antworten still (hoch, mit nachgestelltem Ereignis nachgewiesen, behoben).**
- **Wo:** `tud_suspend_cb` ruft bei laufendem Stream `camera_stop_cb` (`usb_device_uvc.c:106-121`), das setzt `s_stopping` (`UVCStream.cpp:151-168`). Zurückgesetzt wird es nur in `camera_start_cb` (`UVCStream.cpp:144`), also bei einem neuen Commit des Hosts. `tud_resume_cb` loggt nur (`usb_device_uvc.c:124-127`).
- **Auslöser:** Der Bus ist länger als 3 ms still und läuft dann weiter, ohne dass der Host neu verhandelt. Im Normalbetrieb habe ich dafür keinen Fall gefunden: Schließt eine App die Kamera oder schläft der PC, verhandelt der Host vor dem nächsten Stream neu. Ein gestörter Hub-Port im ESD-Test kann es auslösen.
- **Folge:** `camera_fb_get_cb` liefert nichts mehr (`UVCStream.cpp:181-185`). Der Stream steht, bis die Host-Anwendung ihn schließt und neu öffnet. Die Recovery merkt nichts, weil kein Bild mehr angefordert wird. Der UVC-Task schreibt alle 30 ms eine Fehlerzeile.
- **Zweite Folge:** Der USB-Stack selbst bleibt im Zustand „suspendiert" und sendet dann auch keine seriellen Antworten mehr (`cdc_device.c:186`), bis ein Resume-Signal oder ein Bus-Reset kommt.
- **Beleg:** **[C]**, und mit einem per Test-Haken erzeugten Suspend-Ereignis auf der Platine nachgestellt: Antworten tot, Stream steht. **[M]** (7.2)
- **Korrektur zur dritten Fassung:** Die in 5.3 beobachteten ausbleibenden Antworten kamen nicht von hier. Das Merkmal „suspendiert" war dabei nicht gesetzt; die Ursache ist U10. Ein echtes Suspend-Ereignis im Betrieb habe ich auf der Platine nie gesehen (Zähler `usb.suspends` blieb in allen Läufen 0).
- **Behoben (S2):** Nach einem Suspend-Ereignis wartet die Firmware auf das nächste Start-of-Frame des Busses. Kommt es, läuft der Bus, und Stack und Stream machen weiter.

**U3 – Rekursion im Kameratreiber bei Bildern ohne JPEG-Ende (hoch, auf der Platine ausgelöst, behoben).**
- **Wo:** `cam_hal.c:507`, `return cam_take(timeout - ticks_spent); //recurse!!!!`. Im gebauten Code ist das ein echter Selbstaufruf mit 48 Byte Stack je Ebene (Disassembly von `cam_hal.c.obj`: `entry a1, 48`, `call8 cam_take`). **[C]**
- **Auslöser:** Bilder mit JPEG-Anfang, aber ohne Ende. Sicher entsteht das, wenn ein Bild größer als der Puffer von 51 200 Byte wird („FB-OVF"), zum Beispiel durch ein verstelltes Sensorregister. Denkbar ist es auch bei Störungen auf VSYNC, die Bilder abschneiden.
- **Folge:** Jedes solche Bild legt eine Ebene auf den Stack, bis wieder ein gültiges Bild kommt oder 4 s um sind. In 4 s sind das bis zu 125 Ebenen, also 6 kB. Der UVC-Task hat 4096 Byte (`usb_device_uvc.c:309`), der Kamera-Task 6144 Byte (`CameraCycle.cpp:42`). Hält der Zustand etwa 1,5 bis 2 s an, läuft der Stack über; der ESP meldet eine Panic und startet neu. **[A]** (Grundlast der Tasks geschätzt)
- **Einordnung:** Der Neustart heilt den Zustand, kostet aber die USB-Verbindung. Die vorgesehene Recovery braucht 0,65 bis 1,2 s und lässt den Stream offen. Neuere Versionen von `esp32-camera` haben an der Stelle eine Schleife.
- **Auf der Platine ausgelöst:** Bilder über 51 200 Byte erzwungen (Ausgabegröße 768×768, beste JPEG-Qualität). Mit der Rekursion meldet der ESP nach etwa 2,5 s und rund 45 Bildern ohne JPEG-Ende „stack overflow in task UVC" und startet neu. **[M]** Die Abschätzung oben war also eher vorsichtig.
- **Behoben (S4):** Schleife statt Selbstaufruf, mit denselben Zeitregeln. Im selben Versuch läuft der ESP weiter, und die Kamera-Recovery holt die Kamera zurück (7.2).

**U4 – Nach gescheiterter Boot-Recovery kein weiterer Versuch (niedrig bis mittel).**
Scheitern beide Versuche von `boot_failure`, startet UVC nicht (`openiris_main.cpp:336-342`). Das Gerät bleibt als USB-Serial-JTAG sichtbar und versucht es nie wieder; `frame_timeout` gibt es ohne Stream nicht. Bis zum Aus- und Einschalten fehlt diese Kamera. **[C]** Das ist eine bewusste Grenze des Entwurfs. Sie steht hier, weil sie im ESD-Test als „Kamera dauerhaft weg" erscheinen kann.

**U5 – Der Rückgabewert von `tud_video_n_frame_xfer` wird ignoriert, das Warten hat kein Zeitlimit (niedrig).**
`usb_device_uvc.c:219-220` setzt `tx_busy`, ohne zu prüfen, ob die Übertragung angenommen wurde; `:172-181` wartet danach unbegrenzt. Den Fall „Stream schließen und neu öffnen" habe ich durchgespielt: Er heilt sich selbst und kostet ein Bild, sobald der Host wieder liest. **[C]**

**U6 – Der Deskriptor meldet 60 Bilder/s, der Sensor liefert 31,24 (niedrig).**
`usb_descriptors.c:94-96` mit `CONFIG_UVC_CAM1_FRAMERATE=60`. Windows und OpenCV stört das nicht. **[C]**

**U7 – SCCB-Lesefehler liefern ein zufälliges Byte (niedrig, auf Hardware gesehen).**
`sccb-ng.c:273-290` gibt bei einem Fehler den nicht initialisierten Puffer zurück. Die Lesen-Ändern-Schreiben-Helfer in `ov3660.c` schreiben dann einen Zufallswert ins Register. Das betrifft nur die Konfigurationsfenster (Start, Recovery, Stream-Start). **[C]** In B2 ist genau das passiert, dort zum Glück bei einer reinen Statusabfrage. **[M]**

**U8 – Aufräumpunkte (kosmetisch).**
- `UVCStream.cpp:252-257` belegt 200 kB. Seit der Übertragung ohne Kopie dient der Puffer nur noch als Größengrenze.
- `CameraManager::loadConfigData()` wird nirgends aufgerufen.
- `parkPins()` erzeugt bei jeder Recovery 17 Log-Zeilen des GPIO-Treibers. Im Setup-Modus kosten sie etwa 150 ms der Lücke von 0,65 s. **[M]**

**U9 – Ein Stream, der nur noch stottert, wird nicht erkannt (mittel für die Auswertung).**
`frame_timeout` löst erst aus, wenn 4 bis 8 s lang gar kein Bild kommt. Ein Stream mit 5 Bildern/s (B1) läuft ohne Meldung, ohne Zähler und ohne Recovery weiter. **[C]** und **[M]** Die Zähler aus Stufe 1 zeigen den Zustand jetzt an; die häufigste Ursache ist der Befund aus 5.1.

**U10 – Der USB-Treiber verliert die Sendefreigabe eines Endpunkts (hoch, auf der Platine reproduziert, behoben).**
- **Wo:** `dcd_dwc2.c` aus TinyUSB 0.15.0~10 (verwaltete Komponente). Das Register `DIEPEMPMSK` gibt je IN-Endpunkt den Interrupt „Sende-FIFO leer" frei; in diesem Interrupt lädt der Treiber die Daten in den FIFO. `edpt_schedule_packets` setzt das Bit durch Lesen, Ändern und Zurückschreiben (`:257`), und zwar in der Task, die die Übertragung startet. Der Interrupt löscht es auf dieselbe Art (`:1284`). Geschützt ist das nicht. **[C]**
- **Warum es schiefgeht:** TinyUSB-Task, UVC-Task und die Task der seriellen Befehle sind an keinen Kern gebunden (`CONFIG_UVC_TINYUSB_TASK_CORE=-1`, `CONFIG_UVC_CAM1_TASK_CORE=-1`, `xTaskCreate` in `openiris_main.cpp:226`). Auf zwei Kernen laufen diese Zugriffe wirklich gleichzeitig. Schreibt eine Seite ihren alten Registerstand zurück, ist das Bit der anderen weg. **[C]**
- **Folge:** Der betroffene Endpunkt ist aktiv und hat 64 Byte anstehen, aber sein FIFO bleibt leer und der Stack führt ihn für immer als belegt.
  - Trifft es den seriellen Endpunkt: Befehle werden ausgeführt, Antworten kommen nicht mehr.
  - Trifft es den Video-Endpunkt: **Der Stream steht**, auch nach Schließen und Neuöffnen, bis der ESP neu startet. Die Kamera-Recovery greift nicht, weil die Kamera in Ordnung ist.
- **Auslöser:** Video und serielle Antworten zur selben Zeit. Jeder Befehl bei laufendem Stream ist eine Gelegenheit. Im Normalbetrieb ist das selten, im Labor mit regelmäßiger Statusabfrage nicht.
- **Beleg:** Registerbild des hängenden Endpunkts und Statistik in 5.3. **[M]**
- **Behoben:** `components/usb_device_uvc/usb_dcd_guard.c` legt eine gemeinsame Sperre um den USB-Interrupt und um den Start jeder Übertragung. TinyUSB wird dafür nicht verändert: Die betroffenen Funktionen werden beim Linken umgeleitet (`-Wl,--wrap`), weil eine verwaltete Komponente nicht bearbeitet werden darf. Ob neuere TinyUSB-Versionen den Fehler selbst beheben, habe ich nicht geprüft. **[A]**

**U11 – Stack-Überlauf der Log-Task bei eingeschaltetem Debug-Log (hoch für das Labor, auf der Platine aufgetreten, behoben).**
- **Wo:** `LogManager.cpp`. Die Task `LogFlush` schreibt alle 10 s die gesammelten WARN- und ERROR-Zeilen ins Flash (SPIFFS). Sie hatte 3072 Byte Stack.
- **Gemessen:** Ein normaler Schreibvorgang braucht 2856 Byte. Muss das Dateisystem vorher Platz schaffen, sind es bis 3208 Byte. **[M]**
- **Folge:** Panic „stack overflow in task LogFlush", der ESP startet neu. Aufgetreten nach 63 und nach 64 Kamera-Neustarts in Folge und einmal auf face kurz nach dem Flashen. **[M]**
- **Bedeutung:** Das Debug-Log ist ab Werk aus, Feldgeräte sind nicht betroffen. Im Labor wird es eingeschaltet, und viele Recoveries füllen es. Der Neustart sähe dort wie eine Folge der Störung aus.
- **Dazu gehörte:** Während eines Kamera-Neustarts schrieb der UVC-Task alle 30 ms „Failed to capture picture", rund 30 Fehlerzeilen je Neustart. Das füllte das Log und verdrängte die Zeilen, auf die es ankommt.
- **Behoben:** 6144 Byte Stack; die Meldung kommt einmal je Ausfall.

**U12 – Das Debug-Log kostete jede Task rund 1 kB Stack je Log-Zeile (mittel, gemessen, behoben).**
- **Wo:** `LogManager::logHook` formatierte jede Zeile, auch INFO, in Puffer auf dem Stack des Aufrufers, nur um ihre Stufe zu erkennen.
- **Gemessen** (geringste freie Stackmenge seit dem Boot, Debug-Log an) **[M]**:

  | Task | Stack | frei, vorher | frei, jetzt |
  |---|---|---|---|
  | TinyUSB (führt beim Stream-Start die Sensor-Konfiguration aus) | 4096, jetzt 6144 | **680** | 3576 |
  | UVC | 4096 | 1012 | 3092 (1780 nach dem Versuch zu U3) |
  | LogFlush | 3072, jetzt 6144 | Überlauf | 2936 |
  | Serielle Befehle | 6144 | 1456 | 1488 |
  | LED | 2048 | – | 1244 |

- **Behoben:** Die Stufe steht schon im Formatstring. Zeilen, die nicht gespeichert werden, kehren jetzt zurück, bevor etwas formatiert wird; gespeicherte Zeilen werden einmal formatiert. Der TinyUSB-Task hat 6144 Byte.
- **Lehre daraus:** Die erste Fassung von S3 rief in der LED-Task eine Funktion mit Log-Zeile auf und lief damit selbst in einen Stack-Überlauf. Gefunden hat das die neue Panic-Aufzeichnung (5.5).

### Geprüft, ohne Befund

- Deskriptor-Auswahl 320×320 / 240×240 nach erkanntem Sensor.
- Nutzlastgröße: auf den Endpunktpuffer (64 Byte) begrenzt, kein Überlauf in `ep_buf`.
- Doppelte Rückgabe eines Bildes: fängt das Frame-Gate ab.
- Stream schließen und neu öffnen mit hängender Übertragung: heilt sich selbst.
- Kamera-Recovery mit hängendem Bild: Das Gate nimmt es nach 500 ms zurück. Der danach verwaiste Zeiger in TinyUSB wird vor jeder neuen Übertragung gelöscht.
- `get_uvc_device_name()` gibt keinen Zeiger auf ein temporäres Objekt zurück.
- CDC-Antworten der im UVC-Modus nutzbaren Befehle bleiben unter der FIFO-Größe von 4096 Byte. **[A]**
- Recovery auf 1.3.3: `reinit` im laufenden Stream 647 bis 680 ms auf allen drei ESPs, Stream-Lücke 0,66 bis 0,69 s, ohne Neuöffnen. `power_cycle` im Setup-Modus (face) 1193 ms mit „rail collapsed". **[M]**

---

## 5. Beobachtungen auf der Platine

Seit deinem Umbau sitzt an eye_R eine OV2640; face und eye_L haben je eine OV3660. Die Zuordnung der Streams zu den ESPs (anfangs OpenCV-Index 0 = eye_R, 1 = face, 2 = eye_L) gilt nur, solange keine weiteren Kameras am Rechner hängen. Seit dein VR-Set dazukam, ermitteln die Skripte sie aus dem Gerätepfad und der USB-Seriennummer (Abschnitt 6).

### 5.1 Die OV3660 lässt Bildwechsel-Impulse aus (B1)

**Was man sieht.** Der Stream einer OV3660 stockt phasenweise. In den Zählern der Firmware zeigt sich das so: einzelne Bilder sind ein Vielfaches der normalen Größe (bis 46 kB statt 4 bis 7 kB), der Treiber zählt zu wenige Bildanfänge, die Anwendung wartet bis zu 0,37 s auf ein Bild, und gelegentlich läuft der Bildpuffer über („FB-OVF"). Der Kameratakt stimmt dabei; der Median des Bildabstands bleibt 32,0 ms. **[M]**

**Was dahinter steckt.** Mehrere JPEG-Bilder landen in einem Puffer, weil zwischen ihnen kein VSYNC-Impuls kam. Das hängt an der Bildgröße, also am Bildinhalt:

| Zustand (JPEG-Qualität / IR-LED) | kleinstes Bild | Lage zum Vielfachen von 1024 | fehlende Bildanfänge |
|---|---|---|---|
| 0x08 / 100 % (Produktwerte, zum Messzeitpunkt) | 6558 B | 6 × 1024 + 414 | 0,0 % |
| 0x08 / 60 % | 5929 B | Bilder liegen um 6144 | **37,5 %** |
| 0x08 / 30 % | 5231 B | 5 × 1024 + 111 | 0 % |
| 0x08 / 0 % | 3811 B | Bilder liegen um 4096 | 8,0 % |
| 0x0a / 100 % | 5831 bis 6017 B | bleibt unter 6144 | 0 % |
| 0x0e / 60 % | 4135 bis 4233 B | knapp über 4096 | 0,1 % |
| 0x10 / 30 % | 4013 B | Bilder liegen um 4096 | **53,0 %** |
| 0x06 / 60 % | 7123 B | Bilder liegen um 7168 | 5,3 % |

Die IR-LED diente hier nur dazu, die Szene heller oder dunkler und damit das JPEG größer oder kleiner zu machen. Betroffen sind Bilder, deren letzte 1024-Byte-Zeile fast voll ist; knapp über einer Grenze passiert nichts. **[M]**, die Deutung der Grenzlage **[A]**

**Belege, der Reihe nach:**

1. **Die Impulse fehlen am Pin, nicht im Treiber.** Ein Flankenzähler am VSYNC-Pin, der am Kameratreiber vorbei zählt, sieht in schlechten Phasen 231 bis 300 statt 313 Bildanfänge je 10 s. Der Treiber sieht dieselbe Zahl. **[M]**
2. **Es ist kein Pegel- oder Leitungsproblem.** Sensor-Ausgänge mit 1-facher und mit 4-facher Treiberstärke im Wechsel: 9,3 % gegen 9,1 % fehlende Bildanfänge. Die EMV-Maßnahme aus 1.2.5 ist also nicht beteiligt. **[M]**
3. **Es ist alt.** Mit 1.2.4 stockte der Stream der damaligen Kamera an eye_R genauso, bis auf 5 Bilder/s. **[M]**
4. **Der VSYNC-Modus des Sensors entscheidet.** Register `0x471D` im laufenden Stream zwischen 0x01 (heutiger Wert) und 0x02 gewechselt, je drei bis vier Durchgänge im Wechsel:

   | Zustand | `0x471D = 0x01` (heute) | `0x471D = 0x02` |
   |---|---|---|
   | schlechte Phase, Produktwerte | 11,5 % fehlen, „FB-OVF" 5 | 0 % |
   | Qualität 0x08, LED 60 % | 30,0 % fehlen, 21,3 Bilder/s | 0 %, 31,27 Bilder/s |
   | Qualität 0x10, LED 30 % | 55,4 % fehlen, 13,2 Bilder/s, „FB-OVF" 6 | 0 %, 31,26 Bilder/s |

   Mit 0x02 kam jedes Bild an, der Treiber verwarf keines, und die Bildgrößen hatten keine Ausreißer. **[M]**
5. **Auch der Ausgabemodus ohne Fülldaten hilft.** Register `0x4713` von 2 auf 3: 9,3 % gegen 0 % in drei Durchgängen. **[M]**
6. **Das Datenblatt passt dazu** (OV3660, Abschnitt 5.1 und Tabelle 5-2). Im Kompressionsmodus 2 hat jede Zeile feste Breite, die letzte wird mit Fülldaten aufgefüllt. `0x471D` Bit[1:0] wählt, wann der VSYNC-Impuls kommt: 01 am Ende des Bilds, 10 am Anfang. Ausgelesen auf der Platine: `0x4713 = 0x02`, `0x471D = 0x01`, Zeilenbreite `0x4602/03 = 1024`. Der Treiber setzt `0x471D` nie, es bleibt der Reset-Wert. **[M]**, **[C]**

Warum der Impuls am Bildende genau dann ausbleibt, wenn die letzte Zeile fast voll ist, steht nicht im Datenblatt. **[A]**

**Einordnung:**

- Das ist die Erklärung für die bekannte „Bildrate 27 bis 31 fps je nach Szene". Die Szene bestimmt die JPEG-Größe, die Größe bestimmt, wie oft Bilder verschmelzen.
- Der USB-Transport ist nicht die Ursache: Einzeln und zu dritt übertragen die ESPs rund 650 Byte je Millisekunde; ein Bild von 7 kB braucht 10 bis 13 ms. **[M]**
- Die frühere Kamera an eye_R zeigte dasselbe Muster. Ob ihr Flachbandkabel zusätzlich beiträgt, ist offen; der SCCB-NACK (5.2) spricht für einen Kabelanteil. **[A]**
- eye_L war in den ersten Messungen nicht betroffen, weil seine Bilder fern einer Grenze lagen. Im Sweep über viele Bildgrößen zeigt eye_L denselben Fehler, sogar stärker als face (7.2). Es ist also die Szene, kein Unterschied der Hardware. **[M]**
- Ein verschmolzener Puffer über 51 200 Byte wird abgeschnitten. Fehlt dann das JPEG-Ende, greift der Pfad aus U3.

**Nach der Änderung (S1):** Mit `0x471D = 0x02` fehlt an keinem der Messpunkte ein Bildanfang, und der Treiber verwirft nichts. Die Zahlen stehen in 7.2.

### 5.2 SCCB-NACK bei einem Kamera-Neustart (B2)

Ein `recover_camera` mit `reinit` auf eye_R, noch mit der früheren OV3660, schrieb ins Log **[M]**:

```
E i2c.master: I2C transaction unexpected nack detected
E sccb-ng: W [3406]=08 fail
W [CAMERA_CYCLE]: Camera reinit ok: … reinit ESP_OK, first frame yes
```

- Register 0x3406 wird an dieser Stelle nur gelesen (`ov3660.c:1071`, `init_status`). Der Lesefehler lieferte das Zufallsbyte 0x08 (U7), der Neustart galt als gelungen.
- face und eye_L hatten beim selben Test keinen NACK.
- Trifft ein solcher NACK einen Schreibzugriff im Reset oder beim Setzen der Auflösung, scheitert der Init. Dann greift U1.

### 5.3 Serielle Antworten bleiben aus, oder der Stream steht (B3, Ursache U10)

**Was zu sehen war.** Während einer Messreihe auf face kamen keine Antworten mehr über CDC. Der Stream lief weiter, Befehle wurden ausgeführt, die ESP hatte nicht neu gestartet, und ein blind gesendetes `restart_device` brachte alles zurück. Am 2026-10-03 trat dasselbe wieder auf, diesmal mit einem Test-Build, der den Zustand des USB-Controllers ausgeben kann. Kurz darauf blieb in einem anderen Lauf statt der Antworten der Videostream stehen.

**Was es war.** Registerbild des hängenden Endpunkts, einmal für den seriellen Endpunkt (EP2) und einmal für den Video-Endpunkt (EP3) **[M]**:

| | Antworten tot | Stream tot |
|---|---|---|
| Stack „suspendiert" | nein (`suspended=0`) | nein |
| Endpunkt | `ep2 in: ctl=80888040 tsiz=00080040 txfsts=00000010 busy=1` | `ep3 in: ctl=80c88040 tsiz=00080040 txfsts=00000010 busy=1` |
| `DIEPEMPMSK` | 0 | 0 |
| sonst | Antworten stauen sich im Sendepuffer (1540, dann 1963 Byte) | nach Neuöffnen der Kamera 1 Bild in 5,7 s an USB übergeben, keines kommt an |

So liest man es: `ctl` Bit 31 heißt Endpunkt aktiv. `tsiz` heißt ein Paket, 64 Byte, noch nicht geladen. `txfsts` heißt 16 Worte frei, der FIFO ist also leer. Der Interrupt, der ihn füllen würde, ist nicht freigegeben. Das ist das verlorene Bit aus U10.

Die Erklärung der dritten Fassung (Stack hält sich für suspendiert) war falsch: Das Merkmal war nicht gesetzt.

Die Daten kamen so heraus, obwohl die Antworten tot waren: Der Test-Befehl schreibt den Zustand zusätzlich als WARN-Zeilen. Nach einem blind gesendeten `restart_device` standen sie im dauerhaften Log.

**Wie oft.** Befehle im Dauerfeuer (rund 24 je Sekunde, vier verschiedene Abfragen im Wechsel) bei laufendem Stream, face, Rev.5 **[M]**:

| Firmware | Zeit unter Last | Befehle | Bilder | Ausfälle |
|---|---|---|---|---|
| ohne Sperre | 50 s | 777 | 692 | **6**: dreimal Antworten tot (nach 7, 14 und 7 s), dreimal Stream tot (nach 12, 4 und 6 s) |
| mit Sperre | 709 s | 16 764 | 21 798 | 0 |
| mit Sperre, Endstand | 600 s | 13 333 | 18 507 | 0 |

- Nach jedem Ausfall hat das Skript den ESP neu gestartet und weitergemacht; die 50 s sind die Summe der sechs Anläufe.
- Während des Laufs mit Sperre habe ich die beiden anderen ESPs am selben Hub geflasht. Das hat nichts ausgelöst.
- Vor diesen Läufen, als dein VR-Set noch nicht am Rechner hing, dauerte es bis zum Ausfall länger (einige hundert Befehle). Die Häufigkeit hängt am Timing des Hosts. **[M]** für die Beobachtung, **[A]** für die Deutung

**Für das Feld:** Schickt die PC-Software während des Streams keine Befehle, ist der Fehler selten. Wie oft die FFVR-Software das tut, habe ich nicht geprüft. **[A]**

### 5.4 OV2640 an eye_R (Funktionskontrolle)

240×240, 62,5 bis 62,7 Bilder/s am Host (das ist die Sendetaktung von 16 ms; der Sensor liefert 66,67 Bilder/s), JPEG 3,2 bis 4,2 kB je nach Szene. XCLK 26,67 MHz, Teiler 6. An ihrem Ablauf habe ich nichts geändert. **[M]**

Mit dem Endstand dieser Fassung wiederholt: unverändert. In 10 s meldet der Treiber 42 Bilder ohne freien Puffer; das ist der Unterschied zwischen Sensor- und Sendetakt und kein Fehler. **[M]**

### 5.5 Panics während der Tests

| Wo und wann | Meldung | Ursache | Stand |
|---|---|---|---|
| eye_L nach 63 und nach 64 Kamera-Neustarts in Folge; face kurz nach dem Flashen | `stack overflow in task LogFlush` | U11 | behoben; danach 150 Neustarts in Folge ohne Panic |
| face beim ersten Test von S3 | `stack overflow in task HandleLEDDispla` | meine erste Fassung von S3: Log-Zeile in der LED-Task (U12) | vor dem Commit behoben |
| eye_L, Vergleichs-Build mit der alten Rekursion | `stack overflow in task UVC` | U3, absichtlich ausgelöst | behoben (S4) |
| eye_L | `StoreProhibited` in `cameraTestFaultCommand` | Test-Befehl `crash`, absichtlich | – |

Die ersten LogFlush-Panics hinterließen nur „reset reason: panic". Daraus ist die Aufzeichnung `last_panic` entstanden (7.2); alle Meldungen dieser Tabelle stammen aus ihr. **[M]**

### 5.6 Host: Python-Prozesse, die sich nicht beenden lassen

Endet ein Testskript, während es eine Kamera über OpenCV (DirectShow) geöffnet hat, oder startet der ESP mitten im Stream neu, kann der Prozess mit einem Thread hängen bleiben. `taskkill /F` beendet ihn nicht. Solche Prozesse verschwinden mit dem nächsten Neustart von Windows. Die Kamera bleibt für andere Programme nutzbar. Gibt das Skript die Kamera vor dem Ende frei, passiert es nicht. Das ist ein Verhalten von Windows, kein Befund der Firmware. **[M]** für die Beobachtung

Stand 2026-10-04, 14:30: Die fünf Prozesse aus der Nacht sind weg. Einer ist neu dazugekommen (`python.exe`, PID 44516). Ich hatte eye_L abgefragt, während ein Testskript denselben Port benutzte; das Skript brach mit „Zugriff verweigert" ab, ohne die Kamera freizugeben. Seitdem fängt das Skript diesen Fall ab, und ich frage einen ESP nicht mehr ab, solange ein Lauf auf ihm läuft.

### 5.7 Ein Kamerastart scheitert an fehlendem Speicher (B4)

**Was zu sehen war.** In den Läufen zu Schritt 5 ist ein Kamera-Neustart gescheitert: eye_L, `power_cycle`, Boot-Wert 20 MHz, 146 s nach dem ESP-Start. Aus dem dauerhaften Log **[M]**:

```
W [CAMERA_CYCLE]: Camera power_cycle
E cam_hal: cam_dma_config(301): frame buffer malloc failed
E cam_hal: cam_config(390): cam_dma_config failed
E camera: Camera config failed with error 0xffffffff
E [CAMERA_MANAGER]: Camera initialization failed with error: ESP_FAIL
W [CAMERA_CYCLE]: Camera power_cycle reinit: rail collapsed (control 3109/3111 mV, end 434/442 mV), off 501 ms, reinit ESP_FAIL, first frame no, 1023 ms
E [CAMERA_RECOVERY]: Recovery failed at reinit: command, power_cycle, rail collapsed, 1023 ms
```

- Die Kamera war in Ordnung: Die Versorgung ist wie vorgesehen eingebrochen und wiedergekommen. Gescheitert ist der Treiber, bevor er den Sensor konfiguriert hat.
- Der nächste Neustart gut 5 s später gelang, ebenso alle 156 danach auf diesem ESP.
- `recover_camera` meldete `failed`; die IR-LED hat in dieser Zeit das Fehlermuster gezeigt (U1, S3).

**Was dahinter steckt.** Der Treiber holt bei jedem Start zwei Bildpuffer von je 51 200 Byte aus dem internen RAM (`CameraManager.cpp:173-174`, `cam_hal.c:284-301`). **[C]** Dafür braucht er zwei zusammenhängende freie Stücke dieser Größe. Auf face gemessen **[M]**:

| Zustand | interner Heap frei | größtes freies Stück |
|---|---|---|
| Kamera läuft | 125 kB | 31,7 kB |
| Kameratreiber abgebaut (Start mit Test-Haken gescheitert) | 275 kB | 147 kB |

Im Normalfall passen beide Puffer in das größte Stück. Belegt eine andere Task in der Lücke zwischen Abbau und Neustart Speicher an ungünstiger Stelle, passt der zweite nicht mehr. Welche Belegung es in diesem einen Fall war, habe ich nicht ermittelt. **[A]**

**Wie oft.** Einmal in rund 1100 Kamera-Neustarts dieses Tages; in den 334 Neustarts der Nacht davor nie. **[M]** Mit der Taktung hängt die Stelle im Code nicht zusammen: Der Speicher wird angefordert, bevor der Boot-Wert eine Rolle spielt. **[C]** Dass der eine Fall bei Boot-Wert 20 MHz auftrat, kann Zufall sein; ausschließen kann ich einen Zusammenhang mit einem Fall nicht. **[A]**

**Einordnung.** Nicht geändert, nur festgehalten. Für das Labor: Ein `Recovery failed at reinit` mit `frame buffer malloc failed` im Log ist kein Kameraschaden. Ob die automatische Recovery nach einem solchen Fehlstart von selbst einen weiteren Versuch macht, habe ich nicht geprüft.

### 5.8 Bei eingeschaltetem Debug-Log gehen im Takt der Schreibvorgänge Bilder verloren (B5)

**Was zu sehen war.** In den Neustart-Läufen zu Schritt 5 zählt der Treiber in manchen 2-s-Fenstern nach einem Neustart gestörte Bilder (`no_eoi`, `no_soi`, `no_buffer`). Die Kamera läuft dabei, der Takt stimmt, und am VSYNC-Pin fehlt kein Bildanfang. **[M]**

- **Es hängt nicht am Boot-Wert.** Mit 23, 20 und 19 MHz ist der Anteil betroffener Neustarts ähnlich (11 bis 20 %, Tabelle in 7.3).
- **Es kommt im 10-s-Raster.** Betroffen ist meist jeder fünfte Neustart, sonst jeder dritte oder achte. Ein Neustart-Zyklus des Skripts dauert 6,2 s; 3, 5 und 8 Zyklen sind 19, 31 und 50 s. Das Debug-Log schreibt alle 10 s ins Flash (`CONFIG_DEBUG_LOG_FLUSH_INTERVAL_MS`). Gestört ist also das Fenster, in das ein Schreibvorgang fällt.
- **Es wächst mit dem Log.** Nach frischem Flashen (leeres Dateisystem) sind auf face die ersten 63 Neustarts ohne ein gestörtes Bild, bei beiden Boot-Werten; danach sind es 1 bis 3 Bilder je Ereignis, nach 150 Neustarts 6. Auf eye_L ist es von Anfang an ein Bild je Ereignis und ab etwa 100 Neustarts sind es 2 bis 3. Im längsten Lauf (eye_L, rund 170 Neustarts im Log) waren es am Ende 8 bis 23 Bilder in einem Fenster; im schlechtesten kamen 40 statt 64 Bilder an.
- **Ohne Log-Zeilen passiert es nicht.** In 80 ESP-Neustarts mit anschließendem Stream kein gestörtes Bild, ebenso im Dauerlauf aus 7.2.

**Gegenprobe.** Derselbe Lauf auf face mit ausgeschaltetem Debug-Log, direkt nach dem Lauf, in dem zuletzt jeder fünfte Neustart betroffen war: 60 Neustarts, kein einziges gestörtes Bild. **[M]** Die gestörten Bilder kommen also vom Debug-Log.

**Deutung.** Das Schreiben ins Flash hält den Kameratreiber kurz an, und je voller das Dateisystem, desto länger dauert ein Schreibvorgang. **[A]**

**Für das Labor.** Das Debug-Log schreibt nur, wenn WARN- oder ERROR-Zeilen anfallen, also gerade dann, wenn etwas passiert. Einzelne gestörte Bilder kurz nach einer Recovery oder einer Fehlermeldung können deshalb vom Log selbst kommen und nicht von der Störung. Die Zähler `no_eoi`, `no_soi` und `no_buffer` sind in dieser Lage mit Vorsicht zu lesen; `recovery`, `reset_reason`, `last_panic` und `usb` sind davon nicht betroffen.

---

## 6. Zustand der Testplatine (Rev.5)

| Rolle | USB-Seriennummer | Sensor | LED |
|---|---|---|---|
| facefocusvr_face | `907069F87650` | OV3660 | 100 % |
| facefocusvr_eye_l | `907069F877A8` | OV3660 | 75 % |
| facefocusvr_eye_r | `907069F876B0` | OV2640 | 75 % |

- **Alle drei ESPs der Rev.5 (2026-10-04, 21:52):** Produkt-Builds des Stands `47c43fe`, gebaut aus den Board-Dateien ohne Test-Haken (`p-face`, `p-eye_L`, `p-eye_R`), geflasht als Merge-Bin an 0x0 nach `erase_flash`. Das ist der Stand, den ein Release hätte, nur dass `get_who_am_i` weiter **1.3.3** meldet. Debug-Log aus, IR-LED 100 %, 75 % und 75 %. Die Test-Befehle (`camera_test_fault`) gibt es in diesen Builds nicht.
- **eye_R fehlte zeitweise.** Nach dem Wiederanstecken um 13:16 Uhr erschienen face und eye_L am Hub sofort, an Port 3 (eye_R) sah Windows kein Gerät. Nachdem du die Platine stromlos gemacht hattest, war eye_R wieder da. Die Ursache habe ich nicht untersucht. **[M]** für die Beobachtung
- **Adressierung:** Seit dein VR-Set am selben Rechner hängt, gehen meine Skripte nur noch nach USB-Seriennummer, nie nach COM-Nummer, Name oder Kamera-Index. Die Kamera-Indizes ermittle ich aus dem Gerätepfad.
- **Builds:** unter `../OpenIris-refbuilds/pruef/` (`t-face`, `t-eye_L`, `t-eye_R`; `t-eye_L-rec` ist der Vergleichs-Build mit Rekursion; für Schritt 5 `t-face-x19`, `t-face-x20`, `t-eye_L-x19`, `t-eye_L-x20`, `t-eye_R-x19r`, `t-eye_R-x20r`, die Zahl ist der Boot-Wert, `r` heißt mit der OV2640-Option; `t-*-s5` sind die Test-Builds aus den Board-Dateien nach Schritt 5, `p-*` die Produkt-Builds für den Dauerlauf). Protokolle des Dauerlaufs liegen in `../OpenIris-refbuilds/pruef/protokoll_s6/`. Dort liegen `idf.cmd`, `fwbuild.py` und `lowbuild.cmd` (baut mit niedriger Priorität). `sdkconfig` und `build/` im Repository bleiben unberührt.
- **Zum Zurückgehen:** Release 1.3.3 in `../OpenIris-refbuilds/release_1.3.3/`, 1.2.4 in `../ffvr-multiflash/fw/124/`.

---

## 7. Plan und Stand

Ziel ist die Version **1.3.0** für das Labor. Die Arbeitsregeln aus `UEBERGABE_KI.md` gelten: Kategorie A (per Kconfig, andere Boards bitgleich) oder B (Fix in gemeinsamem Code, alle Konfigurationen bauen, neue Baseline), `openiris_main.cpp` bleibt unberührt, vor jedem Flash `erase-flash`.

### 7.1 Commits

Die Arbeit ist in `main` übernommen (lokal). Push und Tag entscheidest du; ein Tag `x.y.z` löst über die Action ein öffentliches Release aus.

| Commit | Inhalt | Kategorie |
|---|---|---|
| `74e9813` | Stufe 1: `get_camera_clock`, Blöcke `frames` und `driver` in `get_camera_status`, Test-Haken | A |
| `18455da` | `tools/camera_clock_check.py` | – |
| `0119324` | S3: LED-Fehlermuster endet, wenn die Kamera wieder läuft | A |
| `c4a0a14` | Panic-Aufzeichnung `last_panic` | A |
| `5fe1eb4` | S1: OV3660, VSYNC am Bildanfang | B |
| `229a25d` | S2 und U10: Sperre um den USB-Treiber, Weiterlaufen nach Suspend-Ereignis, Zähler `usb` | B |
| `28e1bc4` | S4: `cam_take` als Schleife | B |
| `937d336` | U11, U12: Stack der Log-Task, Log-Erfassung ohne Formatierpuffer | B |
| `8117e79` | Schritt 5: Option `CAMERA_XCLK_OV2640_REINIT`, Hilfetext mit den echten Frequenzen | A |
| `47c43fe` | Schritt 5: FFVR-Boards starten mit 20 MHz, OV2640-Option eingeschaltet | nur FFVR |
| „FFVR version 1.3.0" | Version 1.3.0 in den Board-Dateien, dieses Dokument | nur FFVR |

**Kennungen vor dem Übernehmen nach `main`.** Zwei reine Doku-Commits sind vorher aus dem Branch herausgenommen worden; die Commits danach haben dabei neue Kennungen bekommen, ihr Inhalt ist gleich. Die Protokolle und `build_info.json` unter `../OpenIris-refbuilds/` nennen noch die alten:

| alt | neu |
|---|---|
| `f889f4e` | `0119324` |
| `032c447` | `c4a0a14` |
| `fe8a225` | `5fe1eb4` |
| `dca4472` | `229a25d` |
| `f7be4e3` | `28e1bc4` |
| `96bdbe7` | `937d336` |
| `fd9c321` | `8117e79` |
| `e54ab2d` | `47c43fe` |

**Andere Boards:** Nach den Commits der Kategorie A (bis `c4a0a14`) sind die Referenz-Builds von `project_babble` und `wrooms3N8R2` gegen Baseline 3 identisch (App, Bootloader, Partitionstabelle; `sdkconfig.h` weicht nur in der bekannten Umbenennung des XCLK-Symbols ab). **[M]** Die vier Commits der Kategorie B ändern das Image jedes Boards; dafür ist am Ende eine neue Baseline fällig (7.4).

**Worauf man beim Lesen der Diffs achten muss:**

- In `cam_hal.c`, `LEDManager.cpp` und `usb_device_uvc.c` schreiben Prüfmakros `__LINE__` in den Code. In `LEDManager.cpp` verschiebt sich deshalb oberhalb von `setExternalLEDDutyCycle()` keine Zeile, sonst hätte sich das Image aller Boards geändert.
- `usb_dcd_guard.c` und `CameraPanic.cpp` hängen sich beim Linken vor Funktionen fremder Komponenten (`-Wl,--wrap`). Bei einem Update von TinyUSB oder ESP-IDF müssen diese beiden Stellen geprüft werden: `dcd_edpt_xfer`, `dcd_edpt_xfer_fifo`, `dcd_int_enable`, `dcd_int_disable` und `esp_panic_handler`.

### 7.2 Ergebnisse

Alle Messungen auf der Rev.5-Platine, face und eye_L mit OV3660. „Bildanfänge" zählt ein Flankenzähler am VSYNC-Pin, am Kameratreiber vorbei; erwartet sind 31,241 je Sekunde.

**S1 – OV3660, VSYNC am Bildanfang** (`{0x471d, 0x02}` in `sensor_fmt_jpeg`)

Bildgröße über JPEG-Qualität (10 Stufen) und IR-LED (4 Stufen) verstellt, 5 s je Punkt, also 40 Punkte je Kamera. Das macht die Prüfung unabhängig vom Licht im Raum. **[M]**

| Kamera | Wert | fehlende Bildanfänge gesamt | schlechtester Punkt | Treiberfehler | Bildgrößen |
|---|---|---|---|---|---|
| face | neu `0x02` | −5 von 6345 (−0,08 %) | 0,4 % | keine | 3,1 bis 9,9 kB |
| face | alt `0x01` | 203 von 6347 (3,2 %) | **36,0 %** | 6 | bis 46,9 kB (verschmolzen) |
| eye_L | neu `0x02` | −7 von 6344 (−0,11 %) | 0,2 % | keine | 2,7 bis 6,9 kB |
| eye_L | alt `0x01` | 402 von 6349 (6,3 %) | **67,8 %** | 27, davon 14 Pufferüberläufe | bis 48,2 kB (verschmolzen) |

- Die kleinen negativen Werte sind der Messfehler der Zeitbasis (etwa ein Bild auf 1000).
- **Dauerlauf 30 min**, beide OV3660 gleichzeitig, alle 20 s andere Qualität und LED-Stufe: face 2,3 von 53 470 Bildanfängen fehlend (0,004 %), eye_L 1,1 von 53 468 (0,002 %), keine Treiberfehler, kein überschriebenes Bild, 31,24 Bilder/s am Host. **[M]**
- **Kamera-Neustarts bei offenem Stream** (`reinit`, `reset`, `power_cycle` im Wechsel), nach jedem geprüft: Kamera läuft, Register steht auf `0x02`: eye_L 150 + 60, face 60, kein Fehler. **[M]**
- **Sehr kleine und sehr große Bilder:** 2,7 kB (stärkste Kompression, LED aus) bis 9,9 kB im Sweep ohne Fehler. Bilder über dem Puffer von 51 200 Byte siehe S4.
- **OV2640:** eigener Treiber, unverändert (5.4).

**S2 und U10 – USB** (`usb_dcd_guard.c`, `usb_device_uvc.c`, `UVCStream.cpp`)

- **Sperre:** Statistik in 5.3: 6 Ausfälle in 50 s ohne, 0 in 709 s und 0 in 600 s mit. **[M]**
- **Suspend-Ereignis**, per Test-Haken erzeugt, Stream offen, je dreimal **[M]**:

  | Firmware-Verhalten | serielle Antwort | Bilder am Host | Zähler |
  |---|---|---|---|
  | neu: wartet auf das nächste Start-of-Frame | kommt | 31 je Sekunde, ohne Lücke im Messfenster | `suspends` und `resumes` zählen mit |
  | alt (im Test-Build abschaltbar) | **tot** | **keine** (OpenCV wiederholt das letzte Bild) | – |
  | alt, danach Start-of-Frame-Überwachung von Hand eingeschaltet | kommt wieder | 31 je Sekunde | – |

- **Neu im Status:** `get_camera_status` liefert `usb: {suspends, resumes}`. In allen Läufen blieb beides 0, solange ich kein Ereignis erzeugt habe.
- **Nicht gemacht:** der geplante Versuch „500-mal Port öffnen und schließen". Der Dauerfeuer-Test öffnet und schließt den Port bei jedem der 30 000 Befehle; das deckt ihn ab.

**S3 – LED-Fehlermuster** (`LEDManager`, `StateManager`)

Test-Haken `fail_init` lässt den nächsten Kamerastart scheitern, `led_state` liest den PWM-Wert der IR-LED zurück. face, zwei Durchgänge **[M]**:

| Zustand | PWM-Wert der IR-LED | Fehlermuster |
|---|---|---|
| vorher | 256 (100 %) | nein |
| Kamerastart gescheitert, Kamera `failed` | wechselt zwischen 128 (50 %) und 0 | ja |
| nächster Kamerastart gelungen | 256 (100 %) | nein |
| zweiter Durchgang, im Fehlerzustand `set_led_duty_cycle 40` | nach dem gelungenen Start 102 (40 %) | nein |

Die LED folgt also dem eingestellten Wert, nicht dem beim Fehlereintritt gemerkten. Das Fehlermuster endet spätestens am Ende des laufenden Blinkschritts (höchstens 0,7 s).

Beobachtung am Rande: Nach einem gescheiterten `recover_camera` per Befehl bleibt die Kamera `failed`, bis ein weiterer Versuch kommt; der Automatismus übernimmt hier nicht. Das gehört zu U4 und ist nicht geändert.

**S4 – `cam_take`** (`cam_hal.c`)

Bilder über 51 200 Byte erzwungen (Ausgabegröße 768×768, beste Qualität), Stream offen, eye_L **[M]**:

| Firmware | Verlauf | Ergebnis |
|---|---|---|
| mit Rekursion (Vergleichs-Build, sonst gleich) | 81 Pufferüberläufe, 41 Bilder ohne JPEG-Ende in 2 s | **Panic „stack overflow in task UVC", ESP startet neu** |
| mit Schleife | 151 Pufferüberläufe, 70 Bilder ohne JPEG-Ende in 4 s, dann Timeout | `frame_timeout` löst die Recovery aus, sie gelingt beim ersten Versuch, **ESP läuft weiter** |

**U11, U12 – Debug-Log** (`LogManager.cpp`, `usb_device_uvc.c`): Zahlen in Abschnitt 4. Nach der Änderung 150 Kamera-Neustarts in Folge ohne Panic (vorher zweimal Panic bei 63 und 64), dazu je 60 mit dem Endstand auf face und eye_L. **[M]**

**Panic-Aufzeichnung** (`CameraPanic.cpp`)

- Hält Grund, Task und Aufrufkette im RTC-Speicher fest; der übersteht den Neustart, aber kein Abschalten der Versorgung.
- `get_camera_status` liefert `last_panic` mit `reason`, `task`, `core`, `backtrace` und `boots_ago`. Der erste Boot danach schreibt eine WARN-Zeile.
- Adressen auflösen: `xtensa-esp32s3-elf-addr2line -pfiaC -e build/blink.elf <Adressen>`, mit der ELF-Datei genau dieses Builds.
- Geprüft mit dem Test-Befehl `crash`: Grund `StoreProhibited`, Task `HandleCDCSerial`, die Aufrufkette zeigt auf die Zeile im Quelltext. **[M]**

**Test-Haken** (nur mit `CONFIG_CAMERA_TEST_HOOKS=y`), `camera_test_fault {"kind": …}`:

| `kind` | Wirkung |
|---|---|
| `sensor_reg` | Sensorregister lesen oder schreiben (Stufe 1) |
| `fail_init` | der nächste Kamerastart scheitert |
| `led_state` | PWM-Wert der IR-LED und ob ein Fehlermuster läuft |
| `usb_state` | Zustand des USB-Stacks und der IN-Endpunkte, auch als WARN-Zeilen |
| `usb_suspend` | ein Suspend-Ereignis ohne suspendierten Bus; `{"watch": false}` lässt die Abhilfe weg |
| `usb_sof_watch` | Start-of-Frame-Überwachung von Hand einschalten |
| `stack` | geringste freie Stackmenge einer Task: `{"task": "UVC"}` |
| `crash` | löst absichtlich eine Panic aus |

### 7.3 Die 26,67-MHz-Phase (Schritt 5)

**Stand: abgeschlossen und committet** (`8117e79`, `47c43fe`). Die FFVR-Boards starten die Kamera mit 20 MHz. Gemessen auf Rev.5 an zwei OV3660 und einer OV2640.

**Was sich geändert hat:**

- `boards/facefocusvr/*`: `CONFIG_CAMERA_USB_XCLK_FREQ=20000000` (vorher 23000000) und `CONFIG_CAMERA_XCLK_OV2640_REINIT=y`. Die Overrides bleiben (OV3660 20 MHz, OV2640 23 MHz, real 26,67 MHz).
- Neue Kconfig-Option `CAMERA_XCLK_OV2640_REINIT` (Kategorie A, ab Werk aus). Ist sie gesetzt und weicht der Override der OV2640 vom Boot-Wert ab, initialisiert die Firmware bei erkannter OV2640 den Treiber ein zweites Mal mit dem Override. Die OV2640 bekommt ihren Takt dann nicht im laufenden Betrieb umgeschaltet, sondern startet mit 26,67 MHz neu, so wie bisher.
- Der Hilfetext von `CAMERA_USB_XCLK_FREQ` nennt die Rundung: 23 MHz ergibt 26,67 MHz, 27 MHz ergibt 32 MHz, 19 und 20 MHz ergeben beide 20,00 MHz.
- **Andere Boards:** Mit der Code-Änderung sind die Referenz-Builds von `project_babble` und `wrooms3N8R2` gegen Baseline 4 identisch (App, Bootloader, Partitionstabelle, `sdkconfig.h`). **[M]** Die Board-Dateien betreffen nur FFVR.
- Das eingecheckte `sdkconfig` habe ich nicht angefasst (es trägt deine Änderungen). Dort steht weiter 23 MHz. Die Images für die Platine und für ein Release entstehen aus den Board-Dateien und sind davon nicht betroffen; wer mit dem eingecheckten `sdkconfig` baut, bekommt den alten Wert.

**Die Varianten:**

| Variante | Boot-Wert | Was passiert | Ergebnis |
|---|---|---|---|
| **E0** | 20 MHz | kein Umschalten, keine 100 ms Wartezeit. Das ist die Einstellung, die im Juli keine Bilder lieferte | **gewählt** |
| V1 | 19 MHz | der Teiler ist wie bei 20 MHz die 8, am Pin liegen vom ersten Takt an 20,000 MHz. `set_xclk(20)`, Wartezeit und Wechsel der PLL-Koeffizienten (21 auf 20) bleiben wie vorher | läuft ebenfalls, Rückfallebene |
| V2, V3 | 20 MHz | Sensor im Standby während des Profils; erzwungener Koeffizientenwechsel | nicht nötig |
| V0 | 23 MHz | Stand bis `937d336` | Vergleichsmessung |

**Warum 20 und nicht 19.** Am Pin leisten beide dasselbe. Mit 20 steht in der Board-Datei, was wirklich anliegt, und auch die Takte im Sensor liegen von Anfang an auf dem Endwert. Mit 19 wären es bis zum Umschalten rund 0,2 s lang 52,5 MHz Systemtakt und 10,5 MHz Pixeltakt (PLL-Faktor 21 bei real 20 MHz, `ov3660.c:416-424`). **[C]**, Dauer **[A]** Für 19 sprach nur die Vorsicht: Der Ablauf wäre der im Feld bewährte geblieben. Du hast dich für 20 entschieden. Warum dieselbe Einstellung im Juli keine Bilder lieferte, ist nicht geklärt; möglich ist ein Fehler im damaligen Stand, möglich ist auch S1 (der damalige Fehler ähnelt dem Bild aus 5.1). **[A]**

**Messung** am 2026-10-04 auf Rev.5, Test-Builds, Stream offen, Debug-Log eingeschaltet. **[M]**

*Takt am XCLK-Pin während eines Kamerastarts* (Flankenzähler, 10-ms-Fenster, je Kamera ein `reinit`, ein `reset` und ein `power_cycle`):

| Sensor | Boot-Wert | am Pin | Teiler |
|---|---|---|---|
| OV3660 | 23 MHz (V0) | 280 ms lang 26,64 bis 26,69 MHz, danach 20 MHz | 6, dann 8 |
| OV3660 | **20 MHz (E0)** | vom ersten Takt an 19,99 bis 20,01 MHz | 8 |
| OV3660 | 19 MHz (V1) | vom ersten Takt an 19,99 bis 20,01 MHz | 8 |
| OV2640 | 23 MHz (V0) | vom ersten Takt an 26,66 bis 26,67 MHz | 6 |
| OV2640 | **20 MHz mit Option** | 190 bis 200 ms lang 20,00 MHz (erster Init), danach 26,66 bis 26,67 MHz | 8, dann 6 |

In einzelnen Verläufen weichen zwei benachbarte Fenster gegenläufig ab (zum Beispiel 17,0 und 23,0 MHz bei unverändertem Teiler 8). Ihre Summe ist das Doppelte der Taktfrequenz: Das Zählfenster hat sich um ein paar Millisekunden verschoben, nicht der Takt. Mit Boot-Wert 23 MHz tritt dasselbe auf.

*Kamera-Neustarts bei offenem Stream* (`reinit`, `reset`, `power_cycle` im Wechsel, also je ein Drittel). Nach jedem Neustart 2 s lang geprüft: Kamera läuft, Bilder kommen an, am VSYNC-Pin fehlt kein Bildanfang, Takt stimmt.

| Boot-Wert | Kamera | Neustarts | Start gescheitert | Bildanfang fehlt oder Takt falsch | Neustarts mit gestörten Bildern (B5) | Dauer `reinit` / `reset` / `power_cycle` |
|---|---|---|---|---|---|---|
| 23 MHz (V0) | face | 45 | 0 | 0 | 9 (20 %) | 653 / 670 / 1193 ms |
| 23 MHz (V0) | eye_L | 45 | 0 | 0 | 8 (18 %) | 653 / 669 / 1193 ms |
| **20 MHz (E0)** | face | 150 | 0 | 0 | 17 (11 %) | 596 / 645 / 1168 ms |
| **20 MHz (E0)** | eye_L | 19 + 150 | **1** (Speicher, 5.7) | 0 | 1 + 26 (16 %) | 596 / 645 / 1169 ms |
| 19 MHz (V1) | face | 150 | 0 | 0 | 16 (11 %) | 653 / 669 / 1193 ms |
| 19 MHz (V1) | eye_L | 150 | 0 | 0 | 20 (13 %) | 653 / 670 / 1212 ms |

- Die 150 Neustarts sind je 50 `reinit`, `reset` und `power_cycle`; das deckt die geplante Abnahme (50 Neustarts und 50 Power-Cycles je OV3660).
- Der erste Lauf von E0 auf eye_L endete nach 19 Neustarts durch meinen Fehler am Rechner (5.6), nicht durch die Firmware. Der zweite lief durch.
- Der eine gescheiterte Start hängt am Speicher, nicht am Sensor (5.7).
- Die gestörten Bilder kommen bei allen drei Boot-Werten ähnlich oft und stammen vom Debug-Log (5.8).

*ESP-Neustarts* (`restart_device`). Der Boot ist der erste Kamerastart nach einem Reset und war der Fall, der im Juli scheiterte. Nach jedem Neustart: Bildanfänge 2 s ohne Stream gezählt, dann 2 s Stream gelesen.

| Boot-Wert | Kamera | ESP-Neustarts | Sensor ohne Stream | Stream | Treiberfehler | Recovery nötig |
|---|---|---|---|---|---|---|
| **20 MHz (E0)** | face, eye_L | je 20 | jedes Mal 64 Bildanfänge in 2,05 s | jedes Mal 65 Bilder in 2,08 s | keine | nie |
| 19 MHz (V1) | face, eye_L | je 20 | jedes Mal 64 bis 65 | jedes Mal 65 Bilder in 2,08 s | keine | nie |

**OV2640 an eye_R** (Funktionskontrolle; sie soll laufen wie vorher):

| | 23 MHz (V0, Stand `937d336`) | **20 MHz mit Option** |
|---|---|---|
| Takt im Betrieb | 26,67 MHz, Teiler 6 | 26,67 MHz, Teiler 6 |
| Bildanfänge vom Sensor | 66,71 je Sekunde | 66,66 je Sekunde |
| Stream am Rechner, 10 s | 62,60 Bilder/s | 62,70 Bilder/s |
| Kamera-Neustarts bei offenem Stream | 30, alle gelungen | 60, alle gelungen |
| Dauer `reinit` / `reset` / `power_cycle` | 525 / 556 / 1080 ms | 745 / 762 / 1286 ms |
| ESP-Neustarts | 12, alle gut | 20, alle gut |
| Treiberzähler direkt nach dem Boot | `fb_ovf` 2 bis 13, `ev_ovf` 1 bis 2, `no_soi` 4 | `ev_ovf` 1, `no_soi` 2, kein `fb_ovf` |
| Bilder in den ersten 2 s nach dem Öffnen des Streams | 121 bis 130 | 104 bis 130 (einmal 104, einmal 119) |

- Der Start der OV2640 dauert durch den zweiten Init rund 0,2 s länger. In dieser Zeit liegen 20 MHz am Pin, danach wie bisher 26,67 MHz.
- Beim Boot zählt der Treiber mit der neuen Einstellung weniger Fehler als vorher (keine Pufferüberläufe mehr).
- Mit Boot-Wert 19 und Option lief die OV2640 genauso (60 Kamera-Neustarts, alle gelungen, 62,70 Bilder/s).
- Die im Betrieb gezählten `no_buffer` (rund 4 je Sekunde) sind der Unterschied zwischen Sensor- und Sendetakt und kein Fehler (5.4).

**Schlussprobe mit den Images aus den Board-Dateien** (`t-face-s5`, `t-eye_L-s5`, `t-eye_R-s5`, alle drei ESPs gleichzeitig): je 45 Kamera-Neustarts und 8 ESP-Neustarts, kein gescheiterter Start, kein falscher Takt. Auf face und eye_L dabei kein gestörtes Bild (frisch geflasht, Log leer). **[M]**

**Zusammen mit Boot-Wert 20 MHz:** 489 Kamera-Neustarts und 56 ESP-Neustarts an zwei OV3660, 108 und 28 an der OV2640. Ein gescheiterter Start (5.7).

Offen bleibt die Gegenprobe auf Rev.4.5; dafür brauche ich eine solche Platine.

### 7.4 Schritt 6: alle Konfigurationen, Dauerlauf, Hinweise für das Labor

**Stand (2026-10-04): Builds und Dauerlauf sind erledigt, die Version 1.3.0 ist in den Board-Dateien eingetragen. Die Release-Images baust du selbst.**

**Alle Konfigurationen** bauen mit dem Stand `47c43fe` (IDF 5.4.2). **[M]**

| Gruppe | Boards | Ergebnis |
|---|---|---|
| FFVR | `facefocusvr_eye_L`, `facefocusvr_eye_R`, `facefocusvr_face` | bauen |
| Referenz für andere Boards | `project_babble`, `wrooms3N8R2` | bauen, **bitgleich zu Baseline 4** (App, Bootloader, Partitionstabelle, `sdkconfig.h`) |
| übrige S3 | `venti_N8R8`, `wrooms3QION8R2`, `wrooms3N8R8`, `wrover`, `esp_eye`, `seed_studio_xiao_esp32s3` | bauen |
| klassische ESP32 | `esp32AIThinker`, `esp32Cam`, `esp32M5Stack` | bauen (in der Arbeitskopie `wt32`), 30 Compiler-Warnungen wie beim Upstream-Abgleich |

- Gegenüber Baseline 3 hat der FFVR-Build eine Compiler-Warnung mehr: `camera_resume_cb` ist in `UVCStreamHelpers` deklariert, aber nicht definiert (seit S2). Ohne Wirkung, nicht geändert.
- **Baseline 5:** `../OpenIris-refbuilds/baseline5/` enthält die Referenz-Builds aller elf S3-Konfigurationen. Gebaut aus dem Arbeitsverzeichnis; `build_info.json` nennt `47c43fe` und „dirty", weil das eingecheckte `sdkconfig` und dieses Dokument geändert sind. Beides geht in einen Referenz-Build nicht ein.
- Die Arbeitskopie `wt32` steht jetzt auf `47c43fe`; ihr USB-Ordner liegt in `../OpenIris-refbuilds/wt32_parked/usb_device_uvc_47c43fe` (der ältere daneben ist unverändert).

**Dauerlauf** mit den Produkt-Builds (`p-face`, `p-eye_L`, `p-eye_R`: aus den Board-Dateien, ohne Test-Haken, Debug-Log aus). **[M]**

- 30 Minuten, alle drei Streams offen. Alle 20 s eine andere LED-Stufe (100, 75, 50, 25, 0 %), damit sich die Bildgröße ändert.
- Jedes vierte Intervall eine Recovery je Kamera (`reinit`, `reset`, `power_cycle` im Wechsel), zusammen 20 je Kamera.
- Gemessen wird in 89 Fenstern von 18 s zwischen den Recoveries, zusammen 27 Minuten.

| | face (OV3660) | eye_L (OV3660) | eye_R (OV2640) |
|---|---|---|---|
| Bilder vom ESP geliefert | 31,24 je Sekunde | 31,24 je Sekunde | 62,05 je Sekunde |
| Bilder am Rechner | 31,24 je Sekunde | 31,24 je Sekunde | 62,05 je Sekunde |
| Bilder je Fenster | 566 bis 569 (Soll 568) | 567 bis 569 (Soll 568) | 1133 bis 1138, einmal 1121, in drei Fenstern am Anfang deutlich weniger |
| Treiberfehler in den Messfenstern | keine | keine | keine |
| Recoveries | 20 von 20 | 20 von 20 | 20 von 20 |
| langsamste Recovery | 1182 ms | 1189 ms | 1286 ms |
| JPEG-Größen | 4,0 bis 6,7 kB | 2,6 bis 4,1 kB | 3,2 bis 6,0 kB |
| ESP-Neustart oder Panic | nein | nein | nein |
| USB: `suspends` / `resumes` | 0 / 0 | 0 / 0 | 0 / 0 |

- **eye_R in der ersten Minute:** In den Fenstern 1, 2 und 4 lieferte die OV2640 846, 904 und 947 statt rund 1137 Bilder (46 bis 52 statt 62,5 je Sekunde), ohne Treiberfehler. Ab Fenster 5 lief sie bis zum Ende mit voller Rate, auch nach jeder weiteren Recovery. Ein zweiter Start desselben Ablaufs direkt danach zeigte den Effekt nicht (sieben Fenster, alle 1136 bis 1138). Die Ursache habe ich nicht ermittelt; es war der erste Stream nach dem Flashen. face und eye_L waren nicht betroffen.
- Bei der OV2640 zählt der Treiber im Betrieb laufend `no_buffer`; das ist der Unterschied zwischen Sensor- und Sendetakt (5.4) und hier nicht als Fehler gewertet.
- Der Flankenzähler am VSYNC-Pin zählt in den Produkt-Builds nicht (`vsync_pad` bleibt 0). Maß sind deshalb die gelieferten Bilder: Bei der OV3660 entspricht ihre Zahl in jedem Fenster der Bildrate des Sensors, es fehlt also kein Bild.
- Mit ausgeschaltetem Debug-Log gab es auch direkt nach den Recoveries kein gestörtes Bild. Das passt zu 5.8.

**Protokoll am Ende des Dauerlaufs** (`get_camera_clock`, `get_camera_status`; vollständig in `../OpenIris-refbuilds/pruef/protokoll_s6/`):

| | face | eye_L | eye_R |
|---|---|---|---|
| Boot-Wert / angefordert / echt | 20 / 20 / 20,000 MHz | 20 / 20 / 20,000 MHz | 20 / 23 / 26,667 MHz |
| Teiler, Treiberstärke des Pads | 8, Stufe 0 | 8, Stufe 0 | 6, Stufe 0 |
| Sensor | VCO 200 MHz, SYSCLK 50 MHz, PCLK 10 MHz, Bildperiode 32,009 ms | wie face | interner Takt 26,67 MHz |
| `state`, `init` | `running`, `ESP_OK` | `running`, `ESP_OK` | `running`, `ESP_OK` |
| `uptime_s`, `reset_reason` | 2167, `usb` (der Reset nach dem Flashen) | 2124, `usb` | 2080, `usb` |
| `last_panic` | keine | keine | keine |
| Recoveries nach Stufe (Versuche = Erfolge) | 7 `reinit`, 7 `reset`, 6 `power_cycle` | wie face | wie face |
| Recoveries nach Auslöser | 20 per Befehl, keine automatische | wie face | wie face |
| Treiberzähler seit dem Boot | `no_soi` 29, sonst 0 | `no_soi` 29, sonst 0 | `no_soi` 83, `ev_ovf` 49, `empty` 15, `no_eoi` 1, `no_buffer` 6755 |
| interner Heap frei / größtes Stück | 127 kB / 31,7 kB | 127 kB / 31,7 kB | 127 kB / 31,7 kB |

Die `no_soi` der OV3660 entstehen beim Kamerastart (ein bis zwei je Start, 21 Starts), nicht im laufenden Stream. Bei der OV2640 kommen `ev_ovf` und `empty` ebenfalls aus den Starts; so war es auch mit dem alten Boot-Wert (7.3).

**Was noch aussteht:** die Release-Images für 1.3.0. Sie entstehen aus den Board-Dateien: je Board mit dem Board-Switch-Tool umschalten, bauen, `idf.py merge-bin -f raw`. Das eingecheckte `sdkconfig` wird vom Tool überschrieben und nicht von Hand angepasst; es nennt deshalb noch ältere Werte (Version, 23 MHz).

**Hinweise für den Testablauf im Labor:**

- Die Recovery sieht einen Kameraausfall nur, solange der Host den Stream liest. Im ESD-Test müssen alle drei Streams offen sein.
- **Statusabfragen während des Streams sind mit diesem Stand unbedenklich.** Mit 1.3.3 können sie den Stream oder die Antworten anhalten (U10).
- **Das Debug-Log bleibt im Labor aus** (deine Entscheidung). Das ist der Zustand ab Werk und der des Dauerlaufs oben. Damit kostet das Log auch keine Bilder (5.8). Ein dauerhaftes Log gibt es dann nicht; die Spur zu einem Fehler sind die Zähler in `get_camera_status`.
- **Wenn jemand nach einem Prüfpunkt nachsehen will, aus `get_camera_status`:**
  - `reset_reason` und `uptime_s`: Hat der ESP neu gestartet?
  - `last_panic`: Wenn ja, wo. `boots_ago` 0 heißt, die Panic hat den Lauf davor beendet.
  - `recovery`: Versuche und Erfolge je Auslöser und Stufe.
  - `driver`: `no_soi`, `no_eoi`, `fb_ovf`, `timeouts` zählen gestörte Bilder; `frames` zeigt Bildgrößen und Lücken.
  - `usb`: `suspends` größer 0 heißt, der Controller hat den Bus als still gemeldet.
- Eine einzelne gescheiterte Recovery, nach der der nächste Versuch gelingt, kann der Speicherengpass aus 5.7 sein und ist dann kein Kameraschaden.
- Seit Schritt 5 liegt an der OV3660 auch nach Einschalten und Recovery kein anderer Takt mehr an als 20 MHz. Eine Wartezeit vor der Messung ist dafür nicht mehr nötig.

### 7.5 Nach dem Labor

T5 (Treiberstärke vor dem Init setzen), Pins nach gescheitertem Zyklus parken (T1), U4, U5, U6, U7, U8, eine Regel für U9. Dazu:

- B4 (5.7): Der seltene Fehlstart aus Speichermangel wird nicht weiter verfolgt (deine Entscheidung vom 2026-10-04).
- B5 (5.8): das Schreiben des Debug-Logs vom Bildtransport entkoppeln oder das Log begrenzen. Ohne Eile, weil das Log im Labor und ab Werk aus ist.
- Der langsamere Start der OV2640 im Dauerlauf (7.4), falls er wieder auftritt.
- Die Zähler in `cam_hal.c` und die Schleife in `cam_take` müssen beim Umstieg auf eine neuere `esp32-camera` neu eingesetzt oder gegen deren eigene Schleife getauscht werden.
- Beim nächsten TinyUSB-Update prüfen, ob dessen dwc2-Treiber die gemeinsamen Register selbst schützt. Dann kann `usb_dcd_guard.c` auf die Start-of-Frame-Überwachung schrumpfen.
- Der Stream-Start führt die Sensor-Konfiguration im TinyUSB-Task aus. Das gehört in den Kamera-Task.
- Die Partitionstabelle hat eine `coredump`-Partition, die nicht genutzt wird. Ein Core-Dump ins Flash wäre die vollständigere Lösung als `last_panic`.

### 7.6 Gegenprobe auf Rev.4.5 und ein Randfall dort

**Ergebnis in Kürze.** Die Änderung aus Schritt 5 läuft auf der Rev.4.5 wie auf der Rev.5. Aufgefallen ist dabei ein Randfall, der nur die Rev.4.5 trifft und mit Schritt 5 nichts zu tun haben muss: Nach sehr vielen Kamera-Neustarts in einer Laufzeit melden sich ihre ESPs nach einem ESP-Neustart nicht mehr am USB. Die Rev.5 besteht denselben Ablauf mit denselben Images. Die Rev.4.5 geht nicht ins Labor; du hast entschieden, den Randfall nicht weiter zu verfolgen.

**Die Platine.** USB-Seriennummern face `907069F8701C`, eye_L `907069F86F94`, eye_R `907069F86F84`. face und eye_L tragen eine OV3660, eye_R eine OV2640. Angeliefert mit Firmware **1.2.4**; damit liefen alle drei Streams (31,25 / 31,25 / 62,6 Bilder/s am Rechner). **[M]**

**Was auf Rev.4.5 anders ist.** Die Leitungen CAM_CE und CAM_RESET gibt es dort nicht (`lines.presence: absent`). Die Firmware lehnt die Recovery-Stufen `reset` und `power_cycle` deshalb ab (`not_supported`); möglich ist nur `reinit`. Das ist so vorgesehen. **[M]**

**Kamerastarts mit dem neuen Stand** (Test-Builds `t-*-s5` des Stands `47c43fe`, Boot-Wert 20 MHz, Debug-Log aus) **[M]**:

| | face (OV3660) | eye_L (OV3660) | eye_R (OV2640) |
|---|---|---|---|
| Start nach dem Einschalten und nach dem Flashen | Kamera läuft, 20,00 MHz, Bilder kommen | ebenso | Kamera läuft, 26,67 MHz |
| Takt am Pin während eines `reinit` | vom ersten Takt an 20,00 MHz, Teiler 8 | ebenso | 190 ms lang 20,00 MHz, dann 26,67 MHz |
| `reinit` bei offenem Stream, über alle Läufe | 617, alle gelungen | 556, alle gelungen | 287, alle gelungen |
| Dauer eines `reinit` | 594 bis 615 ms | 594 bis 615 ms | 698 bis 750 ms |
| gestörte Bilder in den 2 s danach | keine | keine | nur `no_buffer` (5.4) |
| Kamera nach einem Software-Neustart des ESP | läuft, Bilder kommen | läuft, Bilder kommen | läuft |

Für Schritt 5 gilt damit: Rev.4.5 verhält sich wie Rev.5.

**Der Randfall: ESP-Neustart nach sehr vielen Kamera-Neustarts.** **[M]**

Ablauf, der die Rev.4.5 dreimal von dreimal lahmgelegt hat: auf allen drei ESPs gleichzeitig zwei Läufe mit Kamera-Neustarts bei offenem Stream (zusammen 250 `reinit` je OV3660 und 100 auf der OV2640, rund 25 Minuten), danach `restart_device` an alle drei. Die ESPs melden sich 3 s später ab und kommen nicht wieder, weder als Kamera noch im Setup-Modus. Der Hub der Platine antwortet und meldet an allen Ports „kein Gerät angeschlossen". Erst Stromlos-Machen holt sie zurück; danach starten sie normal.

Was den Ausfall **nicht** auslöst, jeweils auf der Rev.4.5 geprüft:

| Vor dem ESP-Neustart | Ergebnis |
|---|---|
| nichts weiter; einzeln, zu zweit und alle drei gleichzeitig | kommt wieder |
| ein Stream davor | kommt wieder |
| direkt nach `erase_flash` und Flashen | kommt wieder |
| frisch geflasht, dann 21 Minuten unberührt | kommt wieder |
| 21 Minuten Laufzeit, unberührt, nach langem Stream oder mit eingeschaltetem Debug-Log | kommt wieder |
| 24 abgelehnte Anfragen der Stufen `reset` und `power_cycle` | kommt wieder |
| 60 `reinit` auf einem ESP | kommt wieder |
| Neustart in den Setup-Modus und zurück | kommt wieder, Kamera läuft |
| **250 / 250 / 100 `reinit` auf allen dreien, mit oder ohne Flashen davor, mit oder ohne abgelehnte Anfragen** | **alle drei bleiben weg (3 von 3)** |

Die Kamera-Neustarts selbst gelingen dabei alle; erst der ESP-Neustart danach schlägt fehl.

**Gegenprobe auf Rev.5**, dieselben Images, derselbe Ablauf, Debug-Log aus **[M]**:

| Stufe der Kamera-Neustarts | Kamera-Neustarts face / eye_L / eye_R | danach ESP-Neustart auf allen dreien |
|---|---|---|
| nur `reinit` (wie auf Rev.4.5) | 252 / 252 / 102, alle gelungen | alle drei kommen wieder, je 3 von 3 |
| nur `power_cycle` (die Stufe, die die automatische Recovery auf Rev.5 nimmt) | 252 / 252 / 102, alle gelungen | alle drei kommen wieder, je 3 von 3 |

Dazu die 124 ESP-Neustarts aus 7.3. Auf Rev.5 ist der Ausfall nie aufgetreten.

**Was offen bleibt** (nicht weiter verfolgt):

- Die Ursache. Aus dem Code ist nur zu sehen, warum man dann gar nichts sieht: USB startet im UVC-Modus erst, nachdem der Start bis dorthin durchgelaufen ist (`openiris_main.cpp:328-345`). **[C]** Wo der ESP hängen bleibt, habe ich nicht gesehen; die Kamera ist es nach dem Versuch mit dem Setup-Modus eher nicht. **[A]**
- Ob schon wenige ESPs oder weniger Kamera-Neustarts genügen: 60 auf einem ESP genügen nicht, 100 auf der OV2640 im gemeinsamen Lauf genügen.
- Ob 1.2.4 oder 1.3.3 sich auf der Rev.4.5 genauso verhalten. Das habe ich nicht geprüft; der Fehler kann also älter sein als dieser Branch.

**Einordnung.** Im Labor steht nur die Rev.5, dort tritt es nicht auf. Für Geräte im Feld mit Rev.4.5 bräuchte es über hundert Kamera-Recoveries in einer Laufzeit und danach einen Software-Neustart; nach Aus- und Einschalten ist das Gerät wieder da.

Nicht gelaufen auf Rev.4.5: die 20 ESP-Neustarts je Kamera aus der Abnahme (außerhalb des Randfalls kamen die ESPs bei 22 Neustarts jedes Mal wieder) und der Dauerlauf mit den Produkt-Builds.

Protokolle: `../OpenIris-refbuilds/pruef/protokoll_rev45/` und `../OpenIris-refbuilds/pruef/protokoll_rev5_neustart/`.

---

## 8. Offene Punkte für dich

- **Release-Images für 1.3.0:** baust du selbst (7.4).
- **Rev.4.5:** Die Gegenprobe zu Schritt 5 ist erledigt (7.6). Der dort gefundene Randfall wird nicht weiter verfolgt. Die Platine trägt noch die Testversion des neuen Stands (`t-*-s5`); zurück auf 1.2.4 geht mit den Images unter `../ffvr-multiflash/fw/124/`.
- **Git:** Alles liegt lokal auf `main`. Push und Tag sind deine Entscheidung; ein Tag `x.y.z` löst über die Action ein öffentliches Release aus.
- **Aufräumen, wenn du einverstanden bist:** die temporäre Arbeitskopie `../OpenIris-refbuilds/wt-emc` (für die Referenz-Builds angelegt, seit Baseline 5 nicht mehr nötig) und der hängende `python.exe`-Prozess (verschwindet mit einem Neustart von Windows).
