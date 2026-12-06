# Freie Assets für die Welten — Quellenliste

Stand: 8.11.2026. Regel im Projekt: Assets sind **CC0** oder selbst gebaut. Diese Liste ergänzt `CREDITS.md` (was schon benutzt wird) um Quellen und konkrete
Kandidaten für die zwölf Welten. Jede Lizenz ist auf der Quellseite geprüft; die Angaben können sich
ändern, vor dem Herunterladen noch einmal nachsehen.

## 1. Quellen mit CC0 (erste Wahl)

| Quelle | Umfang | Lizenz | Wofür |
|---|---|---|---|
| [Poly Haven](https://polyhaven.com) | ~2 400 Assets: 997 HDRIs, 869 Texturen, 521 Modelle (Okt. 2026) | CC0 1.0, keine Nennung nötig | HDRIs für alle Welten, PBR-Texturen (Fels, Schnee, Asphalt), Modelle (Bäume, Fels, Pflanzen, Straßenmöbel, modulare Fassaden) |
| [ambientCG](https://ambientcg.com) | 2 902 Assets (Okt. 2026) | CC0 1.0 | Materialien (Dachziegel, Holz, Putz, Kies, Eis), 3D-Fels (3DRock001–004), Gaea-Terrains (Terrain001–003), Fassaden |
| [Quaternius](https://quaternius.com) | ~60 Packs, low-poly | CC0 1.0 | Tiere animiert (Farm Animal Pack: Kuh, Pferd, Schaf, Schwein, Lama, Hund), Menschen, Fahrzeuge, Gebäude, Weltraum |
| [Kenney](https://kenney.nl/assets) | 60 000+ Assets in Packs | CC0 1.0 | Städte (City Kit), Straßen (3D Road Tiles), Space Station Kit, UI, Audio |
| [Poly Pizza](https://poly.pizza) | 7 000–10 000 low-poly Modelle | je Modell CC0 **oder** CC BY 3.0 | einzelne Requisiten (Kakteen, Möbel, Fahrzeuge); Lizenz pro Modell prüfen |
| [OpenGameArt](https://opengameart.org) | ~5 800 CC0-Audio, viele 3D-Packs | je Asset, oft CC0 | Musik, Geräusche, einzelne Modelle; Lizenzfeld pro Seite prüfen |
| [Sketchfab](https://sketchfab.com/search?features=downloadable&licenses=cc0) | groß, CC0-Anteil klein | je Modell | einzelne Scans (Fels, Statuen); CC0-Filter setzen, Konto nötig |
| [Blender Studio](https://studio.blender.org) | Asset-Bündel | CC0 1.0 | Human Base Meshes (schon im Einsatz), weitere Bündel |
| [KayKit](https://kaylousberg.itch.io) | mehrere Packs | CC0 1.0 | stilisierte Gebäude/Requisiten als Ergänzung zu Kenney |

**Wichtig für den Stil:** Quaternius, Kenney, KayKit und Poly Pizza sind **low-poly/stilisiert**. Die
Alpenwelten (Stelvio, Sella), Küste und Wüste sind fotoreal gebaut (Nanite/Lumen) — dort passen sie nur
als Ferndecko, Platzhalter oder gar nicht. Für Neon, Station und Teile der Stadt sind sie dagegen eine
gute Abkürzung. Fotoreal und CC0 sind Poly Haven, ambientCG und einzelne Sketchfab-Scans.

## 2. Pro Welt: was fehlt und woher

Spalte „Bauen" heißt: bleibt nach der Prüfung prozedural (`make_*_models.py`), weil es kein passendes
CC0-Asset gibt.

| Welt | Fehlt heute | Quelle | Beispiel-Assets | Bauen |
|---|---|---|---|---|
| **Alpen (Stelvio, Sella)** | Lärchen und Zirben, alpine Blütenpolster, Kühe, Schafe, Murmeltier, Wanderer, Hütten | Poly Haven, Quaternius | `larch` gibt es nicht → Bauen; `quiver_tree_01/02` als Notlösung; Quaternius Farm Animal Pack (Kuh, Schaf), Animated Animals (Vogel); `namaqualand_*`-Fels als Felsersatz prüfen | Lärchen, Zirben, Latschen, Blütenpolster, Hütten, Kehrenschilder |
| **Sella Ronda** | Dolomiten-Felswände, Schutthalden, Herbstlaub, Pässe | Poly Haven, ambientCG | `coastal_cliff_04`, `namaqualand_cliff_01/02`, `mountainside`, `boulder_01`; ambientCG `Terrain001–003`, `3DRock001–004`; Herbst-HDRIs | Felswände in eigener Geometrie, Steinmauern, Schilder |
| **Dschungel** | Dickicht, Tiere, Wasser, Lichtstimmung | Poly Haven, Quaternius | vorhandene `island_tree_*`, `fern_02`, `shrub_02`; Quaternius Stylized Nature MegaKit (116 Modelle) für Hintergrund; Animated Animals (Affen, Vögel), Wassertexturen | Lianen, Tempel, Bodendecker |
| **Stadt** | komplette Gebäude, Verkehrszeichen, Müll, Markisen, Passanten | Poly Haven, Kenney, Quaternius | `modular_urban_apartments_facade`, `modular_factory_facade`, `modular_fire_escape`, `modular_chainlink_fence`, `rolling_shutter_doors`; Kenney City Kit + 3D Road Tiles (302), Toy Car Kit; Quaternius Ultimate Modular Men/Women | Fensterlogik, Markisen, Schilder |
| **Küste** | Hafenkräne, Boote, Möwen, Strandgut | Poly Haven, Quaternius | `dutch_ship_medium` (da), `modular_wooden_pier`, `coastal_cliff_04`, `sand_rocks_small_01`; Quaternius Animated Animals (Vogel) | Kräne, Netze, Strandgut |
| **Dörfer** | komplette Häuser, Zäune, Brunnen, Wäsche | Poly Haven, Quaternius, Kenney | `modular_wooden_pier`, `stone_fire_pit`, `large_iron_gate`; Quaternius Modular Medieval Buildings (60) und Farm Buildings (13) — stilisiert, nur als Platzhalter; Kenney Nature Kit | Fassaden mit Fensterlogik, Zäune, Brunnen |
| **Wüste** | Kakteen, Fels, Dünen, Hitze-Dunst | Poly Haven, ambientCG, Poly Pizza | Namaqualand-Sammlung (30+ Scans trockener Pflanzen und Fels), `sand_rocks_small_01`; ambientCG Wüsten-Terrain; Quaternius-Kaktus über Poly Pizza | Dünenform, Karawane |
| **Eis** | Eisberge, Spalten, Schneeverwehungen, Pinguine | Poly Haven, ambientCG | `snow_02` (da), `moon_rock_01/03/06` als Eisblock-Ersatz prüfen; ambientCG Eis-/Schnee-Materialien; Polar-HDRIs | Eisberge, Spalten, Pinguine |
| **Neon** | Reklametafeln, Fahrzeuge, Straßenmöbel | Kenney, Quaternius | Space Kit, Toy Car Kit; Leuchtreklame als eigenes Material/Textur | Reklamen (eigene Schriftzüge!) |
| **Raumstation** | Module, Schiffe, Erde, Sterne | Kenney, Quaternius, NASA | Space Station Kit (80–100 Module), Space Kit (150+), Quaternius Ultimate Spaceships; NASA Blue Marble/Black Marble, Deep Star Maps 2020 | Innenausbau, Anzeigen |
| **Menü** | Hintergrundbilder, HDRIs | Poly Haven | HDRIs | Layout |

## 3. HDRIs und Himmel

Poly Haven liefert 997 CC0-HDRIs (bis 16k), passend für jede Tageszeit und Jahreszeit, u. a.
`kloofendal_48d_partly_cloudy`, `venice_sunset`, `dikhololo_night`, `satara_night`. Das ersetzt kein
Wetter, aber Licht und Reflexionen. Auswahl über die API (`https://api.polyhaven.com/assets?type=hdris`).

## 4. Ton und Musik

Das Spiel erzeugt Musik und Geräusche bisher synthetisch (`CREDITS.md`). Echte Aufnahmen wären eine
Aufwertung, kosten aber Lizenzpflege:

| Quelle | Inhalt | Lizenz | Hinweis |
|---|---|---|---|
| [Freesound](https://freesound.org) (CC0-Filter) | Natur, Kuhglocken, Kette, Freilauf, Wind | CC0 1.0 | Konto für manche Downloads; Beispiel: „CC0 Nature“ (PuzzleAudio), „Cow Bells“ (Fabrizio84), „Bicycle Pedalling Rolling Braking“ (Rudmer_Rotteveel) |
| [Sonniss GDC-Bundles](https://sonniss.com/gameaudiogdc/) | 200+ GB Effekte, 2015–2026 | eigene Royalty-Free-Lizenz, **nicht CC0** | Nutzung im fertigen Spiel erlaubt, Weiterverkauf als SFX und KI-Training verboten |
| [OpenGameArt](https://opengameart.org) (CC0) | Musik | je Asset CC0 | z. B. „First Light Particles“ (Yoiyami), „Elective Cave“ (Pro Sensory), „Vintage Menu“ (iamoneabe) — Lizenzfeld prüfen |
| [Kenney Audio](https://kenney.nl/assets?type=audio) | UI, Jingles, Effekte | CC0 1.0 | wenig komplette Musik |
| ~~FreePD~~ | Public-Domain-Musik | — | **seit 2025 offline**, nicht mehr einplanen |

## 5. Frei, aber nicht CC0 — nur mit Entscheidung des Users

Diese Quellen sind kostenlos, erfüllen aber die Projektregel nicht. Sie stehen hier, damit die
Entscheidung bewusst fällt:

| Quelle | Lizenz | Grenze |
|---|---|---|
| [Fab](https://www.fab.com) (Epic) | Fab Standard License | Nutzung im Spiel erlaubt, **kein** Weitergeben als Asset; kein GPL/CC-BY-SA daneben. Beispiel: „Dolomites – Free Mountain/Cliff Tileable Surface“ (8K, gratis) — fotoreal und genau passend, aber nicht CC0 |
| Epic Content License (Megascans, MetaHuman, Marketplace) | UE-only | Quellformat nicht weitergeben; nicht ins öffentliche Repo |
| NASA (Blue Marble, Deep Star Maps) | gemeinfrei (US), Nennung erwünscht | keine NASA-Logos, kein Eindruck der Billigung; für Station und Erde gut |
| Sketchfab CC BY | Namensnennung | nur mit Eintrag in `CREDITS.md`; Alltagsrequisiten sind dort selten CC0 |
| Pixabay/Pexels | eigene Content-Lizenz | **nicht** CC0, Weitergabe als Asset eingeschränkt — nicht verwenden |

## 6. Fallen

- **FreePD ist tot** (2025 abgeschaltet); Ersatz ist OpenGameArt mit CC0-Filter.
- **OpenGameArt und Poly Pizza mischen Lizenzen** pro Asset — immer das Lizenzfeld der Einzelseite
  lesen, nicht die Kategorie.
- **Sketchfab** braucht für den API-Weg ein Token; CC0-Treffer sind überwiegend Museums-Scans, keine
  Alltagsrequisiten.
- **Poly Haven hat keine Menschen und keine Lärchen**; Architektur dort ist modular (Fassaden, Türen,
  Zäune), keine fertigen Häuser.
- **Stilisierte Packs** (Quaternius, Kenney, KayKit) neben fotorealem Gelände wirken wie zwei Spiele.
  Entweder nur im Hintergrund oder gar nicht.
- **OpenStreetMap** ist ODbL (Namensnennung + Share-alike) und damit kein Asset-Ersatz für Grundrisse.

## 7. Nächste Schritte

1. Kandidaten aus Abschnitt 2 in `Scripts/fetch_assets.py` aufnehmen (Poly Haven über die API,
   ambientCG über `ambientcg.com/get?file=<ID>_2K-JPG.zip`).
2. Import über `Scripts/import_assets.py`, danach `Scripts/setup_materials.py` prüfen.
3. Neue Quellen in `CREDITS.md` eintragen — CC0 verlangt es nicht, das Projekt nennt sie trotzdem.
4. Für die Alpen zuerst entscheiden: fotoreal bauen (wie bisher) oder stilisierte Packs fürs
   Ferndecko zulassen. Das ist eine Gestaltungsentscheidung, keine Lizenzfrage.

**Stand 8.11.2026:** Punkte 1–3 sind für die Alpenwelten (Alpen, Stelvio, Sella) erledigt.
In `fetch_assets.py` stehen 14 fotorealistische Modelle — Felswände (`rock_face_01`, `rock_face_02`,
`namaqualand_cliff_01`), Felsbrocken und Steinfelder (`namaqualand_boulders_01`, `namaqualand_rocks_01`,
`namaqualand_stones_01`, `rock_07`, `rock_09`) und Wiesenbewuchs (`weed_plant_02`, `shrub_03`,
`shrub_04`, `dandelion_01`, `grass_medium_01`, `dry_branches_medium_01`) — platziert über die Helfer
`alpine_rock()` und `alpine_meadow()` in `Scripts/build_maps.py`. Die übrigen Welten aus Abschnitt 2 stehen
weiter offen.
