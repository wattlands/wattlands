# Konzept: Karte mit Umgebung statt nur Straßen

Stand: 17.12.2026. Wunsch des Users: „Die App soll nicht nur die Straßen sondern auch etwas die Umgebung
zeigen. Wo Wasser ist, wo Berge sind, wo es grün ist, wo es braun ist."

Gemeint ist die Karte oben rechts im HUD (`UWLHudWidget`, `PaintMap`): heute ein cremefarbener Grund mit
Straßenlinien, Route und Fahrerpunkt. Sie soll Gelände zeigen — Meer, Strand, Wiese, Fels, Berg, Wald — und
darüber weiter die Straßen.

## 1. Was die Karte zeigen muss

| Ebene | Farbe | Quelle |
|---|---|---|
| Meer, Seen, Flüsse | Blaugrün `#2E6F7C`, Uferkante dunkler | `AWLRoad::LandField` (Küste), Wasserflächen der Lap-Welten, `TerrainHeight < 0` |
| Strand, Kies, Lava | Sand `#D9CBA8`, Kies grau, Lava dunkel | `NetworkData.Beaches` (Küste), sonst Uferband aus der Höhe |
| Wiese / Küstengras | Grün `#6C8C4A`, heller wo flach | Höhe + Neigung + Weltpalette |
| Fels / Geröll | Graubraun `#8A7F6A` | Neigung über der Schuttschwelle (`RockSlope`) |
| Berg / Schnee | Braun `#7A6A57`, darüber Weiß | Höhe über `SnowStartM` der Welt |
| Wald | Dunkelgrün `#3F5A33` | die Streuschicht-Zonen aus `build_maps.py` (wo Bäume stehen) |
| Straßen | Weiß auf dunklem Rand wie heute | `AWLRoad`-Splines (bestehender Code) |
| Route, Fahrer, Start | Akzentfarbe / Pfeil | bestehender Code |

Nord oben, feste Skala (die Karte dreht sich nicht mit), damit man Geländeformen wiedererkennt.

## 2. Drei Wege, verglichen

**A. Top-down-Render je Welt (Editor-Kamera).** Orthographische Kamera, ein Screenshot pro Welt, in
`/Game/UI`. Schönste Bilder, aber: eigener Render-Schritt je Karte, Beleuchtung/Wetter beeinflussen die
Farben, und die Karte stimmt nur, solange niemand die Kamera verstellt. Dazu groß (4K), langsam im Bake.

**B. Aus den Daten malen (empfohlen).** Ein Editor-Python-Schritt (`Scripts/make_minimaps.py`) tastet für
jede Karte `AWLRoad::TerrainHeight` auf einem 512er-Raster ab, dazu Neigung (Differenz zum Nachbarn),
Land/Wasser aus dem Landfeld bzw. der Höhe und die Paletten der Welt (`MI_Ground_*`-Parameter: ATint,
RTint, STint, RockSlope, SnowStartM), und malt mit Pillow ein Bild: Wasser → Sand → Gras → Fels → Schnee,
darüber weich die Baumzonen. Ergebnis: `/Game/UI/Map_<Welt>` (1024×1024) plus `Map_<Welt>.json` mit
Weltursprung und Kartenbreite in Metern. Vorteile: deterministisch, ein Skript für alle zwölf Welten, keine
GPU/Beleuchtung im Spiel, dieselbe Datei kann die Website für Routenvorschauen nutzen.
Kosten: ein Bake-Schritt (~Sekunden je Welt), Genauigkeit 1024 Punkte ≈ 40 m je Pixel bei 40 km — für eine
Minikarte genug; Straßen und Route bleiben Vektorlinien darüber.

**C. Zur Laufzeit erzeugen.** Beim `BeginPlay` ein RenderTarget füllen. Kein Asset, aber C++-Aufwand,
langsam auf schwachen Geräten und ohne Vorteil gegenüber B.

**Empfehlung: B.** Dazu im HUD nur die Bildfläche austauschen: `PaintMap` zeichnet heute den Grund; neu
zeichnet es `Map_<Welt>` (auf die Kartengröße beschnitten, runde Maske, leichte Abdunklung), darüber
unverändert Straßen, Route und Fahrer. Fehlt die Textur, bleibt der heutige cremefarbene Grund — kein
schwarzes Loch.

## 3. Umsetzung in Schritten

1. **Daten:** `Scripts/make_minimaps.py` (Editor-Python, Pillow) — Raster, Neigung, Farbregeln, Baumzonen,
   Ausgabe `/Game/UI/Map_<Welt>` + JSON. Aufruf aus `build_all.sh` nach `build_maps.py` (die Karte muss
   gebacken sein, `TerrainHeight` liest die gebackene Höhe). Selftest mit fester Palette und einem
   Beispielraster (Wasser/Ebene/Berg) ohne Editor.
2. **HUD:** `UWLHudWidget::PaintMap` lädt die Textur einmal je Welt, mappt Weltkoordinaten über das
   JSON auf UV, zeichnet sie unter die Straßenlinien; Radius/Ausschnitt wie heute.
3. **Website:** nimmt dieselben PNGs für die Streckenvorschau.
4. **Abnahme:** je Welt ein Screenshot der Karte (Meer, Strand, Berg/Hügel, Wald unterscheidbar), Straßen
   und Route weiter lesbar, Karte ohne Textur fällt auf den alten Grund zurück, `check.sh --fast` grün.

## 4. Grenzen

- Die Karte zeigt nur die gespeicherte Welt, keine Live-Änderungen (Wetter, Nacht). Farbe bleibt Tag —
  Nacht wird über eine Abdunklung des Ganzen gelöst, nicht über neue Bilder.
- 1024² bei 40 km sind ~39 m je Pixel: Straßenbreiten sind darin keine Flächen, deshalb bleiben Straßen
  Linien. Für die Küste (40 × 40 km) reicht das; für kleine Welten (Spielbrett) ist es feiner als nötig.
- Andere Welten ohne `LandField` (Lap-Welten) bekommen Wasser aus `TerrainHeight < 0` — dort gibt es Seen
  und Flüsse, keine Küste; die Regel ist dieselbe.


## 5. Prototyp (18.12.2026)

`Scripts/make_minimaps.py` setzt Schritt 1 des Konzepts um: tastet Höhenfeld, Uferabschnitte, Landfeld und
Neigungen ab und malt die Karte mit Pillow. Palette: Meer türkis (heller im Flachwasser), Sand/Kies/Lava aus
den Uferabschnitten, Grün bis ~200 m, Braun ab 200 m, Fels ab der Schuttschwelle, Straßen als Linien aus
`coast_network.json`, die Gran-Fondo-Route violett. Vorschau:
`Saved/MapPreview/coast.png` (Karte) und `Saved/MapPreview/coast-hud.png` (HUD-Form mit Startpunkt).
Der Selftest läuft in `check.sh --py`.

**Alle Welten (18.12.2026).** Für die Rundenwelten gibt es kein Design-JSON, aus dem sich der Boden malen
ließe — er entsteht in `build_maps.py`. Deshalb liest `Scripts/dump_world_maps.py` die *gebackenen* Karten:
es lädt jede Map im Editor, zieht je Rasterpunkt eine Sichtlinie nach unten (nur das Landscape antwortet,
Dächer und Bäume sind ausgeblendet) und schreibt Höhenraster plus Straßen-Splines nach
`Saved/MapPreview/<Map>.json` (192 px, Abtastung alle ~100 m; `WL_MINIMAP_GRID` und `WL_MAPS` begrenzen
Lauf und Auflösung). `make_minimaps.py --world` malt daraus je Welt ein Bild, `--gallery` packt alle als
eine Seite (`Saved/MapPreview/alle-welten.html`, Bilder eingebettet). Palette je Welt aus den
`MI_Ground_*`-Tints: Grün→Trocken→Fels mit 5-%-/95-%-Normierung, Schnee ab der Schneegrenze der Welt,
Meer nur wo die Welt eines hat (Küste). Elf Welten (Menu hat keine Straße), Coast zusätzlich in 256 px.
Im HUD eingebaut (104.31): `EnsureMapTexture` lädt `/Game/UI/Map_<Welt>` einmal je Welt, `PaintMap` legt sie
unter die Straßenlinien (die jetzt den Splines folgen) und färbt im Streckenmenü die gezeigte Strecke in der
Akzentfarbe; der Fahrerpfeil entfällt, wenn eine andere als die aktive Strecke gezeigt wird.
Offen: Baumzonen als dunkelgrüne Flächen, Wege/Strecken je Route, die gemalten Straßen aus der Textur nehmen
(das HUD zeichnet sie ohnehin).
