# OV3660: niedrigerer Kameratakt mit PLL-Ausgleich, pro Kamera versetzt (FaceFocusVR)

Stand: 2026-11-26, Version 1.3.2-rc2. Zweig `feature/low-xclk` (von `main` `423b6a6`, Version 1.3.1), noch nicht in `main`.

Belegstufen wie in `PRUEFUNG_UVC_TAKT.md` und `OV3660_BILDRATE.md`:
**[M]** gemessen, **[C]** aus dem Code, **[D]** Datenblatt OV3660 (vorläufige Version 1.3), **[A]** abgeleitet.

---

## 1. Ergebnis in Kürze

- Die Kameras der FFVR-Boards laufen mit niedrigerem Takt, jede mit einem anderen. Welcher Satz gilt, entscheidet die Firmware beim Booten am Leitungstest (`lines.presence`, `CAM_CE_RESET_Analyse.md`): Rev.5 hat die CE-/RESET-Leitungen, Rev.4 und Rev.4.5 nicht. **[C]**

  | Board | XCLK | Teiler | PLL (Vorteiler / Multiplikator) | VCO / Systemtakt / Pixeltakt | Zeilen je Bild | Bilder/s |
  |---|---|---|---|---|---|---|
  | 1.3.1, alle drei | 20,000 MHz | 8 | 2 / 20 | 200 / 50 / 10 MHz | 421 | 58,10 |
  | eye_L, Rev.5 | 6,667 MHz | 24 | 1 / 31 | 206,7 / 51,67 / 10,33 MHz | 435 | 58,11 |
  | eye_R, Rev.5 | 7,273 MHz | 22 | 1 / 27 | 196,4 / 49,09 / 9,82 MHz | 413 | 58,15 |
  | face, Rev.5 | 8,000 MHz | 20 | 1 / 25 | 200,0 / 50,00 / 10,00 MHz | 421 | 58,10 |
  | eye_L, Rev.4/4.5 | 8,000 MHz | 20 | 1 / 25 | 200,0 / 50,00 / 10,00 MHz | 421 | 58,10 |
  | eye_R, Rev.4/4.5 | 7,273 MHz | 22 | 1 / 27 | 196,4 / 49,09 / 9,82 MHz | 413 | 58,15 |
  | face, Rev.4/4.5 | 8,889 MHz | 18 | 1 / 23 | 204,4 / 51,11 / 10,22 MHz | 430 | 58,15 |

- Warum zwei Sätze: Auf einer Rev.4.5 startete die OV3660 mit 6,67 MHz nach jedem Flashen und nach einigen Einschaltvorgängen nicht, und die Wiederherstellung kann dort den Sensor nicht hart zurücksetzen. Ab 7,27 MHz startete sie in allen Versuchen (Abschnitt 6.5). **[M]**
- Die PLL des Sensors gleicht den niedrigeren Takt aus: Systemtakt und Pixeltakt bleiben bei rund 50 und 10 MHz, die Bildrate bei 58 Bilder/s über die Zeilen je Bild. Die Belichtungszeit bleibt gleich (Umrechnung auf den Systemtakt). **[C]**
- Ab dem ersten Takt liegt die Zielfrequenz an, beim Booten und bei jedem Kamera-Neustart; es gibt keine Umschaltung mehr. **[C]**
- Beim Booten setzt die Firmware den Sensor einmal über die Reset-Leitung zurück, bevor sie ihn initialisiert (nur Boards mit dieser Leitung, also Rev.5). Ohne diesen Puls verliert ein Sensor, der einen ESP-Neustart mit Strom überstanden hat, bei den niedrigen Takten oft einzelne Bilder, bis er ausgeschaltet wird (Abschnitt 6.2). **[M]**
- Auf Rev.5 verlieren die drei Kameras mit offenem Stream nach Kamerastarts und ESP-Neustarts so wenig Bilder wie 1.3.1; Ausnahme ist der Kamera-Neustart der Stufe `reinit` (nur per Befehl). Auf Rev.4/4.5 kann eine Kamera nach weichen Starts bis zum nächsten Ausschalten rund 0,3 % der Bilder verlieren (Abschnitt 6.5, 7). **[M]**
- Alle drei Kameras auf 8,000 MHz geht ohne Codeänderung, nur über die Konfiguration (Abschnitt 4.3).
- Umgesetzt als Kconfig-Option `CAMERA_LOW_XCLK`, ab Werk aus, gesetzt nur in `boards/facefocusvr/*`; der Satz für Boards ohne Leitungen steht in `CAMERA_LOW_XCLK_NOLINES_*`. Ist die Option aus, wird nichts davon übersetzt.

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
| **gewählt, Rev.5** (24/31, 22/27, 20/25) | **3**, jeweils XCLK einer Augenkamera gegen den Pixeltakt der anderen: 196,33 MHz (30 kHz Abstand), 540,00 MHz, 589,00 MHz (91 kHz) |
| **gewählt, Rev.4/4.5** (20/25, 22/27, 18/23) | **8**, davon 5 genau: XCLK von eye_R und face bei 240, 400, 560, 720 und 880 MHz |

- Eine Kombination ohne jeden Zusammenfall gibt es nicht, wenn beide Augenkameras unter 9 MHz liegen sollen, die Zeilenzahl mindestens 412 und der VCO höchstens 212 MHz ist. Die gewählte gehört zu den besten.
- Zwei Teiler kollidieren mit allen ihren Oberwellen, wenn beide geteilt durch ihren größten gemeinsamen Teiler ungerade sind. Beispiel 18 und 22 (9 und 11): XCLK-Linien beider Kameras genau aufeinander bei 240, 400, 560, 720 und 880 MHz. Ohne Teiler 24 gibt es keine Dreierkombination ohne solchen Zusammenfall.
- Ausweichwert, falls 6,667 MHz an eye_L nicht stabil läuft: eye_L 8,000 MHz (20 / 25 / 421) und face 8,889 MHz (Teiler 18, Multiplikator 23, Zeilen 430). Der Zusammenfall liegt dann zwischen eye_R und face statt zwischen den beiden Augenkameras.
- Diesen Ausweichwert nutzen die Boards ohne CE-/RESET-Leitungen (Abschnitt 6.5). Den höchsten Takt bekommt face: Sein Flexkabel ist 100 mm lang, die der Augenkameras 200 mm, und ein kürzeres Kabel strahlt unterhalb von 1 GHz schwächer ab. Aus demselben Grund liegt der Zusammenfall nicht zwischen den beiden 200-mm-Kabeln. Alle Takte liegen dort bei mindestens 7,27 MHz. **[A]**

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
| `CAMERA_LOW_XCLK_NOLINES_FREQ` | Starttakt auf Boards ohne CE-/RESET-Leitungen, gleiche Regeln, mindestens 7,27 MHz (Teiler höchstens 22) | 8000000 | 8000000 / 7272727 / 8888888 |
| `CAMERA_LOW_XCLK_NOLINES_PLL_MULT` | Multiplikator dazu | 25 | 25 / 27 / 23 |
| `CAMERA_LOW_XCLK_NOLINES_VTS` | Zeilen je Bild dazu | 421 | 421 / 413 / 430 |

Die drei `NOLINES`-Werte gibt es nur mit `CAMERA_POWER_CONTROL`, denn nur dann läuft der Leitungstest. Haben beide Sätze denselben Takt, müssen auch die Multiplikatoren gleich sein (eye_R): Der Sensortreiber wählt den Multiplikator am Takt.

Die OV2640 behält ihren Weg: Override 23 MHz (real 26,67 MHz) mit `CAMERA_XCLK_OV2640_REINIT`. Erkannt wird sie beim Starttakt des jeweiligen Satzes.

### 4.2 Code

- `sensors/ov3660.c` (nur mit der Option übersetzt):
  - Im JPEG-Zweig von `set_framesize()` PLL mit Vorteiler 1 und dem Multiplikator aus der Konfiguration, ausgewählt am Takt (`CAMERA_USB_XCLK_FREQ` oder `CAMERA_LOW_XCLK_NOLINES_FREQ`). Vorher Prüfung gegen die echte XCLK: Eingang 6 bis 13,5 MHz, VCO 150 bis 216 MHz; sonst Fehler, der Kamerastart scheitert sichtbar.
  - Andere Pixelformate lehnt der Treiber mit der Option ab (OpenIris nutzt nur JPEG).
  - `set_xclk()` merkt sich die echte Frequenz statt des Wunschwerts in ganzen MHz.
  - Ladepumpe und Log rechnen wie bisher mit `xclk_freq_hz`, das mit der Option die echte Frequenz ist: Ladepumpencode 001 bei 6,667 MHz, 010 bei 7,273 und 8 MHz (wie 1.3.1 bei 10 MHz PLL-Eingang).
- `CameraManager.cpp` (nur mit der Option übersetzt):
  - Prüfungen beim Bauen (`static_assert`), für beide Sätze: exakter Wert, gerader Teiler, Teiler 12 bis 24, nicht 16, VCO 150 bis 216 MHz, kein Multiplikator, bei dem ungerade Oberwellen von XCLK und Pixeltakt derselben Kamera zusammenfallen (12, 20, 28), OV3660-Override 0, mit `CAMERA_OV3660_FRAME_TIMING` mindestens fünf Phasenlagen und genug Pause am Bildende. Für Boards ohne Leitungen zusätzlich Teiler höchstens 22 und bei gleichem Takt gleicher Multiplikator.
  - Welcher Satz gilt, steht nach dem Leitungstest in `beginSetup()` fest (`present` = Rev.5-Satz, `absent` und `unknown` = Satz ohne Leitungen) und gilt für den ganzen Boot. `setupCameraPinout()` nimmt daraus den Starttakt, `applyOv3660Timing()` die Zeilen und den Systemtakt für die Belichtung. Die Bootmeldung nennt den Satz („Low XCLK … Hz (…)“), `get_camera_clock` meldet ihn als `boot_hz`.
  - Die Belichtung des Profils (260 Zeilen bei 50 MHz) wird auf den Systemtakt umgerechnet: Rev.5 269 / 255 / 260 Zeilen, Rev.4/4.5 260 / 255 / 266 Zeilen (eye_L / eye_R / face).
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
| dazu der Satz für Boards ohne Leitungen, Option aus | alle elf S3-Boards aus der ersten Zeile, die FFVR-Boards mit den Board-Dateien von `main` | identisch |
| Endstand | die drei FFVR-Boards | ändern sich wie beabsichtigt (Option ein, Version 1.3.2-rc2) |

Die klassischen ESP32 habe ich für den Satz ohne Leitungen nicht neu gebaut: Alle neuen Stellen hängen an `CAMERA_LOW_XCLK`, und das gibt es nur auf dem ESP32-S3. **[C]**

Mit dem Übernehmen des Zweigs ist für die drei FFVR-Boards eine neue Baseline fällig.

## 6. Abnahme am Prüfstand

Prüfstand für 6.1 bis 6.4: eine Rev.5 mit drei OV3660 (eye_L, eye_R, face), Stand 1.3.2-rc1. Die Werte für Rev.5 sind in rc2 dieselben; geändert hat sich die Auswahl des Satzes. Vor jedem Flashen Erase. „Produkt-Image“ ist aus den Board-Dateien gebaut, ohne Test-Haken. **[M]**

### 6.1 Takte

Aus `get_camera_clock` und den zurückgelesenen Registern, alle wie geplant:

| Einstellung | XCLK / Teiler | Register `0x303A` bis `0x303D`, `0x3824`, `0x460C` | VCO / Systemtakt / Pixeltakt | Zeilenlänge × Zeilen | Bilder/s |
|---|---|---|---|---|---|
| eye_L | 6,6667 MHz / 24 | 00 1F 11 00 0A 22 | 206,67 / 51,667 / 10,333 MHz | 2044 × 435 | 58,11 |
| eye_R | 7,2727 MHz / 22 | 00 1B 21 00 0A 22 | 196,36 / 49,091 / 9,818 MHz | 2044 × 413 | 58,15 |
| face | 8,0000 MHz / 20 | 00 19 21 00 0A 22 | 200 / 50 / 10 MHz | 2044 × 421 | 58,11 |
| 1.3.1, zum Vergleich | 20,000 MHz / 8 | 00 14 21 20 0A 22 | 200 / 50 / 10 MHz | 2044 × 421 | 58,11 |

- Pad-Treiberstärke 0 überall. Der Kamerastart gelang nach jedem Flashen sofort, in keinem Lauf ein Fehlstart, ein Treiberfehler (`no_eoi` usw.) oder ein Panic.
- Die Befürchtung, die Sensor-PLL könnte nach dem Reset mit dem VCO unter seinem Bereich (3.2) nicht anlaufen, hat sich auf Rev.5 nicht bestätigt. Auf Rev.4.5 gab es mit 6,67 MHz Fehlstarts (6.5).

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

face vor einem beleuchteten Motiv, die Augenkameras im Dunkeln mit IR-LED; je 150 Bilder gemittelt, Graustufen 0 bis 255. Reihenfolge neuer Stand, 1.3.1, neuer Stand, je etwa 2 min auseinander, bei gleichbleibendem Raumlicht. **[M]**

| | neuer Stand, vorher | 1.3.1 | neuer Stand, nachher |
|---|---|---|---|
| face: Mittel / Schwarzwert / Rauschen / Detail | 68,22 / 7,71 / 1,10 / 13,30 | 68,51 / 8,32 / 1,11 / 13,20 | 68,26 / 7,69 / 1,09 / 13,24 |
| eye_L: Mittel / Schwarzwert / Rauschen | 5,91 / 4,35 / 1,27 | 5,45 / 4,16 / 1,11 | 5,87 / 4,35 / 1,19 |
| eye_R: Mittel / Schwarzwert / Rauschen | 8,57 / 6,93 / 1,62 | 8,17 / 6,62 / 1,67 | 8,82 / 7,13 / 1,64 |

- face: gleich im Rahmen der Wiederholgenauigkeit.
- Augenkameras: im fast schwarzen Bild mit dem neuen Stand rund 0,5 Graustufen heller, eye_L mit rund 10 % mehr Rauschen (1,2 statt 1,1 Graustufen), eye_R gleich. Ein Bild mit Auge stand nicht zur Verfügung.
- Eine Aufnahme während der Dämmerung zeigte an den Augenkameras bis 1,5 Graustufen Unterschied in beide Richtungen; das war das Raumlicht.

### 6.4 Weitere Prüfungen

| Prüfung | Ergebnis |
|---|---|
| Takt-Aufzeichnung (Test-Build) während je eines Neustarts `reinit`, `reset`, `power_cycle` | vor und nach dem Neustart der Zieltakt mit dem Zielteiler (24, 22, 20), dazwischen kein Takt; keine andere Frequenz |
| 30 Kamera-Neustarts je Kamera bei offenem Stream (Test-Build) | kein Fehlstart, keine Treiberfehler, langsamster 1,16 s |
| 12 ESP-Neustarts je Kamera (Test-Build) | alle 36: Kamera läuft, Takt, Zeilenlänge, Zeilen, Schrittweite und Belichtung wie eingestellt, keine Wiederherstellung |
| Größen-Durchlauf je Kamera, 40 Punkte zu 5 s, JPEG 2,6 bis 9,2 kB (Test-Build) | der Sensor schickt jedes Bild (Abweichung vom Soll höchstens 0,2 Bilder), keine Treiberfehler |
| Dauerlauf 27 min, alle drei Streams, je Kamera 20 Neustarts `reset` / `power_cycle`, IR-LED alle 18 s anders (Produkt-Image) | fehlend: eye_L 12, face 0, eye_R 15 von je rund 94 000; alle Neustarts gelungen, keine Treiberfehler, kein Panic, Heap unverändert (127 kB frei, größtes Stück 31,7 kB) |
| derselbe Dauerlauf mit 1.3.1 | fehlend: eye_L 0, face 51, eye_R 15; sonst gleich |

Drei OV3660-Streams gleichzeitig waren damit zum ersten Mal gemessen, mit beiden Ständen. **[M]**

### 6.5 Rev.4.5 und OV2640

Prüfstand: eine Rev.4.5, der Leitungstest meldet an allen drei ESPs `absent`. An eye_L und eye_R je eine OV3660 von der Rev.5-Prüfplatine (dort in keinem Lauf ein Fehlstart), an face eine OV2640. „Kamera 1“ ist die OV3660 an eye_L; „Kamera 2“ eine dritte OV3660 von der Rev.5-Prüfplatine, für einen Tauschversuch an eye_L gesteckt. Vor jedem Flashen Erase. **[M]**

**Fehlstarts mit 6,67 MHz (Stand 1.3.2-rc1, ein Satz für alle Revisionen).** Der Sensor wird erkannt und nimmt den Software-Reset an. Nach dem Schreiben der PLL (`0x303A` bis `0x303D`) quittiert er den nächsten Registerzugriff nicht mehr (NACK, einmal Zeitüberschreitung), `set_framesize` scheitert. Die Boot-Wiederherstellung kann ohne Leitungen nur `reinit` und scheitert genauso; die Kamera bleibt aus, bis das Gerät ausgeschaltet wird. **[M]**

| Start an eye_L (Kamera 1, wenn nicht anders genannt) | Takt × Multiplikator | gestartet |
|---|---|---|
| nach dem Flashen | 6,667 × 31 | **0 von 8** |
| nach dem Flashen, Ladepumpe 010 statt 001 (Versuchs-Build) | 6,667 × 31 | 0 von 1 |
| nach dem Flashen | 6,667 × 30 | 1 von 1, erst in der Boot-Wiederherstellung |
| nach dem Flashen, Kamera 2 | 6,667 × 31 | 2 von 3 |
| Einschalten (Strom 1 bis 12 s aus) | 6,667 × 31 | **7 von 9** |
| ESP-Neustarts und `reinit`, nachdem die Kamera lief | 6,667 × 31 | 33 von 33 und 81 von 81 |
| nach dem Flashen, im Wechsel | 7,273 × 27 / 8,000 × 25 / 8,889 × 23 | 13 / 14 / 10 von 13 / 14 / 10, alle im ersten Anlauf |

- Der Ausfall hängt nicht an einem einzelnen Exemplar: Zwei Kameras fielen an eye_L aus, die eine häufiger. Die Kamera von eye_R startete mit 6,67 MHz × 31 nach dem Flashen (1 von 1). **[M]**
- Deutung: Auf Rev.4/4.5 ist RESETB nicht an den ESP geführt, und die Kamera hängt dauernd an Strom. Der Sensor wird nur beim Einschalten hart zurückgesetzt, und auch das offenbar nicht immer sauber. Mit 6,67 MHz am Eingang, nah an der unteren Grenze von 6 MHz, rastet die PLL aus einem solchen Zustand nicht zuverlässig ein; ab 7,27 MHz schon. Rev.5 setzt den Sensor beim Booten über RESETB zurück und schaltet ihn bei einem Fehlstart aus und wieder ein (`strongestLevel()` = `power_cycle`). **[A]**, Wiederherstellung **[C]**
- Folge: eigener Satz für Boards ohne Leitungen mit mindestens 7,27 MHz (Abschnitt 3.4, 4.1), Version 1.3.2-rc2.

**Stand 1.3.2-rc2 auf derselben Platine** (Kamera 1 an eye_L). **[M]**

- Takt wie geplant: eye_L 8,000 MHz / Teiler 20, Register `0x303A` bis `0x303D`, `0x3824`, `0x460C` = 00 19 21 00 0A 22, 2044 × 421, 58,11 Bilder/s; eye_R 7,273 MHz / 22, 2044 × 413; face (OV2640) erkannt bei 8,889 MHz, danach 26,67 MHz.
- Nach dem Flashen alle drei sofort gestartet; 10 Einschaltvorgänge (Strom 0,9 bis 17,8 s aus): alle drei jedes Mal gestartet, ohne Boot-Wiederherstellung.
- Test-Builds: Takt-Aufzeichnung bei `reinit` nur mit dem Zielteiler (20, 22), 30 Kamera-Neustarts je Augenkamera bei offenem Stream ohne Fehlstart, 12 ESP-Neustarts je Augenkamera: Takt, Zeilenlänge, Zeilen, Schrittweite und Belichtung wie eingestellt (eye_L 2044 × 421, 260 Zeilen Belichtung).
- Dauerlauf 27 min, alle drei Streams, je Kamera 20 × `reinit`, IR-LED alle 18 s anders: eye_L 320 von 95 100 Bildern fehlend (0,34 %), eye_R 49 (0,05 %), face liefert 62,50 Bilder/s; alle Neustarts gelungen, keine Treiberfehler, kein Panic, Heap unverändert.

Bildverlust, Messverfahren wie 6.2, Stream offen:

| | eye_L Kamera 1 | eye_R |
|---|---|---|
| Kamerastarts (Einschalt-Zustand + 40 × `reinit`), rc1, 6,67 MHz | 0,75 %, 23 von 40 schlecht, schlimmster 2,9 % | 0,00 %, 0 (7,27 MHz) |
| dasselbe, rc2, 8,00 MHz | 0,22 %, 13 von 40 schlecht, schlimmster 1,0 % | 0,00 %, 0 |
| dasselbe, 1.3.1, 20 MHz | 0,01 %, 0 schlecht | 0,00 %, 0 |
| 15 ESP-Neustarts, rc1 | 0,30 %, 3 schlecht | 0,11 %, 0 |
| 15 ESP-Neustarts, rc2 | 0,32 %, 4 schlecht, schlimmster 3,4 Bilder in 10 s | 0,00 %, 0 |
| 15 ESP-Neustarts, 1.3.1 | 0,04 %, 0 | 0,05 %, 0 |
| Dauerlauf 27 min, je 20 × `reinit`, rc2 | 320 von 95 100 fehlend (0,34 %) | 49 (0,05 %) |
| derselbe Dauerlauf, 1.3.1 | 12 (0,01 %) | 8 (0,01 %) |

- Der Zustand nach dem Einschalten war in allen Läufen sauber (0 Bilder verloren).
- eye_R verliert mit rc2 so wenig wie mit 1.3.1. Kamera 1 an eye_L verliert nach weichen Starts mit 8 MHz rund 0,2 bis 0,3 %, rund ein Bild alle 6 s, bis zum nächsten Ausschalten; mit 1.3.1 nicht. Mit 6,67 MHz war es mehr (0,75 % nach `reinit`).
- Ohne Stream verlor Kamera 1 nach ESP-Neustarts mit rc2 3,8 %; im Einsatz läuft der Stream (6.2).

**OV2640 an face.** Erkennung beim niedrigen Starttakt (rc1 8,000 MHz, rc2 8,889 MHz), danach zweite Initialisierung mit 26,67 MHz (Teiler 6). Die Takt-Aufzeichnung (Test-Build) zeigt das auch bei jedem Kamera-Neustart: rund 190 ms Starttakt, dann 26,67 MHz, nichts über 28 MHz. Alle Starts gelungen: **[M]**

| Stand | Kamera-Neustarts | ESP-Neustarts | Einschaltvorgänge |
|---|---|---|---|
| rc1 | 60 (Produkt-Image) + 60 (Test-Build) | 20 + 30 | 9 |
| rc2 | 60 + 60 + 20 im Dauerlauf | 20 + 30 | 10 |
| 1.3.1, zum Vergleich | 60 + 20 im Dauerlauf | 20 | – |

Jeder Neustart mit 26,67 MHz und rund 62,5 Bildern/s am Rechner; `no_buffer` zählt wie bisher mit, weil der Sensor 66,7 Bilder/s schickt und USB 62,5 abnimmt.

### 6.6 Kurzabnahme von rc2 auf Rev.5

Dieselbe Rev.5-Prüfplatine wie in 6.1 bis 6.4, wieder mit drei OV3660, Produkt-Images. Der Leitungstest meldet `present`, die Firmware nimmt den Rev.5-Satz. **[M]**

| | eye_L | face | eye_R |
|---|---|---|---|
| Takt, Register, Zeilen | 6,667 MHz / 24, 00 1F 11 00 0A 22, 2044 × 435 | 8,000 MHz / 20, 00 19 21 00 0A 22, 2044 × 421 | 7,273 MHz / 22, 00 1B 21 00 0A 22, 2044 × 413 |
| Starts nach dem Flashen | 5 von 5, ohne Boot-Wiederherstellung | 1 von 1 | 1 von 1 |
| Kamerastarts (Zustand nach dem Flashen + je 5 × `reinit`, `reset`, `power_cycle`) | 0,24 %, 2 schlecht, beide `reinit` | 0,05 %, 0 | 0,11 %, 1 schlecht, `reinit` |
| 8 ESP-Neustarts, mit Stream | 0,05 %, 0 schlecht | 0,04 %, 0 | 0,11 %, 0 |
| Dauerlauf 9 min, drei Streams, je 8 Neustarts `reset` / `power_cycle` | 1 von 31 700 fehlend | 2 | 7 |

Alle Neustarts gelungen, keine Treiberfehler, kein Panic. Das Bild entspricht 6.2 und 6.4: auf Rev.5 nur nach `reinit` gelegentlich ein schlechter Zustand.

## 7. Offen

- **Boards ohne Reset-Leitung (Rev.4, Rev.4.5).** Eigener Satz ab 7,27 MHz, damit startet der Sensor (6.5). Nach weichen Starts (ESP-Neustart ohne Ausschalten, `reinit` per Befehl oder durch die automatische Wiederherstellung, die dort nur `reinit` kann) kann eine Kamera bis zum nächsten Ausschalten einzelne Bilder verlieren, gemessen rund 0,3 % an einer von zwei Kameras; 1.3.1 verlor auf derselben Platine praktisch nichts. Einschalten ist sauber. Bewusst hingenommen; ein Hinweis im Update-Werkzeug und im Support („nach dem Update einmal aus- und einschalten“) deckt den Neustart nach dem Update ab. **[M]**
- **Abstand zur Startgrenze ohne Leitungen:** 7,27 MHz liegt rund 9 % über den 6,67 MHz, bei denen Kamera 1 ausfiel; geprüft mit zwei Kameras an eye_L und einer an eye_R einer Platine. **[M]**
- **`recover_camera` Stufe `reinit`** startet den Sensor weiterhin weich und kann einen schlechten Zustand bringen. Auf Rev.5 kommt sie nur per Befehl vor.
- **Die Ursache im Treiber** (`OV3660_BILDRATE.md`, Abschnitt 9): Ein Umbau des Neustarts in `ll_cam_start()` / `ll_cam_do_vsync()` würde den Verlust für alle Boards unabhängig vom Zustand des Sensors und vom Build machen. Gemeinsamer Code, eigene Freigabe.
- **Die Messungen in 6.2 stammen von einer Platine und einem Build je Stand.** Welche Zustände schlecht sind, kann sich mit jedem neuen Build verschieben; nach Codeänderungen am Kamerapfad die ESP-Neustarts und Kamerastarts mit Produkt-Images wiederholen.
- **EMV-Messung** mit dieser Einstellung.
