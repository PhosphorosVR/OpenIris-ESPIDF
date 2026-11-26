# OV3660: niedrigerer Kameratakt mit PLL-Ausgleich, pro Kamera versetzt (FaceFocusVR)

Stand: 2026-11-26. Zweig `feature/low-xclk` (von `main` `423b6a6`, Version 1.3.1), noch nicht in `main`.

Belegstufen wie in `PRUEFUNG_UVC_TAKT.md` und `OV3660_BILDRATE.md`:
**[M]** gemessen, **[C]** aus dem Code, **[D]** Datenblatt OV3660 (vorläufige Version 1.3), **[A]** abgeleitet.

---

## 1. Ergebnis in Kürze

- Die Kameras der FFVR-Boards laufen mit niedrigerem Takt, jede mit einem anderen:

  | Board | XCLK | Teiler | PLL (Vorteiler / Multiplikator) | VCO / Systemtakt / Pixeltakt | Zeilen je Bild | Bilder/s |
  |---|---|---|---|---|---|---|
  | 1.3.1, alle drei | 20,000 MHz | 8 | 2 / 20 | 200 / 50 / 10 MHz | 421 | 58,10 |
  | eye_L | 6,667 MHz | 24 | 1 / 31 | 206,7 / 51,67 / 10,33 MHz | 435 | 58,11 |
  | eye_R | 7,273 MHz | 22 | 1 / 27 | 196,4 / 49,09 / 9,82 MHz | 413 | 58,15 |
  | face | 8,000 MHz | 20 | 1 / 25 | 200,0 / 50,00 / 10,00 MHz | 421 | 58,10 |

- Die PLL des Sensors gleicht den niedrigeren Takt aus: Systemtakt und Pixeltakt bleiben bei rund 50 und 10 MHz, die Bildrate bei 58 Bilder/s über die Zeilen je Bild. Die Belichtungszeit bleibt gleich (Umrechnung auf den Systemtakt). **[C]**
- Ab dem ersten Takt liegt die Zielfrequenz an, beim Booten und bei jedem Kamera-Neustart; es gibt keine Umschaltung mehr. **[C]**
- Beim Booten setzt die Firmware den Sensor einmal über die Reset-Leitung zurück, bevor sie ihn initialisiert (nur Boards mit dieser Leitung, also Rev.5). Ohne diesen Puls verliert ein Sensor, der einen ESP-Neustart mit Strom überstanden hat, bei den niedrigen Takten oft einzelne Bilder, bis er ausgeschaltet wird (Abschnitt 6.2). **[M]**
- Mit offenem Stream verlieren die drei Kameras nach Kamerastarts und ESP-Neustarts so wenig Bilder wie 1.3.1. Ausnahmen: der Kamera-Neustart der Stufe `reinit` (nur per Befehl) und Boards ohne Reset-Leitung nach einem ESP-Neustart (Abschnitt 7). **[M]**
- Alle drei Kameras auf 8,000 MHz geht ohne Codeänderung, nur über die Konfiguration (Abschnitt 4.3).
- Umgesetzt als Kconfig-Option `CAMERA_LOW_XCLK`, ab Werk aus, gesetzt nur in `boards/facefocusvr/*`. Ist sie aus, wird nichts davon übersetzt.

## 2. Warum

- Der Kameratakt XCLK ist ein Rechtecktakt auf dem Flexkabel. Bei 50 % Tastverhältnis hat er nur ungerade Oberwellen; die Amplitude einer Oberwelle bei fester Frequenz ist proportional zur Grundfrequenz. 8 MHz statt 20 MHz heißt also an jeder festen Frequenz 0,4-fache Amplitude. **[A]** (Fourier-Reihe)
- Mit genau gleichem Takt an allen drei Kameras liegen ihre Oberwellen aufeinander und addieren sich. Mit verschiedenen Takten liegen sie auseinander. Dasselbe gilt für den Pixeltakt, deshalb unterscheiden sich auch die PLL-Einstellungen. **[A]**

## 3. Randbedingungen

### 3.1 Wie XCLK entsteht

- XCLK ist 160 MHz geteilt durch eine ganze Zahl; der Treiber rechnet den Teiler als `160000000 / Wunschwert` und schneidet ab (`target/esp32s3/ll_cam.c`, Init und `xclk_timer_conf`). **[C]** Ausführlich: `PRUEFUNG_UVC_TAKT.md`, Abschnitt 3.1.
- Falle bei krummen Frequenzen: 6666667 Hz ergibt Teiler 23 (6,957 MHz), 6666666 Hz ergibt Teiler 24 (6,667 MHz). Mit der Option muss deshalb der abgerundete Wert 160 MHz / Teiler in der Konfiguration stehen; dann ist der Wert in der Konfiguration die echte Frequenz. **[C]**
- Nur gerade Teiler: Ein ungerader Teiler gibt kein Tastverhältnis von 50 % und damit zusätzlich gerade Oberwellen. **[A]**
- Nicht genau 10 MHz (Teiler 16): Bei Pixeltakt 10 MHz lägen alle Oberwellen von XCLK und Pixeltakt derselben Kamera aufeinander. **[A]**

### 3.2 Die PLL der OV3660

Aus dem Datenblatt, Abschnitt 2.9.1, Bild 2-7 und Tabelle 8-4 **[D]**:

| Größe | Grenze |
|---|---|
| Eingangstakt XVCLK | 6 bis 27 MHz (Tabelle 8-4 nennt bis 54 MHz, mit geringerer Jitter-Toleranz) |
| PLL-Eingang REFIN = XVCLK / Vorteiler | 4 bis 13,5 MHz; Vorteiler 1, 1,5, 2 oder 3 |
| VCO | 150 bis 500 MHz |
| PLL-Ausgang (nach Systemteiler) | höchstens 216 MHz |
| Multiplikator | 5 Bit, bis 31 |

- Der Treiber rechnet: VCO = XCLK × Multiplikator / Vorteiler, Systemtakt = VCO / 4, Pixeltakt = VCO / 20 (Systemteiler 1, Pixelteiler 10). **[C]** (`calc_sysclk()` in `sensors/ov3660.c`)
- Die bisherige PLL-Tabelle des Treibers kannte nur ganze MHz von 16 bis 30. Darunter griff ein Rückfall mit Vorteiler 3 und Multiplikator 30; bei 8 MHz wären das 2,7 MHz am PLL-Eingang und 80 MHz VCO, beides außerhalb. **[C]**
- Nach jedem Reset steht die PLL auf Vorteiler 3 und Multiplikator 27 (Tabelle 2-8). Bei 6,7 bis 8 MHz XCLK liegt der VCO damit bis zum Setzen der Bildgröße (rund 0,2 s) bei 60 bis 72 MHz, unter seinem Bereich. Das Datenblatt sieht XVCLK ab 6 MHz vor und nennt im Text 12-MHz-Betrieb, bei dem dasselbe gilt; der Zugriff über SCCB muss in dieser Zeit also gehen. **[D]**, **[A]**
- Die 50/60-Hz-Erkennung und der Temperatursensor teilen ihren Takt aus XVCLK ab (`0x300C`, `0x6706`). Beide sind ohne Wirkung: Belichtung und Verstärkung stehen im Profil auf manuell, das Ergebnis der Erkennung wird nicht angewendet (`0x3C01` Bit 7 = 1). **[D]**, **[C]**

### 3.3 Zeilen je Bild und Phasenlage

- Bildrate = Systemtakt / (Zeilenlänge × Zeilen je Bild). Liegt der VCO nicht bei 200 MHz, gleicht die Zeilenzahl das aus (`CAMERA_OV3660_VTS`). Mit jeder vierten Zeile muss sie mindestens 404 sein (`OV3660_BILDRATE.md`, 3.2). **[M]** (dort)
- Die Pause nach der letzten gelesenen Zeile zählt in Takten des Sensors und skaliert mit ihm; die bestehende Prüfung (`static_assert`) bleibt deshalb gültig. **[A]**
- Die Regel „Zeilenlänge × Zeilen je Bild kein Vielfaches von 5“ (`OV3660_BILDRATE.md`, 4.3) gilt für 50 MHz Systemtakt. Allgemein ist die Bildperiode in Takten des 80-MHz-Busses 2 × Teiler × Zeilenlänge × Zeilen je Bild / Multiplikator; ihre Phase wandert durch so viele Lagen, wie der gekürzte Nenner groß ist: eye_L 31, eye_R 27, face 5 (wie 1.3.1). Der Build verlangt mindestens 5. **[A]**
- Der Kamerablock des ESP32-S3 arbeitet mit genau dem geteilten Takt, der auch als XCLK hinausgeht (`cam_clk_sel`, „camera module source clock“). Wie sich die Verlustrate aus `OV3660_BILDRATE.md`, Abschnitt 4, mit dem niedrigeren Takt ändert, lässt sich nicht ableiten, nur messen (Abschnitt 6.2). **[C]**, **[A]**
- Die Zahl der Phasenlagen ist dafür nicht entscheidend: face mit 5 Lagen wie 1.3.1 verlor ohne den Reset-Puls am meisten (6.2). Die Prüfung beim Bauen bleibt, sie schließt den schlimmsten Fall aus `OV3660_BILDRATE.md`, 4.3, aus. **[M]**

### 3.4 Wahl der Frequenzen

Geprüft habe ich die ungeraden Oberwellen von XCLK und Pixeltakt aller drei Kameras zwischen 150 und 1000 MHz; „zusammen“ heißt weniger als 150 kHz Abstand. **[A]** (Rechnung mit exakten Brüchen)

| Einstellung | zusammenfallende Linienpaare |
|---|---|
| 1.3.1 | 192: alle Linien der drei Kameras liegen aufeinander |
| alle drei 8 MHz | alle Linien der drei Kameras aufeinander; innerhalb einer Kamera keine |
| **gewählt** (24/31, 22/27, 20/25) | **3**, jeweils XCLK einer Augenkamera gegen den Pixeltakt der anderen: 196,33 MHz (30 kHz Abstand), 540,00 MHz, 589,00 MHz (91 kHz) |

- Eine Kombination ohne jeden Zusammenfall gibt es nicht, wenn beide Augenkameras unter 9 MHz liegen sollen, die Zeilenzahl mindestens 412 und der VCO höchstens 212 MHz ist. Die gewählte gehört zu den besten.
- Zwei Teiler kollidieren mit allen ihren Oberwellen, wenn beide geteilt durch ihren größten gemeinsamen Teiler ungerade sind. Beispiel 18 und 22 (9 und 11): XCLK-Linien beider Kameras genau aufeinander bei 240, 400, 560, 720 und 880 MHz. Ohne Teiler 24 gibt es keine Dreierkombination ohne solchen Zusammenfall.
- Ausweichwert, falls 6,667 MHz an eye_L nicht stabil läuft: eye_L 8,000 MHz (20 / 25 / 421) und face 8,889 MHz (Teiler 18, Multiplikator 23, Zeilen 430). Der Zusammenfall liegt dann zwischen eye_R und face statt zwischen den beiden Augenkameras.

## 4. Umsetzung

### 4.1 Kconfig

Im Menü „OpenIris: Camera Configuration“ (`main/Kconfig.projbuild`), Kategorie A:

| Symbol | Bedeutung | ab Werk | eye_L / eye_R / face |
|---|---|---|---|
| `CAMERA_LOW_XCLK` | schaltet die Option ein; nur ESP32-S3 mit UVC | aus | ein |
| `CAMERA_USB_XCLK_FREQ` (bestehend) | Starttakt in Hz; mit der Option exakt 160 MHz / Teiler, Teiler gerade 12 bis 24, nicht 16 | – | 6666666 / 7272727 / 8000000 |
| `CAMERA_OV3660_PLL_MULT` | Multiplikator der Sensor-PLL bei Vorteiler 1 | 25 | 31 / 27 / 25 |
| `CAMERA_XCLK_FREQ_OV3660_OVERRIDE` (bestehend) | muss mit der Option 0 sein | 0 | 0 |
| `CAMERA_OV3660_VTS` (bestehend) | Zeilen je Bild | 783 | 435 / 413 / 421 |

Die OV2640 behält ihren Weg: Override 23 MHz (real 26,67 MHz) mit `CAMERA_XCLK_OV2640_REINIT`.

### 4.2 Code

- `sensors/ov3660.c` (nur mit der Option übersetzt):
  - Im JPEG-Zweig von `set_framesize()` PLL mit Vorteiler 1 und dem Multiplikator aus der Konfiguration. Vorher Prüfung gegen die echte XCLK: Eingang 6 bis 13,5 MHz, VCO 150 bis 216 MHz; sonst Fehler, der Kamerastart scheitert sichtbar.
  - Andere Pixelformate lehnt der Treiber mit der Option ab (OpenIris nutzt nur JPEG).
  - `set_xclk()` merkt sich die echte Frequenz statt des Wunschwerts in ganzen MHz.
  - Ladepumpe und Log rechnen wie bisher mit `xclk_freq_hz`, das mit der Option die echte Frequenz ist: Ladepumpencode 001 bei 6,667 MHz, 010 bei 7,273 und 8 MHz (wie 1.3.1 bei 10 MHz PLL-Eingang).
- `CameraManager.cpp` (nur mit der Option übersetzt):
  - Prüfungen beim Bauen (`static_assert`): exakter Wert, gerader Teiler, Teiler 12 bis 24, nicht 16, VCO 150 bis 216 MHz, kein Multiplikator, bei dem ungerade Oberwellen von XCLK und Pixeltakt derselben Kamera zusammenfallen (12, 20, 28), OV3660-Override 0, mit `CAMERA_OV3660_FRAME_TIMING` mindestens fünf Phasenlagen.
  - Die Belichtung des Profils (260 Zeilen bei 50 MHz) wird auf den Systemtakt umgerechnet: 269 / 255 / 260 Zeilen.
- `CameraStatus.cpp`, `CameraCycle.cpp` (nur mit der Option und `CAMERA_POWER_CONTROL` übersetzt): Beim Booten, direkt nach dem Leitungstest und vor der ersten Initialisierung, hält `resetSensorAtBoot()` RESETB 2 ms low und wartet danach 25 ms bis zum ersten SCCB-Zugriff, wie die Stufe `reset` der Wiederherstellung. Findet der Leitungstest keine Leitungen (Rev.4, Rev.4.5), passiert nichts. Der Boot wird rund 27 ms länger. **[C]**
- Unverändert: `ll_cam.c`, `cam_hal.c`, `esp_camera.c`, der OV2640-Treiber, die Wiederherstellung, Status und Befehle. `get_camera_clock` meldet Startwert, angeforderten und echten Takt; mit der Option sind alle drei gleich.

### 4.3 Alle drei Kameras auf 8 MHz

Ohne Codeänderung, nur über die Konfiguration von eye_L und eye_R:

```
CONFIG_CAMERA_USB_XCLK_FREQ=8000000
CONFIG_CAMERA_OV3660_PLL_MULT=25
CONFIG_CAMERA_OV3660_VTS=421
```

## 5. Andere Boards

Verglichen mit `tools/compare_builds.py` gegen Referenz-Builds von `main` (`423b6a6`): App, Bootloader, Partitionstabelle, `sdkconfig.h`. **[M]**

| Stand | Boards | Ergebnis |
|---|---|---|
| Code der Option, Option überall aus | `project_babble`, `wrooms3N8R2`, `venti_N8R8`, `wrooms3QION8R2`, `wrooms3N8R8`, `wrover`, `esp_eye`, `seed_studio_xiao_esp32s3`, dazu die drei FFVR-Boards mit den Board-Dateien von `main` | identisch |
| derselbe Stand | `esp32AIThinker`, `esp32Cam`, `esp32M5Stack` | identisch |
| dazu der Reset-Puls beim Booten, Option aus | die drei FFVR-Boards | identisch |
| Endstand | die drei FFVR-Boards | ändern sich wie beabsichtigt (Option ein, Version 1.3.2-rc1) |

Mit dem Übernehmen des Zweigs ist für die drei FFVR-Boards eine neue Baseline fällig.

## 6. Abnahme am Prüfstand

Prüfstand: eine Rev.5 mit drei OV3660 (eye_L, eye_R, face). Vor jedem Flashen Erase. „Produkt-Image“ ist aus den Board-Dateien gebaut, ohne Test-Haken. **[M]**

### 6.1 Takte

Aus `get_camera_clock` und den zurückgelesenen Registern, alle wie geplant:

| Einstellung | XCLK / Teiler | Register `0x303A` bis `0x303D`, `0x3824`, `0x460C` | VCO / Systemtakt / Pixeltakt | Zeilenlänge × Zeilen | Bilder/s |
|---|---|---|---|---|---|
| eye_L | 6,6667 MHz / 24 | 00 1F 11 00 0A 22 | 206,67 / 51,667 / 10,333 MHz | 2044 × 435 | 58,11 |
| eye_R | 7,2727 MHz / 22 | 00 1B 21 00 0A 22 | 196,36 / 49,091 / 9,818 MHz | 2044 × 413 | 58,15 |
| face | 8,0000 MHz / 20 | 00 19 21 00 0A 22 | 200 / 50 / 10 MHz | 2044 × 421 | 58,11 |
| 1.3.1, zum Vergleich | 20,000 MHz / 8 | 00 14 21 20 0A 22 | 200 / 50 / 10 MHz | 2044 × 421 | 58,11 |

- Pad-Treiberstärke 0 überall. Der Kamerastart gelang nach jedem Flashen sofort, in keinem Lauf ein Fehlstart, ein Treiberfehler (`no_eoi` usw.) oder ein Panic.
- Die Befürchtung, die Sensor-PLL könnte nach dem Reset mit dem VCO unter seinem Bereich (3.2) nicht anlaufen, hat sich nicht bestätigt.

### 6.2 Bildverlust

**Messverfahren.** Der Sensortakt kommt aus dem Quarz des ESP, ebenso die Uhr der Firmware. Wie viele Bilder der Sensor in einem Fenster schickt, ist damit exakt bekannt: Bildrate × Fensterlänge aus `get_camera_status` (`window_ms`). Davon abgezogen werden die Bildanfänge, die der Treiber bearbeitet hat (`driver.vsync`). Die Differenz sind die Bilder aus `OV3660_BILDRATE.md`, Abschnitt 4, die still verloren gehen. Genauigkeit ±1 Bild je Fenster, im Mittel 0,2 Bilder zu wenig (korrigiert); geprüft gegen den VSYNC-Zähler eines Test-Builds. **[M]**

**Test-Builds taugen dafür nicht.** Der Test-Haken zählt neben VSYNC auch die Flanken am XCLK-Pin (`CameraClockTrace.cpp`). Dieser Zähler läuft ab dem ersten Statusabruf und löst alle 30 000 XCLK-Flanken einen Interrupt aus: bei 20 MHz 667-mal, bei 6,67 MHz 222-mal je Sekunde, starr im Takt der Kamera. **[C]** Mit Test-Builds verlor sogar 1.3.1 an face in einem Lauf 0,5 %, in einem anderen 4 % der Bilder, in einzelnen Zuständen bis 14,6 %; das Produkt-Image von 1.3.1 verlor praktisch nichts. Bildverlust deshalb nur mit Produkt-Images messen. **[M]**

**Kamerastarts**, je Kamera der Zustand nach dem Flashen und 40 Kamera-Neustarts (`reinit`, `reset`, `power_cycle` im Wechsel), Stream offen, nach jedem Start 10 s gemessen. „Schlecht“ heißt mindestens 2,5 fehlende Bilder in 10 s (rund 0,4 %): **[M]**

| Stand | eye_L | face | eye_R |
|---|---|---|---|
| 1.3.1 (Release-Image) | 0,003 %, 0 schlecht | 0,045 %, 0 schlecht | 0,00 %, 0 schlecht |
| versetzt, ohne Reset-Puls | 0,10 %, 2 schlecht (beide `reinit`) | 0,12 %, 4 schlecht (alle `reinit`, bis 9 Bilder) | 0,38 %, 8 von 13 `reinit` schlecht (bis 16 Bilder) |
| versetzt, mit Reset-Puls | 0,07 %, 0 schlecht | 0,09 %, 1 schlecht (`reinit`, 4 Bilder) | 0,04 %, 0 schlecht |

Nach `reset` und `power_cycle` lagen alle Stände zwischen 0 und 0,1 %, wie 1.3.1; die schlechten Zustände kamen alle aus `reinit`. Der Reset-Puls beim Booten ändert an `reinit` nichts, der Rest Mehrverlust mit Puls stammt von dort.

**ESP-Neustarts** (`restart_device`, die Kamera behält Strom), je Kamera 15, nach jedem Neustart 10 s ohne und 10 s mit Stream: **[M]**

| Stand | eye_L ohne / mit Stream | face ohne / mit Stream | eye_R ohne / mit Stream |
|---|---|---|---|
| 1.3.1 (Release-Image) | 0,02 / 0,03 % | 0,34 % (4 schlecht) / 0,01 % | 0,03 / 0,04 % |
| versetzt, ohne Reset-Puls | 0,20 / 0,06 % | 6,4 % (15 schlecht) / **0,69 %** (5 schlecht, einer 5 %) | 1,3 % (12 schlecht) / 0,16 % |
| versetzt, mit Reset-Puls | 0,27 / 0,07 % | 0,05 / 0,03 % | 2,2 % (14 schlecht) / 0,03 % |

**Deutung.**

- Nach dem Software-Reset (`0x3008 = 0x82`), den die Initialisierung immer macht, startet der Sensor in einem Zustand, der von seiner Vorgeschichte abhängt; nach RESETB oder Strom aus/an startet er in einem festen. Bei 20 MHz sind fast alle dieser Zustände gut, bei den niedrigen Takten ein guter Teil nicht. Ist der Zustand schlecht, bleibt er bis zum nächsten harten Reset. **[M]**, Mechanismus **[A]**
- „Weich“ gestartet wird der Sensor nach einem ESP-Neustart ohne Stromverlust (Wechsel in den Setup-Modus, `restart_device`, Update, Absturz) und mit `recover_camera` Stufe `reinit`. Die automatische Wiederherstellung nimmt auf Boards mit Leitungen immer `power_cycle` (`CameraRecovery.cpp`); Einschalten ist ein Power-on-Reset. **[C]**
- Die Frequenz einer Kamera ist nicht der Hebel: Welche Kamera am meisten verliert, wechselt mit dem Build (Test-Build: eye_L, Produkt-Image: face und eye_R), und face mit 8 MHz und 5 Phasenlagen war ohne den Puls am schlimmsten. Einheitlich 8 MHz löst es deshalb nicht. **[M]**
- Ohne Stream verliert derselbe Zustand mehr als mit: Ohne Abnehmer ersetzt der Treiber die Bilder in der Warteschlange, der Neustart des Empfangs kommt dann einige Mikrosekunden später. Das betrifft auch 1.3.1 (face) und hat im Einsatz keine Folgen, weil dort niemand die Bilder abholt. **[M]**, **[C]**
- Es fehlen immer einzelne Bilder; der Abstand zwischen zwei gelieferten Bildern ist dann einmal zwei Bildperioden (`OV3660_BILDRATE.md`, 4.1). **[M]**

### 6.3 Bild

Mit dem versetzten Plan, face vor einem beleuchteten Motiv, die Augenkameras im Dunkeln: mittlere Helligkeit 62,55 gegen 62,40 und 62,47 mit 1.3.1, Schwarzwert 10,1 gegen 10,2 und 10,9, Rauschen 1,07 gegen 1,22 und 1,16; Detail im Motivausschnitt 17,8 gegen 18,1 und 18,0. Die Augenkameras unterschieden sich im Dunkelbild um ein bis zwei Graustufen, das Raumlicht hatte sich dazwischen geändert. Ein direkter Vergleich hintereinander steht aus. **[M]**

### 6.4 Noch nicht abgenommen

- Takt-Aufzeichnung beim Start, Größen-Durchlauf, ESP-Neustarts mit Prüfung jeder Einstellung (Test-Builds; für den Bildverlust nicht maßgeblich, siehe 6.2).
- Dauerlauf mindestens 30 min mit allen drei Streams.
- Board mit OV2640.
- Bild-Vergleich gegen 1.3.1 direkt hintereinander.

## 7. Offen

- **Boards ohne Reset-Leitung (Rev.4, Rev.4.5).** Dort fehlt der Reset-Puls. Nach einem ESP-Neustart ohne Ausschalten kann eine Kamera bis zum nächsten Ausschalten einzelne Bilder verlieren, in der Messung auf Rev.5 ohne Puls bis 0,7 % im Mittel einer Kamera und 5 % in einem Zustand. Einschalten ist sauber. Bewusst hingenommen; ein Hinweis im Update-Werkzeug („einmal aus- und einschalten“) deckt den Neustart nach dem Update ab. **[M]** (Rev.5 ohne Puls), Übertragung auf Rev.4.5 **[A]**
- **`recover_camera` Stufe `reinit`** startet den Sensor weiterhin weich und kann einen schlechten Zustand bringen. Sie kommt nur per Befehl vor.
- **Die Ursache im Treiber** (`OV3660_BILDRATE.md`, Abschnitt 9): Ein Umbau des Neustarts in `ll_cam_start()` / `ll_cam_do_vsync()` würde den Verlust für alle Boards unabhängig vom Zustand des Sensors und vom Build machen. Gemeinsamer Code, eigene Freigabe.
- **Die Messungen in 6.2 stammen von einer Platine und einem Build je Stand.** Welche Zustände schlecht sind, kann sich mit jedem neuen Build verschieben; nach Codeänderungen am Kamerapfad die ESP-Neustarts und Kamerastarts mit Produkt-Images wiederholen.
- **EMV-Messung** mit dieser Einstellung.
