# OV3660: mehr Bilder pro Sekunde bei unveränderten Takten (FaceFocusVR)

Stand: 2026-10-06. Zweig `feature/ov3660-fps` (von `main` `03cae52`, Version 1.3.0), noch nicht in `main`.

Belegstufen wie in `PRUEFUNG_UVC_TAKT.md`:
**[M]** gemessen, **[C]** aus dem Code, **[D]** Datenblatt OV3660 (Version 1.3), **[A]** abgeleitet.

Gemessen auf einer Rev.5-Testplatine (nicht die aus `PRUEFUNG_UVC_TAKT.md`):
face `907069F87690` und eye_L `907069F87654` mit OV3660, eye_R `907069F87670` mit OV2640.
Raumtemperatur, Kameras offen auf dem Tisch. eye_L hat sich nach einer kurzen Unterbrechung der Versorgung nicht mehr am USB gemeldet; alles ab Abschnitt 3.3 stammt deshalb von face allein.

---

## 1. Ergebnis in Kürze

- Die Bildrate der OV3660 ist Systemtakt / (Zeilenlänge × Zeilen je Bild). Der Treiber nimmt bei 320×320 die Zeilenlänge der vollen Auflösung (2044) und 783 Zeilen: 50 MHz / (2044 × 783) = 31,24 Bilder/s. **[C]**, **[M]**
- Beide Größen lassen sich ändern, ohne einen Takt anzufassen. XCLK 20 MHz, VCO 200 MHz, Systemtakt 50 MHz und Pixeltakt 10 MHz bleiben; die Taktregister lesen sich in jedem Versuch gleich zurück. **[M]**
- Zwei Einstellungen sind umgesetzt und vermessen:

  | Einstellung | Zeilenlänge × Zeilen je Bild | gelesene Zeilen | Bildrate | Bild |
  |---|---|---|---|---|
  | 1.3.0 | 2044 × 783 | 774 (jede zweite) | 31,24 | – |
  | „41" | 1532 × 801 | 774 (jede zweite) | **40,75** | wie 1.3.0, dunkle Flächen um rund 3 von 255 Stufen dunkler |
  | „58" | 2044 × 421 | 387 (jede vierte) | **58,10** | gleicher Ausschnitt, senkrecht aus der halben Zeilenzahl, rund 5 % heller |

- In den Board-Dateien steht „58". „41" ist dieselbe Option mit anderen Zahlen (Abschnitt 5).
- Die Belichtungszeit bleibt 10,6 ms. Sie zählt in Zeilen und wird auf die neue Zeilenlänge umgerechnet (260 → 347 Zeilen bei „41"). **[C]**, **[M]**
- Zwischen zwei Bildern braucht der Sensor eine Pause, in der das Ende des JPEG ausgegeben wird. Kürzt man nur die Zeilen, wird diese Pause zu kurz und Bilder verlieren ihr Ende; welche, hängt von der JPEG-Größe ab. Deshalb haben beide Einstellungen zusätzliche Leerzeilen. **[M]**
- Die Grenzen: Ab Zeilenlänge 1212 hebt sich der Schwarzwert, ab 1148 hat das Bild Streifen, bei 1100 bleibt der Sensor stehen. Mit jeder vierten Zeile lässt der Sensor ab 400 Zeilen je Bild Bilder aus. **[M]**
- **Nebenbefund, auch für 1.3.0:** Der Kameratreiber verliert einzelne Bilder, ohne dass ein Zähler anschlägt, typisch rund 0,1 %, in einzelnen Zuständen deutlich mehr. Die neuen Einstellungen liegen dabei auf dem Niveau von 1.3.0. Ursache ist der Neustart des Empfangs bei jedem Bild im gemeinsamen Treiber, nicht der Sensor (Abschnitt 4). Daraus folgt eine Regel für die Zahlen: Zeilenlänge × Zeilenzahl soll kein Vielfaches von 5 sein. **[M]**
- Umgesetzt als Kconfig-Option `CAMERA_OV3660_FRAME_TIMING`, ab Werk aus, gesetzt nur in `boards/facefocusvr/*`. Der gemeinsame Sensortreiber ist nicht geändert. Die acht anderen S3-Boards sind bitgleich zu Baseline 5. **[M]**
- Nicht Teil von 1.3.0. Zeilen- oder Bildfrequenz ändern sich, die Datenmenge steigt; das muss in der EMV neu vermessen werden.

---

## 2. Woher die 31 Bilder pro Sekunde kommen

- Für 320×320 liest der Treiber das Fenster des Seitenverhältnisses 1:1: Spalten 256 bis 1823, Zeilen 0 bis 1547, mit 2×2-Binning (`ov3660_settings.h:18`, `ov3660.c` `set_framesize`). Das sind 1548 Sensorzeilen, mit jeder zweiten Zeile 774. Danach skaliert der Sensor auf 320×320. **[C]**
- Zeilenlänge (HTS, Register `0x380C/0x380D`): 2044, der Wert der vollen Auflösung. Zeilen je Bild (VTS, `0x380E/0x380F`): 1564 / 2 + 1 = 783. **[C]**
- Eine Zeile dauert 2044 / 50 MHz = 40,88 µs, ein Bild 783 Zeilen = 32,009 ms. **[M]** (Bildperiode)
- Die Belichtung steht von Hand auf 260 Zeilen (`PROFILE_OV3660_BW`), also 10,63 ms. Das Register zählt in 1/16 Zeile. **[C]**, **[D]** 3.4.1
- Das Datenblatt nennt für XGA mit Unterabtastung 45 Bilder/s bei 54 MHz (Tabelle 2-2). Mit rund 783 Zeilen je Bild sind das rund 1532 Takte je Zeile. Der Treiber verschenkt im Binning-Modus also ein Viertel jeder Zeile. **[D]**, Zeilenlänge **[A]**
- Für die Schrittweite beim Überspringen (`0x3814`, `0x3815`) nennt das Datenblatt nur den Aufbau: oberes Halbbyte für ungerade, unteres für gerade Zeilen. Eine Liste erlaubter Werte gibt es nicht. **[D]**
- Eine untere Grenze für Zeilenlänge oder Zeilenzahl nennt das Datenblatt nicht. **[D]**

Zwei Stellen im Code bestimmen, wie eine Änderung aussehen muss:

- **Jeder Stream-Start setzt die Werte zurück.** Öffnet der PC den Stream, ruft `UVCStream.cpp:134` `setCameraResolution()` auf, das über `applyFrameSize()` (`CameraCycle.cpp`) bei `set_framesize()` landet. Das schreibt Zeilenlänge, Zeilenzahl und Schrittweite neu. Dasselbe passiert bei jedem Kamerastart. Eine eigene Einstellung muss also nach jedem `set_framesize()` wieder gesetzt werden. **[C]**
- **Die USB-Sendestrecke sendet höchstens alle 16 ms ein Bild** (`usb_device_uvc.c`, `interval_ms = dwFrameInterval / 10000` bei angemeldeten 60 Bildern/s). Mehr als 62,5 Bilder/s kommen ohne Umbau nicht an; die OV2640 an eye_R zeigt genau das (Sensor 66,7, am Rechner 62,5). **[C]**, **[M]**

---

## 3. Versuche am Prüfstand

Test-Builds aus `main` mit `CONFIG_CAMERA_TEST_HOOKS=y`. Die Register werden im laufenden Stream geschrieben (`camera_test_fault`, `sensor_reg`); die Belichtung wird jedes Mal auf dieselbe Zeit umgerechnet. „Bildanfänge" zählt der Flankenzähler am VSYNC-Pin, am Kameratreiber vorbei.

### 3.1 Kürzere Zeilen

Zeilenzahl unverändert 783, je Punkt 4 s. **[M]**

| Zeilenlänge | Soll | Bildanfänge je Sekunde, face / eye_L | Treiber |
|---|---|---|---|
| 2044 | 31,24 | 31,31 / 31,35 | keine Fehler |
| 1788 | 35,71 | 35,73 / 35,85 | keine Fehler |
| 1532 | 41,68 | 41,48 / 41,62 | keine Fehler |
| 1404 | 45,48 | 45,48 / 45,39 | keine Fehler |
| 1340 | 47,65 | 47,82 / 47,56 | keine Fehler |
| 1308 | 48,82 | 48,85 / 48,77 | face: Bilder ohne JPEG-Ende, in zwei von zwei Läufen |
| 1276 | 50,04 | 50,07 / 50,09 | keine Fehler (face in einem Lauf mit anderem Bildinhalt) |
| 1244 | 51,33 | – / 51,18 | keine Fehler |
| 1228 | 52,00 | – / 36,2 | eye_L: Bilder ohne Anfang und ohne Ende |
| 1212 | 52,69 | 37,4 / – | face: Bilder ohne Anfang und ohne Ende |

Die Bildrate folgt der Formel. Wo es bricht, hängt aber am Bildinhalt: Mit 783 Zeilen je Bild schrumpft mit der Zeile auch die Pause am Bildende (3.3).

Dieselbe Reihe mit zusätzlichen Leerzeilen (Zeilenzahl 800 bis 820): **[M]**

| Zeilenlänge × Zeilen | Soll | face | eye_L |
|---|---|---|---|
| 1308 × 800 | 47,78 | 47,76, keine Fehler | 47,76, keine Fehler |
| 1212 × 810 | 50,93 | 50,86, keine Fehler | 51,07, keine Fehler |
| 1148 × 815 | 53,44 | 53,55, keine Fehler | 53,36, keine Fehler |
| 1116 × 818 | 54,77 | – | 54,74, keine Fehler |
| 1100 × 819 | 55,50 | – | **Sensor sendet nichts mehr** |
| 1084 × 820 | 56,25 | **Sensor sendet nichts mehr** | – |

Der Stream läuft also bis nahe 1100. Das Bild hält nicht so lange. Vergleich auf eye_L, feste Szene, vier Durchgänge im Wechsel, je 3 s, Mittelwerte in Graustufen von 255: **[M]**

| Zeilenlänge | Schwarzwert (5 %-Quantil) | helle Stelle (99 %) | Rauschen über die Zeit | Bild |
|---|---|---|---|---|
| 2044 (1.3.0) | 6,3 | 68,2 | 1,56 | – |
| 1532 | 3,8 | 65,2 | 0,98 | wie 1.3.0 |
| 1404 | 3,3 | 64,0 | 0,76 | wie 1.3.0 |
| 1308 | 3,9 | 66,9 | 0,99 | wie 1.3.0 |
| 1244 | 3,2 | 66,7 | 0,84 | wie 1.3.0 |
| 1212 | 5,0 | 67,5 | 1,22 | Schwarzwert steigt wieder |
| 1180 | 11,0 | 71,1 | 1,72 | sichtbar aufgehellt |
| 1148, 1116 | – | – | – | waagerechte Streifen über das ganze Bild |

- Zwischen 1532 und 1244 liegt der Schwarzwert rund 3 Stufen unter dem von 1.3.0, die helle Stelle ebenfalls. Der Abstand zwischen hell und dunkel bleibt (61,9 gegen 61,4): Die Belichtung ist gleich, verschoben ist der Nullpunkt. **[M]**, Deutung **[A]**
- Das Rauschen über die Zeit ist mit kürzeren Zeilen kleiner als mit 2044. Den Grund kenne ich nicht; ein Sensor, eine Szene. **[M]**
- Gewählt ist 1532. Das ist der Wert, den das Datenblatt für einen breiteren Ausschnitt selbst nahelegt, und er liegt 26 % über der Stelle, an der sich das Bild zu ändern beginnt (1212), und 39 % über dem Stillstand (1100). **[A]**

### 3.2 Weniger Zeilen

Schrittweite `0x3815`, Zeilenlänge 2044. **[M]**

| Wert | Bedeutung | Ergebnis |
|---|---|---|
| `0x31` | jede zweite Zeile (Treiber) | 774 Zeilen |
| `0x71` | jede vierte Zeile | Stream läuft, gleicher Ausschnitt, unverzerrt |
| `0x53` | jede vierte Zeile, andere Paarung | Stream läuft, gleicher Ausschnitt |
| `0x51` | jede dritte Zeile | kein gültiges JPEG mehr |

Mit `0x71` reichen 387 Zeilen, die Zeilenzahl lässt sich senken:

| Zeilen je Bild | Soll | face | eye_L |
|---|---|---|---|
| 783 | 31,24 | 31,33 | 31,27 |
| 500 | 48,92 | 48,88 | 49,10 |
| 420 | 58,24 | 58,35 | 58,29 |
| 408 | 59,96 | 59,98 | 60,00 |
| 404 | 60,55 | – | 60,47 |
| 400 | 61,15 | **54,1** | **59,9** |
| 396 | 61,77 | – | **30,9** |

Bei 400 und darunter lässt der Sensor selbst Bilder aus; Treiberfehler gibt es dabei keine. Bei face (größere JPEG) fehlen mehr als bei eye_L. Die Zwischenstufe „jede dritte Zeile" gibt es nicht.

Bildvergleich wie in 3.1 (eye_L, vier Durchgänge): **[M]**

| Einstellung | Schwarzwert | helle Stelle | Rauschen über die Zeit | Detail (Laplace-Varianz des gemittelten Bilds) | JPEG |
|---|---|---|---|---|---|
| 2044 × 783, jede zweite (1.3.0) | 6,3 | 68,2 | 1,56 | 1,9 | 3,80 kB |
| 2044 × 408, jede vierte | 7,3 | 72,9 | 1,65 | 5,3 | 3,93 kB |
| 2044 × 420, jede vierte | 7,3 | 72,5 | 1,60 | 5,1 | 3,93 kB |
| 1532 × 544, jede vierte | 4,4 | 69,4 | 1,11 | 6,2 | 3,80 kB |

- Der Ausschnitt ist derselbe, das Bild ist nicht gestaucht: Der Skalierer rechnet von 387 statt 774 Zeilen auf 320. **[M]**
- Das Bild ist rund 5 bis 6 % heller (Abstand hell zu dunkel 65,1 und 65,6 gegen 61,9) und senkrecht kantiger: Zeilen werden übersprungen statt gemittelt. Das JPEG wird dadurch rund 3 % größer. **[M]**
- Beides zusammen (kürzere Zeilen und jede vierte Zeile) geht, bringt bis 60 Bilder/s aber nichts, weil die Zeilenzahl allein schon reicht.

### 3.3 Die Pause am Bildende

Der Sensor gibt das JPEG in Zeilen zu 1024 Byte aus, die letzte wird aufgefüllt. Das Ende kommt erst nach der letzten gelesenen Sensorzeile. Beginnt das nächste Bild vorher, fehlt dem JPEG das Ende. **[D]** 5.1.2, **[M]**

Durchlauf über die JPEG-Größen wie in `PRUEFUNG_UVC_TAKT.md` 7.2 (10 Qualitätsstufen × 4 LED-Stufen, 3 s je Punkt), face: **[M]**

| Zeilenlänge × Zeilen | Pause | Treiberfehler | geliefert | JPEG |
|---|---|---|---|---|
| 2044 × 783 (1.3.0) | 9 Zeilen, 0,37 ms | keine | 100,0 % | 3,1 bis 8,0 kB |
| 1532 × 783 | 9 Zeilen, 0,28 ms | **25 Bilder ohne JPEG-Ende** | 99,1 % | 3,3 bis 7,5 kB |
| 1532 × 800 | 26 Zeilen, 0,80 ms | keine | 100,0 % | 3,1 bis 7,5 kB |
| 2044 × 404, jede vierte | 17 Zeilen, 0,70 ms | keine | 100,0 % | 3,1 bis 7,4 kB |
| 2044 × 408, jede vierte | 21 Zeilen, 0,86 ms | keine | 100,0 % | 3,1 bis 7,4 kB |
| 2044 × 420, jede vierte | 33 Zeilen, 1,35 ms | keine | 100,0 % | 3,1 bis 7,4 kB |

- „Pause" ist hier Zeilen je Bild minus gelesene Zeilen (774 oder 387), mal Zeilendauer. „Geliefert" ist gegen die Bildanfänge am Pin gerechnet.
- Die Fehler bei 1532 × 783 liegen genau dort, wo die JPEG-Größe um 6144 Byte (6 × 1024) pendelt: Qualität `0x06`, 5,9 bis 6,1 kB. Das ist dasselbe Muster wie beim Bildverlust aus `PRUEFUNG_UVC_TAKT.md` 5.1. Bei 4 s ohne Durchlauf war dieselbe Einstellung unauffällig (3.1). **Eine neue Einstellung ist erst nach dem Durchlauf über die Größen geprüft.**
- Mit dem Diagnose-Build aus Abschnitt 4 direkt gemessen: Die letzte JPEG-Zeile endet mit 2044 × 783 nur 50 bis 100 µs vor dem nächsten Bildanfang, mit 1532 × 800 sind es 400 bis 800 µs, mit 2044 × 420 und jeder vierten Zeile 0,8 bis 1,6 ms. An dieser Stelle hat also 1.3.0 die kleinste Reserve, die neuen Einstellungen haben mehr. **[M]**
- Gewählt: 801 Zeilen bei Zeilenlänge 1532 und 421 Zeilen bei jeder vierten Zeile. Das ist je eine Zeile mehr als die vermessenen 800 und 420; der Grund für die eine Zeile steht in 4.3.

### 3.4 Eine Beobachtung am Treiber: Bildgrößen, die stehen bleiben

Im Durchlauf meldet die Firmware für manche Messpunkte bei jedem Bild exakt dieselbe Größe, zum Beispiel 7206 Byte über acht Punkte. Das Bild ist dabei nicht eingefroren: Die Bilder am Rechner unterscheiden sich von Bild zu Bild. **[M]**

Ursache ist der Kameratreiber, nicht der Sensor: Am Bildende kopiert er noch einen ganzen DMA-Abschnitt von 1024 Byte und sucht das JPEG-Ende von hinten (`cam_hal.c`, `cam_task` und `cam_verify_jpeg_eoi`). Steht hinter dem echten Ende noch die Endmarke eines früheren, längeren Bilds im Puffer, nimmt er die. Das Bild trägt dann hinter seinem echten Ende Füllbytes und alte Daten mit. **[C]**

- Das gibt es in 1.3.0 genauso (im Durchlauf mit 2044 × 783 bleibt der Höchstwert über mehrere Punkte bei 6735 oder 10103 Byte stehen). **[M]**
- Ein JPEG-Decoder hört an der ersten Endmarke auf; das Bild ist in Ordnung. Übertragen wird mehr als nötig.
- Die gemeldeten JPEG-Größen sind deshalb Obergrenzen.
- Nicht geändert. Es gehört zu den Punkten für den Umstieg auf eine neuere `esp32-camera` (`PRUEFUNG_UVC_TAKT.md` 7.5).

---

## 4. Einzelne Bilder fehlen, ohne dass ein Zähler anschlägt (auch mit 1.3.0)

Das ist beim Vermessen der neuen Einstellungen aufgefallen und gehört nicht zu ihnen: Es steckt im Kameratreiber und betrifft die Einstellung von 1.3.0 genauso.

### 4.1 Was man sieht

- Ab und zu fehlt ein einzelnes Bild. Der Abstand zwischen zwei gelieferten Bildern ist dann einmal zwei Bildperioden. Kein Treiberzähler zählt mit (`no_soi`, `no_eoi`, `empty`, `fb_ovf`, `no_buffer`, `ev_ovf`, `timeouts` bleiben 0). **[M]**
- Am VSYNC-Pin ist der Impuls des Sensors da; der Treiber zählt einen Bildanfang weniger. **[M]**
- In `PRUEFUNG_UVC_TAKT.md` fiel das nicht auf: Dort sind die Bildanfänge am Pin gegen den Sollwert gezählt, und die gelieferten Bilder je 18-s-Fenster schwanken nur um ein bis zwei. **[A]**

Test-Builds mit unverändertem Treiber, je zehn Stream-Starts zu 15 s, face: **[M]**

| Einstellung | Bildanfänge, die der Treiber nicht sah | Sekunden mit einem fehlenden Bild | schlechtester Stream |
|---|---|---|---|
| 2044 × 783 (1.3.0) | 5 von 4932 (0,10 %) | 4 von 150 | 0,20 % |
| 1532 × 800 | 6 von 6461 (0,09 %) | 5 von 150 | 0,47 % |
| 1532 × 801 („41") | 8 von 6476 (0,12 %) | 6 von 150 | 0,31 % |
| 2044 × 420, jede vierte | 5 von 9230 (0,05 %) | 3 von 150 | 0,22 % |
| 2044 × 421, jede vierte („58") | 5 von 9239 (0,05 %) | 1 von 150 | 0,22 % |

Bei diesen kleinen Zahlen ist ein einzelner Zähler von 1 auch ein Randeffekt der Zählfenster. Alle Einstellungen liegen gleichauf mit 1.3.0.

Einzelne Streams liegen aber darüber. Mit 1532 × 800 und unverändertem Treiber habe ich an diesem Abend auch gesehen: ein Stream mit 0,3 % über 90 s und einer mit 0,5 % über 25 Minuten. **[M]**

### 4.2 Was ein Diagnose-Build zeigt

Für die Suche habe ich `cam_hal.c` und `ll_cam.c` in einer Arbeitskopie außerhalb des Repos (`../OpenIris-refbuilds/wt-diag`) mit Zählern versehen. Im Repo ist davon nichts. **[M]**

| Frage | Befund |
|---|---|
| Kommt der VSYNC-Interrupt? | Nein. VSYNC-Interrupts, vom Kamera-Task bearbeitete Bildanfänge und Bilder sind immer gleich viele; es fehlen genau so viele Interrupts wie Bilder. Der Kamera-Block des ESP32-S3 (LCD_CAM) meldet den Impuls nicht, obwohl er am Pin anliegt. |
| Kommen in dem verlorenen Bild Daten an? | Nein. Nach dem Bildanfang davor kommt keine JPEG-Zeile; die nächste kommt erst im Bild danach. Zwei JPEG in einem Puffer gibt es nur vereinzelt. |
| Ist die Firmware zu spät? | Nein. Vom VSYNC-Interrupt bis zum neu gestarteten Empfang vergehen meist 28 µs, höchstens rund 120 µs, auch bei den verlorenen Bildern. |
| Liegt es am VSYNC-Impuls? | Der Impuls ist am Pin zwei Sensorzeilen lang low (61 µs bei Zeilenlänge 1532, 82 µs bei 2044). Die Breitenregister `0x4709` bis `0x470B` ändern daran in diesem VSYNC-Modus nichts; sieben Werte, je 200 s in einem Stream, alle mit gleich vielen Verlusten. |
| Liegt es am Start-Impuls des Treibers (`ll_cam_do_vsync`)? | 3, 10, 50 oder 300 µs lang, 300 µs oder 1 ms später gegeben: gleich viele Verluste. |
| Liegt es an den Schritten davor (`ll_cam_start`)? | **Ja, hier reagiert es.** Verlängert man Reset, FIFO-Reset und die Wartezeit nach dem Start um je 2 µs, ändert sich die Verlustrate drastisch und in jedem Stream anders. Acht Streams mit 1532 × 800, in jedem Stream ohne und mit Verlängerung im Wechsel: ohne 0,05 / 0 / 0,05 / 0 / 0,05 / 1,68 / 0 / 0 %, mit 23,0 / 11,3 / 10,5 / 6,4 / 0 / 0 / 1,7 / 3,4 %. |

Schon die paar Befehle, die der Diagnose-Build in `ll_cam_start()` zusätzlich ausführt (zwei Variablen lesen, drei Abfragen), verschieben das Ergebnis. Derselbe Build, Zusätze abgeschaltet, je zehn bis zwölf Stream-Starts zu 18 s: **[M]**

| Einstellung | Zeilenlänge × Zeilenzahl | verloren | Verteilung über die Streams |
|---|---|---|---|
| 2044 × 783 (1.3.0) | kein Vielfaches von 5 | 7,3 % | jeder Stream 5 bis 11 % |
| 1532 × 800 | Vielfaches von 5 | 0,52 % | 0 bis 0,95 % |
| 1532 × 801 | kein Vielfaches von 5 | 0,05 % | 0 bis 0,14 % |
| 2044 × 420, jede vierte | Vielfaches von 5 | 1,7 % | **ein Stream 19,7 %**, die anderen 0 bis 0,1 % |
| 2044 × 421, jede vierte | kein Vielfaches von 5 | 3,9 % | jeder Stream 1 bis 5,6 % |

Diese Zahlen gelten nur für diesen Diagnose-Build. Sie zeigen zweierlei: Wie viel verloren geht, hängt an Nanosekunden im Treiber. Und es gibt zwei Muster, je nachdem, ob Zeilenlänge × Zeilenzahl durch 5 teilbar ist.

### 4.3 Einordnung

- Der Treiber startet den Empfang bei jedem Bild neu: stoppen, zwei Resets, starten, danach ein selbst erzeugter VSYNC-Impuls über die GPIO-Matrix (`ll_cam_start()` und `ll_cam_do_vsync()` in `target/esp32s3/ll_cam.c`). **[C]**
- Nimmt LCD_CAM diesen Neustart nicht an, empfängt er das Bild nicht und nimmt den nächsten echten VSYNC als Start; dieser VSYNC löst dann keinen Interrupt aus. Das passt zu allen Befunden aus 4.2; bewiesen ist der Mechanismus im Inneren von LCD_CAM damit nicht. **[A]**
- Ob der Neustart angenommen wird, hängt an der zeitlichen Lage der Registerzugriffe zu den Takten. Alle Takte stammen aus einem Quarz: Systemtakt des Sensors 50 MHz, Bustakt des ESP 80 MHz, CPU 240 MHz. Eine Periode des Sensortakts sind 1,6 Perioden des Bustakts. **[C]**, **[A]**
  - Ist Zeilenlänge × Zeilenzahl **durch 5 teilbar**, dauert ein Bild eine ganze Zahl von Bustakten. Jeder Bildanfang trifft den ESP dann in derselben Lage. Ist diese Lage schlecht, ist jedes Bild gefährdet: ein Stream läuft sauber oder verliert dauerhaft viele Bilder.
  - Ist es **nicht durch 5 teilbar** (so bei 1.3.0: 2044 × 783), wandert die Lage von Bild zu Bild durch fünf Stellungen. Gefährdet ist dann höchstens jedes fünfte Bild.
- Welche Lage sich einstellt, entscheidet sich beim Kamerastart und beim Stream-Start neu (dort werden Sensor und PLL neu geschrieben) und kann im Betrieb wandern: Im Durchlauf von „41" in 6.2 stieg der Verlust innerhalb von 30 s von 2 auf 14 % und verschwand mit dem nächsten Kamera-Neustart. **[M]**, Deutung **[A]**
- Wie oft eine schlechte Lage vorkommt, hängt am genauen Zeitverhalten des Treibercodes und kann sich mit jedem neuen Build verschieben. Mit dem unveränderten Treiber dieses Stands ist sie selten (4.1, 6.3).
- Für die neuen Einstellungen heißt das: **Zeilenlänge × Zeilenzahl soll kein Vielfaches von 5 sein.** Dann ist der schlimmste Fall begrenzt wie bei 1.3.0. Deshalb 801 und 421 statt 800 und 420. Der Hilfetext der Option sagt das.
- Die neue Option verursacht die Verluste nicht. Mit Sensor-Registern oder aus dem FFVR-Code heraus lassen sie sich nicht abstellen.
- Ein Fix gehört in den gemeinsamen Treiber `components/esp32-camera` (alle Boards, Kategorie B) und ist nicht Teil dieser Arbeit (Abschnitt 9).
- Für jede künftige Messung: Die Verlustrate eines einzelnen Streams sagt wenig. Vergleichen lassen sich Einstellungen und Builds nur über viele Stream-Starts.
- Nachtrag (November): Test-Builds verändern die Verlustrate selbst. Mit dem VSYNC-Zähler läuft ein Zähler am XCLK-Pin, dessen Überlauf-Interrupt starr im Takt der Kamera kommt; mit Test-Builds verlor 1.3.1 an face bis 4 %, mit dem Produkt-Image praktisch nichts (`OV3660_XCLK_NIEDRIG.md`, 6.2). Zahlen aus Test-Builds in 4.1 und 6.2 gelten deshalb nur für diese Builds. Messverfahren ohne Test-Haken und den Einfluss des Sensor-Resets beschreibt `OV3660_XCLK_NIEDRIG.md`, 6.2. **[M]**, Übertragung auf die Test-Builds dieses Dokuments **[A]**

---

## 5. Umsetzung

Neue Kconfig-Optionen im Menü „OpenIris: Camera Configuration" (`main/Kconfig.projbuild`), Kategorie A:

| Symbol | Bedeutung | ab Werk | FFVR |
|---|---|---|---|
| `CAMERA_OV3660_FRAME_TIMING` | schaltet die eigene Einstellung ein | aus | ein |
| `CAMERA_OV3660_HTS` | Zeilenlänge, Register `0x380C/0x380D`, 1404 bis 2044 | 2044 | 2044 |
| `CAMERA_OV3660_SKIP_LINES` | jede vierte statt jede zweite Zeile (`0x3815 = 0x71`) | aus | ein |
| `CAMERA_OV3660_VTS` | Zeilen je Bild, Register `0x380E/0x380F` | 783 | 421 |

Die Werte sind die Registerwerte, die am Sensor ankommen. `get_camera_clock` liest sie zurück und nennt die Bildperiode.

Für „41" statt „58" in `boards/facefocusvr/*`: `CONFIG_CAMERA_OV3660_HTS=1532`, `CONFIG_CAMERA_OV3660_VTS=801`, die Zeile `CONFIG_CAMERA_OV3660_SKIP_LINES=y` entfällt.

`CameraManager::applyOv3660Timing()` (`CameraManager.cpp`, nur mit der Option übersetzt):

- läuft nach jedem `set_framesize()`: beim Kamerastart (`setupCameraSensor()`), bei jedem Stream-Start und nach jeder Recovery (`applyFrameSize()` in `CameraCycle.cpp`, `setCameraResolution()` ohne Recovery),
- wirkt nur bei erkannter OV3660 und 320×320; andere Sensoren und Größen behalten die Werte des Treibers,
- schreibt die Schrittweite (falls gewählt), die Zeilenlänge und die Zeilenzahl über `set_reg()` des Treibers,
- rechnet die Belichtung des Profils um (Zeilen × 2044 / Zeilenlänge) und setzt sie über `set_aec_value()`; der Treiber kürzt sie auf die Zeilenzahl, und das meldet die Funktion als Fehler,
- schreibt kein Taktregister.

Ein `static_assert` prüft beim Bauen die Pause gegen die kürzeste, die am Prüfstand kein Bild verloren hat: (Zeilen je Bild − 774) × Zeilenlänge ≥ 9 × 2044, mit jeder vierten Zeile (Zeilen je Bild − 387) × Zeilenlänge ≥ 17 × 2044. 1532 × 783 baut damit nicht.

Abweichung vom Plan in einer Zeile: Statt `set_res_raw()` schreibt die Funktion nur die drei betroffenen Register. `set_res_raw()` würde im laufenden Stream das ganze Fenster und die Bildoptionen neu schreiben; getestet sind am Prüfstand genau diese einzelnen Register.

Der gemeinsame Sensortreiber (`components/esp32-camera`) und die USB-Sendestrecke sind nicht geändert. Version der FFVR-Boards: 1.3.1-rc1; die hier gemessenen Images melden sich noch als 1.3.1.

---

## 6. Abnahme

Alles auf face (OV3660); eye_R (OV2640) lief bei den fertigen Images mit, eye_L war nicht am USB. „Test-Build" ist der Endstand des Codes mit `CONFIG_CAMERA_TEST_HOOKS=y`. „Fertiges Image" ist aus den Board-Dateien gebaut, ohne Test-Haken, Debug-Log aus, Version 1.3.1; beide Varianten liegen in `../OpenIris-refbuilds/release_1.3.1_ov3660fps/`. **[M]**

### 6.1 Takte und Register

Aus `get_camera_clock` und den zurückgelesenen Registern, nach dem Flashen und nach jedem Neustart:

| | „58" | „41" |
|---|---|---|
| XCLK am Pin | 20,000 MHz (160 MHz / 8) | gleich |
| Taktregister `0x303a` bis `0x303d`, `0x3824`, `0x460c` | 00 14 21 20 0a 22, wie 1.3.0 | gleich |
| VCO / Systemtakt / Pixeltakt | 200 / 50 / 10 MHz | gleich |
| Zeilenlänge × Zeilen je Bild | 2044 × 421 | 1532 × 801 |
| Schrittweite `0x3815` | `0x71` | `0x31` |
| Belichtung | 260 Zeilen, 10,63 ms | 347 Zeilen, 10,63 ms |
| Bildperiode | 17,210 ms, 58,10 Bilder/s | 24,542 ms, 40,75 Bilder/s |
| VSYNC-Modus `0x471D` | `0x02` | `0x02` |

### 6.2 Test-Builds

| Prüfung | „58" | „41" |
|---|---|---|
| Durchlauf über die JPEG-Größen, 40 Punkte zu 5 s: fehlende Bildanfänge am Pin | −0,6 von 11 766 | 6,9 von 8258 (0,08 %) |
| Treiberfehler im Durchlauf | keine | keine |
| vom Treiber geliefert | 100,00 % | **86,7 %** (siehe unten) |
| JPEG-Größen | 2,9 bis 7,7 kB | 2,9 bis 7,6 kB |
| längste USB-Übertragung | 14,8 ms | 15,2 ms |
| 30 Stream-Starts: Einstellung und Belichtung danach richtig | 30 von 30 | 30 von 30 |
| geliefert je Stream-Start | 99 bis 100 % | 86 bis 98 % |
| 90 Kamera-Neustarts bei offenem Stream (`reinit`, `reset`, `power_cycle` im Wechsel), dazu 3 mit Taktaufzeichnung | kein Fehlstart, keine Treiberfehler, Einstellung jedes Mal richtig, mindestens 99 % geliefert in jedem 2-s-Fenster danach, langsamster 1158 ms | ebenso, langsamster 1174 ms |
| Takt am Pin während der Neustarts | durchgehend 20 MHz | durchgehend 20 MHz |
| 12 ESP-Neustarts | 12 von 12, danach je 120 von 120 Bildern in 2 s | 12 von 12, je 84 von 84 |

- In der Taktaufzeichnung von „58" steht einmal ein Fensterpaar mit 17,0 und 23,0 MHz bei unverändertem Teiler 8. Das ist das verschobene Zählfenster aus `PRUEFUNG_UVC_TAKT.md` 7.3, kein anderer Takt.
- **Zum Durchlauf von „41":** Er lief direkt nach dem Flashen. In den ersten 30 s stieg der Anteil nicht gelieferter Bilder von 2 auf 14 % und blieb dort, über den ganzen Durchlauf und die 30 Stream-Starts danach. Kein Zähler schlug an, am Pin fehlte nichts. Mit dem ersten Kamera-Neustart war es weg und kam in 93 Kamera-Neustarts und 12 ESP-Neustarts nicht wieder. Das ist der Effekt aus Abschnitt 4 in seiner starken Form: eine der fünf Lagen ist schlecht, also bis zu jedes fünfte Bild.

### 6.3 Fertige Images

| Prüfung | „58" | „41" |
|---|---|---|
| zehn Stream-Starts zu 15 s: Sekunden mit einem fehlenden Bild | 3 von 150 | 6 von 150 |
| Dauerlauf, face und eye_R gleichzeitig, 13,6 min gemessen, LED-Stufe alle 20 s anders, 12 Kamera-Neustarts je Kamera | 47 387 Bilder geliefert, Soll 47 385; kein Fenster mit einem fehlenden Bild | 33 227 geliefert, Soll 33 228; kein Fenster mit einem fehlenden Bild |
| Bildrate am Rechner | 58,10 Bilder/s | 40,75 Bilder/s |
| Treiberfehler, Panic, ESP-Neustart, USB-Suspend | keine | keine |
| Kamera-Neustarts im Dauerlauf | 12 von 12, langsamster 1157 ms | 12 von 12, langsamster 1167 ms |
| JPEG-Größen im Dauerlauf | 4,7 bis 5,7 kB | 4,6 bis 5,0 kB |
| interner Heap frei / größtes Stück | 127 kB / 31,7 kB, wie 1.3.0 | gleich |
| OV2640 an eye_R mit demselben Stand | 26,67 MHz, 62,5 Bilder/s, 12 von 12 Kamera-Neustarts, keine Fehler: wie mit 1.3.0 | gleich |

Kamerastarts mit offenem Stream, nach jedem Start 4 s gemessen, gelieferte Bilder gegen die Sensorrate:

| Image | Kamerastarts | geliefert je Fenster | Starts unter 98,5 % | zehn Stream-Starts zu 15 s: Sekunden mit einem fehlenden Bild |
|---|---|---|---|---|
| „58", fertiges Image | 150 in drei Läufen (60, 60, 30), jeweils dazu der Zustand nach dem Boot | 99,9 bis 100,4 % | keiner | 3 von 150 und 1 von 150 |
| „41", fertiges Image | 60 | 99,7 bis 100,3 % | keiner | 6 von 150 |
| Release 1.3.0 (`FFVR Face [1.3.0].bin`), zum Vergleich | 60 | 99,3 bis 100,3 % | keiner | 4 von 150 |

Die fertigen Images beider Varianten verhalten sich hier wie das Release 1.3.0. Der Zustand mit 14 % Verlust aus 6.2 ist bei ihnen nicht aufgetreten; ausschließen lässt er sich nach Abschnitt 4 für keinen der drei Stände.

### 6.4 Gegen die Kriterien aus dem Plan

| Kriterium | „58" | „41" |
|---|---|---|
| Takte unverändert | ja | ja |
| keine fehlenden Bildanfänge, keine Treiberfehler über alle JPEG-Größen | ja | ja |
| Bildrate am Rechner gleich der des Sensors | ja, bis auf die Einzelbilder aus Abschnitt 4 | ja, bis auf Abschnitt 4; einmal ein Zustand mit 14 % Verlust |
| Neustarts, neue Einstellung gilt danach wieder | ja | ja |
| Belichtung gleich | Register ja; Bild rund 5 % heller | Register ja; Bild im Dunklen 3 Stufen dunkler |
| Abstand zur Grenze | 21 Zeilen über der Stelle, an der der Sensor Bilder auslässt | Zeilenlänge 26 % über der ersten Bildänderung; Pause 2,2-mal die von 1.3.0 |
| USB: längste Übertragung bei Qualität 8 höchstens 80 % der Bildperiode | 10,7 ms von 17,2 ms: 62 % (Bilder um 5 kB) | 10,9 ms von 24,5 ms: 44 % |
| drei OV3660-Streams gleichzeitig | nicht gemessen (eye_L fehlte) | nicht gemessen |

Zum USB bei „58": Über alle Bildgrößen des Durchlaufs dauerte die längste Übertragung 14,8 ms (7,7 kB). Bilder über rund 8,5 kB passen nicht mehr in eine Bildperiode; die Bildrate fällt dann für diese Bilder, Fehler entstehen daraus nicht. **[M]**, Grenze **[A]**

---

## 7. Andere Boards

Verglichen mit `tools/compare_builds.py` gegen `../OpenIris-refbuilds/baseline5/`. **[M]**

| Stand | Boards | Ergebnis |
|---|---|---|
| Code-Commit `1326fcc`, Option überall aus | `project_babble`, `wrooms3N8R2`, `venti_N8R8`, `wrooms3QION8R2`, `wrooms3N8R8`, `wrover`, `esp_eye`, `seed_studio_xiao_esp32s3` | identisch (App, Bootloader, Partitionstabelle, `sdkconfig.h`) |
| derselbe Stand | `facefocusvr_face`, `facefocusvr_eye_L`, `facefocusvr_eye_R` | ein Byte in der App und eine Zeile in `sdkconfig.h` anders: `CONFIG_GENERAL_VERSION` „1.3.3" gegen „1.3.0". Baseline 5 ist vor dem Versions-Commit `0d4f16b` gebaut; vom neuen Code stammt kein Unterschied |
| Endstand mit Board-Dateien und Hilfetext | die acht anderen S3-Boards | identisch |
| Endstand | die drei FFVR-Boards | ändern sich wie beabsichtigt (Option ein, Version 1.3.1) |
| Endstand | `esp32AIThinker`, `esp32Cam`, `esp32M5Stack` | bauen (Arbeitskopie `wt32` mit den Änderungen des Zweigs), dieselben 30 Compiler-Warnungen wie vorher |

Mit dem Übernehmen des Zweigs ist für die drei FFVR-Boards eine neue Baseline fällig.

---

## 8. Was sich elektrisch ändert (für die EMV)

| | 1.3.0 | „41" | „58" |
|---|---|---|---|
| XCLK, VCO, Systemtakt, Pixeltakt | 20 / 200 / 50 / 10 MHz | gleich | gleich |
| Zeilenfrequenz im Sensor | 24,46 kHz | 32,64 kHz | 24,46 kHz |
| Bildfrequenz (VSYNC) | 31,24 Hz | 40,75 Hz | 58,10 Hz |
| JPEG-Daten über DVP und USB | 1 | × 1,30 | × 1,86 |

- Der Pixeltakt läuft im Kompressionsmodus 2 frei (**[D]** 5.1.2); an ihm ändert sich nichts. Die Datenleitungen und HREF schalten nur, während JPEG-Bytes ausgegeben werden; das ist mit der Bildrate häufiger. **[A]**
- Keine der beiden Einstellungen bringt eine neue Taktfrequenz. „41" ändert die Zeilenfrequenz und hat weniger zusätzlichen Datenverkehr, „58" lässt die Zeilenfrequenz und hat fast den doppelten Datenverkehr. Was davon in der Abstrahlung zählt, zeigt nur die Messung. **[A]**

---

## 9. Offen

- **Urteil über das Bild im echten Einsatz** (VR-Set, Baballonia). Baballonia liest die Kamera so schnell, wie sie liefert, und behält das jeweils letzte Bild (`OpenCvCapture.cs`); eine feste Bildrate setzt es nicht. **[C]** dort
- **Die fehlenden Einzelbilder (Abschnitt 4).** Vorschlag: `ll_cam_start()` und `ll_cam_do_vsync()` im gemeinsamen Treiber so umbauen, dass der Empfang nicht bei jedem Bild neu gestartet wird oder der Neustart nicht von Nanosekunden abhängt, und über viele Stream-Starts und mehrere Builds nachmessen. Das ändert alle Boards (Kategorie B) und braucht deine Zustimmung. Die Zähler dafür liegen als Skripte in `../OpenIris-refbuilds/pruef/fps/` (`diag_patch*.py`).
- **eye_L und ein drittes Exemplar.** Die Grenzen aus 3.1 und 3.2 stammen von zwei Sensoren, alles danach von einem. Drei OV3660-Streams gleichzeitig sind nicht gemessen.
- **Gegenprobe auf Rev.4.5.**
- **Wärme.** Alles bei Raumtemperatur.
- **EMV-Messung** mit der gewählten Einstellung.
