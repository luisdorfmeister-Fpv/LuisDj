# LuisDJ

![LuisDJ](assets/cover.png)

Einfaches DJ-Programm fuer Pioneer DDJ-FLX6 und DDJ-200 (C++ / JUCE 8).

## Bauen mit GitHub
1. Neues Repository anlegen und ALLE Dateien hochladen (auch den Ordner `.github`).
2. Reiter **Actions** oeffnen, den Lauf "Build" abwarten (ca. 10-15 Minuten).
3. Unten unter **Artifacts** `LuisDJ-Windows` oder `LuisDJ-macOS` herunterladen.

## Lokal bauen
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

## Neu in 1.0
- Eigenes LuisDJ-Design mit Logo, Startbild und App-Symbol.
- **VISUALIZER:** eigenes Fenster. Klick = Stil (Balken, Kreis, Welle), F oder Rechtsklick = Vollbild, Esc = zu.
- Titel aus der Liste (oder aus dem Explorer) auf ein Deck ziehen; Samples auf ein Pad ziehen.
- Titelsuche, Hilfe-Knopf, Audio und "MIDI lernen" unter "Einstellungen".

## 1.1
Flaches Design im Stil klassischer DJ-Software, virtuelle Plattenteller, Ordner-Spalte, BPM/Tonart/Laenge
in der Liste (nach dem ersten Laden) und eine Animation beim Anstecken des Controllers.

## Audio
Der Ton geht ueber den PC (Standard-Ausgabe), nicht ueber die Soundkarte des FLX6.
Unter Einstellungen > Audio-Ausgabe kann man das Geraet wechseln. Vorhoeren braucht eine Ausgabe mit 4 Kanaelen.

## Controller
- Wird automatisch erkannt (Name enthaelt "DDJ"). rekordbox/Serato/Mixxx vorher schliessen.
- DDJ-FLX6: MIDI-Werte aus https://github.com/jrasko/DDJ-FLX6-Mixxx-mapping
- DDJ-200: MIDI-Werte aus dem Mixxx-Mapping. Liste scrollen: Shift + Jogwheel. Laden: Shift + Kopfhoerer.
- Falsche Taste? Aktion und Deck waehlen, "MIDI lernen", Taste bewegen.

## Bedienung
- **Scroll-Knopf:** drehen = Liste scrollen, druecken = zwischen Titel und Samples wechseln.
  LOAD laedt den markierten Eintrag auf das Deck (nur wenn das Deck steht).
- **AUTO SYNC:** alle Decks folgen Tempo und Beat des Master-Decks. Der Tempo-Regler wirkt dann nur am Master.
- **Merge FX:** Auswahl-Knopf = ECHO / REVERB / ROLL / NOISE, Regler druecken = an/aus, drehen = Staerke.
  Oben "FX aus: Titel ENDET / laeuft WEITER" legt fest, was beim zweiten Druecken passiert.
  Shift + Druecken laesst den Titel immer weiterlaufen.
- **Samples:** "Sample-Ordner" waehlen, die ersten 16 (max. 60 s) liegen auf den Pads (FLX6: SAMPLER-Modus).
  Klick = Start, Shift+Klick = Stopp, Sample auf ein Pad ziehen = neu belegen.
- **Tonart:** steht im Deck, z.B. "Am 8A" (Camelot). Ist eine Schaetzung und gilt fuer das Originaltempo.

## Tasten am DDJ-FLX6
- **HOT CUE:** Pad setzt/springt, Shift+Pad loescht. Bei SYNC bleibt das Deck nach dem Sprung im Takt.
- **PAD FX (halten):** 1 Roll 1/2, 2 Roll 1/4, 3 Roll 1/8, 4 Trans, 5 Echo, 6 Reverb, 7 Flanger, 8 Brake.
- **BEAT JUMP:** -1 +1 -2 +2 -4 +4 -8 +8 Beats.
- **BEAT LOOP (Shift+BEAT JUMP):** 1/4 bis 32 Beats.
- **IN / OUT:** Loop setzen; IN lang halten = 4-Beat-Loop. **RELOOP/EXIT:** raus bzw. letzten Loop wieder.
- **CUE/LOOP CALL:** Loop halbieren / verdoppeln.
- **Beat FX (FX1 und FX2):** FX SELECT waehlt Echo, Reverb, Roll, Noise, Trans, Flanger, Delay, Ping Pong,
  Phaser, Crush; CH SELECT das Ziel; BEAT 1/4 bis 32; LEVEL/DEPTH die Staerke; ON/OFF an/aus.
- **Release FX (Shift+ON/OFF halten):** Bremse wie beim Plattenspieler.
- **TAP/AUTO:** Knopf TAP im Programm (Shift+Klick = AUTO) oder per "MIDI lernen" auf eine Taste legen.
- Nicht belegt: Keyboard, Key Shift, Sp. Scratch, Memory, Jog Cutter.

## Fehlt noch
Keylock (Tempo aendert auch die Tonhoehe), Stems, Aufnahme, Speichern der Hotcues.

## Lizenz
Nutzt JUCE (AGPLv3). Wenn du das Programm weitergibst, muss der Quellcode unter AGPLv3 offen sein.
