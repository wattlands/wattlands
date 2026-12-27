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

## 1a. Suchen: `Scripts/find_assets.py`

Statt die Quellen von Hand zu durchklicken, fragt ein Skript sie ab und nennt zu jedem Treffer
Lizenz, Formate und **was bis `/Game` noch fehlt** — die Spalte `convert`:

```sh
python3 -I Scripts/find_assets.py palm                     # alle Quellen
python3 -I Scripts/find_assets.py rock --kind material --source ambientcg --limit 5
python3 -I Scripts/find_assets.py "larch tree" --cc0 --json > hits.json
python3 -I Scripts/find_assets.py --refresh --source fab "palm"
```

| Quelle | Weg | Lizenz | Konvertierschritt |
|---|---|---|---|
| Poly Haven | JSON (`api.polyhaven.com/assets?t=models\|textures\|hdris`), ganzer Katalog je Art | CC0 | `-` — glTF geht direkt in `import_assets.py` |
| ambientCG | JSON (`api/v2/full_json`); die API kennt keine 3D-Modelle, das Skript liest nur Materialien und HDRIs (Terrains sucht es nicht) | CC0 | `-` — JPG/PNG-Zips bzw. EXR/HDR |
| Fab | inoffizieller Endpunkt `fab.com/i/listings/search`; ohne `--paid` nur kostenlose Angebote | je Angebot — meist `Fab CC-BY`, sonst Fab Standard; die Spalte `licence` liest es aus dem Listing | `Vault (.uasset)` — Launcher-Vault, **kein** Umbau; FBX/OBJ über Blender |
| Sketchfab | JSON (`api.sketchfab.com/v3/search`), nur herunterladbare Modelle | je Modell (Spalte `licence`), `--cc0` filtert | `GLB archive (account/token)` — Konto nötig |
| Quaternius | statische Packliste der Startseite | CC0 | `FBX/OBJ -> GLB (Blender)` |
| OpenGameArt | HTML der Suchseite (3D-Filter) | je Asset, oft CC0 | `unpack, OBJ/FBX -> GLB (Blender)` |

Antworten liegen 14 Tage unter `Saved/AssetSearch/` (Schlüssel ist ein Hash der URL); `--refresh`
lädt neu, `--offline` verbietet das Netz. `--kind model|material|hdri` grenzt Poly Haven und
ambientCG ein; Sketchfab und Quaternius kennen nur Modelle und fallen bei `material`/`hdri` weg,
Fab liefert seine Angebote unabhängig von der Art. `--cc0` lässt nur Treffer mit maschinenlesbarem
CC0-Label durch — Fab (kostenlos ist ein Preis, keine Lizenz) und OpenGameArt (Lizenz je Seite)
fallen damit heraus; für das öffentliche Repo ist genau das gewollt. `--json` gibt die Treffer
maschinenlesbar aus. Der Selftest (`--selftest`) läuft in `check.sh --py` und prüft die Parser
gegen feste Beispiele.

**Nicht automatisiert**, weil ohne API oder nur gegen Schlüssel/Konto: Kenney (die Suche läuft im
Browser, keine Liste im HTML), KayKit (itch.io), Poly Pizza (API-Schlüssel), Freesound (Konto),
Sonniss (Jahres-Zips). Für diese bleibt die Handsuche über die Links in Abschnitt 1 — das Skript
gibt die Treffer der anderen Quellen trotzdem mit aus, wenn eine davon nichts liefert.

**Konvertieren.** Alles, was nicht glTF ist, geht durch Blender: `make_fab_models.py` und
`make_palm_models.py` lesen FBX/OBJ und schreiben GLB (FBX bringt 0,01 Skala mit, der Faktor
**multipliziert** sie), `.blend` wird in Blender geöffnet und exportiert. Fab-Pakete sind die
Ausnahme: sie kommen als `.uasset` über den Launcher-Vault und werden nicht umgebaut — der
Ordner muss dabei seinen Originalnamen behalten (Abschnitt 5b).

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

Die Musik ist ein eigener Titel, die Umgebung der Welten kommt seit 108 aus CC0-Aufnahmen von Freesound und
OpenGameArt (`CREDITS.md`, `Scripts/make_ambience.py`); nur die Fahrgeräusche erzeugt das Spiel selbst. Quellen für mehr:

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

## 5a. Inselküste (Phase 104): Kandidaten, Stand 11.12.2026

Gesucht über die Poly-Haven-API, die Sketchfab-Suche (Filter CC0, herunterladbar) und die ambientCG-API.
„fetch“ heißt: Poly Haven/ambientCG, kommt in `Scripts/fetch_assets.py`. „Hand“ heißt: Sketchfab, von Hand nach
`RawAssets/Sketchfab` laden wie die Autos (87.9). „Bauen“ heißt: kein CC0-Treffer, eigenes Blender-Skript.

| Bedarf | Kandidat | Quelle, Lizenz | Weg |
|---|---|---|---|
| Klippen der Kaps und Inseln | `coastal_cliff_01`, `coastal_cliff_02`, `coastal_cliff_04` (schon für die Alpen genannt) | Poly Haven, CC0 | fetch |
| Felsen in der Brandung, Uferlinie | `coast_rocks_01/02/03/05`, `coast_land_rocks_02/03/04`, `coast_line_01/02`, `sand_rocks_small_01` | Poly Haven, CC0 | fetch |
| Lavastrand, Felsen der Faro-Insel | Basalt-Scans „A'a Lava Rock“, „Pahoehoe lava rock“, „Scoria“ (Gesteinsproben, als Brocken skaliert) | Sketchfab, DigitalAtlasOfAncientLife, CC0 | Hand; schwarzer Sand als dunkle Variante von `coast_sand_02` im Material |
| Sandstrände, nasser Saum | `coast_sand_01` (da), `coast_sand_02/03/05`, `damp_beach_sand`, `damp_sand`, `shell_floor_01` | Poly Haven, CC0 | fetch |
| Kiesbucht Cala Bianca | `clean_pebbles`, `large_pebbles`, `pebbles`, `low_tide_rocks` | Poly Haven, CC0 | fetch |
| Steg, Mole aus Holz | `modular_wooden_pier`; Deck `wood_floor_deck`, `weathered_planks` | Poly Haven, CC0 | fetch |
| Kaimauer, Mole aus Stein | `seaworn_sandstone_brick`, `seaworn_stone_tiles`, `large_sandstone_blocks` | Poly Haven, CC0 | fetch; Mole selbst als Geometrie |
| Promenade, Ortsplätze | `herringbone_pavement`, `patterned_terracotta_tiling`, `terracotta_floor_tiles`, `cobblestone_floor_05` | Poly Haven, CC0 | fetch |
| Dächer und Putz der Orte | `clay_roof_tiles`, `roof_tiles` (Terrakotta), `white_stucco`, `white_plaster_rough_01`; ambientCG `RoofingTiles013A`, `PaintedPlaster015` | Poly Haven, ambientCG, CC0 | fetch |
| Fischerboote am Kai | „Venus“, a Shetland fourareen (50 k Dreiecke, Holz-Ruderboot); „Mary Chalmers“ (Jolle); „Traditional Boatbuilding: skiffs“ | Sketchfab, Scottish Maritime Museum, CC0 | Hand; Museumsscans, Ständer abschneiden |
| Größere Schiffe draußen | `dutch_ship_medium` (da), `dutch_ship_large_01/02`, Beiboot `ship_pinnace` | Poly Haven, CC0 | fetch; historisch, passt zur Kulisse, nicht in die Marina |
| Fahrwasser, Hafenkram | `lateral_sea_marker` (da), `ocean_buoy`, `lifebuoy`, `wooden_crate_01/02`, `wooden_barrels_01`, `plastic_crate_01/02`, `Barrel_01` | Poly Haven, CC0 | fetch |
| Netze und Taue | ambientCG `Net001A`–`Net004B` (Alpha-Netz), `Rope001`–`Rope003`; Scan „Fishing Rope“ (5 Mio. Dreiecke, zu schwer) | ambientCG, CC0 | fetch als Material; Netzhaufen und Leinen selbst modellieren |
| Weinberge | `wine_barrel_01` als Deko; Rebstöcke: kein Treffer | Poly Haven, CC0 | Rebzeilen bauen (Pfahl, Draht, Laub aus ambientCG `LeafSet017`/`029`) |
| Macchia, Bodendecker | vorhanden: `shrub_02`, `jacaranda_tree`, `tree_small_02`; dazu `crystalline_iceplant` (Mittagsblume, typisch an Mittelmeerküsten) | Poly Haven, CC0 | fetch |
| Kakteen am Kap | Feigenkaktus-Scans (`Opuntia dillenii`, 1,9–2,7 Mio. Dreiecke) | Sketchfab, ffishAsia, CC0 | Hand; nur mit starker Reduktion, sonst weglassen |
| **Palmen** (Küstenstraßen, Strand) | „Free Palm Treez V3“ von Nobiax (fünf Palmen, OBJ + 2 048er Karte) — 104.23 | OpenGameArt, CC0 | fetch; `make_palm_models.py` konvertiert nach GLB, `palm_tree_bark` bleibt als Rinde ungenutzt |
| **Moderne Boote** (Yachten, Fischkutter) | keiner | — | **Bauen** oder Fab nach Entscheidung (Abschnitt 5) |
| **Leuchtturm** | keiner (nur Requisiten der Poly-Haven-Sammlung „Project Lighthouse“) | — | **Bauen**: Turm aus Ringen, Laterne, Galerie |
| **Brücken** (Balken, Hänge, Bogen, Stege) | keiner | — | **Bauen** (schon in Phase 87 als Eigenbau festgelegt) |
| **Strandmöbel** (Schirme, Liegen, Rettungsturm) | keiner | — | **Bauen**: einfache Geometrie, Stoff aus ambientCG `Fabric0xx` |
| **Salinen** | keiner | — | **Bauen**: flache Becken, Salzhaufen im Material |
| Zypressen, Olivenbäume | Treffer nur von `noobozkurt` (seit 30.11.2026 Dutzende Bäume in Serie, 0 Likes, daneben „Luffy Kart“) | Sketchfab, als CC0 markiert | **nicht verwenden**: Herkunft unklar (vermutlich generiert, eine Figur aus einem fremden Werk); Ersatz `tree_small_02` wie heute |

**Entscheidung des Users vom 11.12.2026: Fab/Megascans ist zugelassen.** Damit kommen Palmen, Zypressen, Pinien,
Olivenbäume und moderne Boote aus Fab, wo es dort passende freie Assets gibt; die „Bauen“-Zeilen oben gelten nur
noch für das, was auch Fab nicht hat. Grenzen aus Abschnitt 5 bleiben: Fab-Rohdateien nur in `RawAssets/` und
`Content/`, nie ins öffentliche Repo (`export_public.sh` bricht sonst ab), kein Weitergeben als Asset. Jedes
benutzte Fab-Asset kommt mit Titel, Link und Lizenz in `CREDITS.md`.

Fab-Prüfung vom 11.12.2026 (Listings einzeln geöffnet; die Fab-Suche selbst war nicht abfragbar, die Funde kommen
aus der Websuche und sind deshalb lückenhaft). Megascans ist seit dem 5.11.2026 ganz kostenlos (Fab Standard
License, KI-Training erlaubt). **Entscheidung des Users vom 11.12.2026: nur kostenlose Assets, nichts, was Geld kostet.**

| Bedarf | Fab-Fund | Preis | Bewertung |
|---|---|---|---|
| Palmen | Megascans [Sago Palm](https://fab.com/listings/2ad449d0-d9e4-4151-a826-936c9758903a), [Fan Palm Stems](https://fab.com/listings/201a6e11-b4c2-4a7c-a23d-27e2a651c0cf), [Dry Fan Palm Stems](https://fab.com/listings/dbf5e9da-8149-47f4-8b1c-9797838d3e49) | frei | nur Blatt-/Wedel-Atlanten, keine ganzen Bäume. Palme also weiter selbst bauen, aber mit diesen Atlanten statt eigener Wedel |
| Palmen | Megascans [Alexandra Palm](https://www.fab.com/listings/de222652-2e7f-45e0-9710-0bbed55a753e) | frei | FBX/glTF, ob ganze Pflanze oder Atlas, sagt die Seite nicht: nach dem Herunterladen prüfen |
| Ufer- und Strandfelsen | Megascans [Beach Rock Formation](https://www.fab.com/listings/1540e993-295d-4148-ac11-6b74bdf0d731) (6,9 m, FBX/GLB) und weitere „Beach Rock“-Scans | frei | gut; Ergänzung zu den Poly-Haven-Küstenfelsen |
| Bäume | Megaplants [Baltic Pine](https://www.fab.com/listings/a2b04e81-5075-479f-a9d2-4940022f330a), [Japanese Cypress](https://www.fab.com/listings/0843f3cf-41c1-4980-b46a-3df5742ddaef) | frei | ganze Bäume, aber nur USD/Unreal und mit den experimentellen Plugins Procedural Vegetation Editor und Nanite Foliage; keine Mittelmeerarten (keine Pinie, keine Säulenzypresse, kein Olivenbaum) |
| Macchia, Agaven | Project Nature [Mediterranean Vegetation: Plant Pack I](https://www.fab.com/listings/41b3889d-1a98-41e1-850e-c8b417840da0) (21 Pflanzen, Agave) | frei | passt genau; beim Abruf „in dieser Region nicht verfügbar“, im Fab-Konto des Users prüfen |
| ganze Mittelmeerküste | CropCraft [Ionian Coast](https://www.fab.com/listings/0a11fc02-df87-4182-936d-d7ba44849946) (Fels, Klippen, Inselchen, trockene Macchia, PCG) | 32,51 € | verworfen: kostet Geld |
| Mittelmeerlandschaft | LUZ Studio [Mediterranean landscape](https://www.fab.com/listings/b53414dc-e648-4d86-9787-424512057aa8) (Büsche, Gräser, Mohn, Steine) | 37,16 € | verworfen: kostet Geld |
| Fischerboot | 3D Artistry [Traditional Wooden Fishing Boat](https://www.fab.com/listings/10096d33-35e5-49c0-8023-a22b6e5f4f8c) | 19,50 € | verworfen: kostet Geld; stattdessen die Museums-Scans von Sketchfab |
| Yachten, Leuchtturm | kein freier Fund | — | weiter **Bauen** |

## 5b. Fab-Katalog, alle Welten (Prüfung 15.12.2026)

Eine Liste von 53 Fab-Listings wurde einzeln geprüft (Preis, Stil, Weltbezug, Lizenz). **Alle sind kostenlos**;
die Regel aus 5a („nur was nichts kostet") bleibt damit gewahrt. Aufnahme in den Weltenbau nur, wenn das Asset
den fotorealen Nanite/Lumen-Stil der Alpen- und Küstenwelten trifft — stilisierte Packs neben gescanntem
Gelände sehen aus wie zwei Spiele (Abschnitt 6).

**Technischer Weg** (Stand 15.12.2026): Nicht-UE-Formate (FBX, OBJ, glTF) liefert die Website auch ohne
Konto als ZIP — das geht nach `RawAssets/FabIncoming`/`RawAssets/FabModels` und durch die Blender-Konverter
(`make_palm_models.py`, `make_fab_models.py`). UE-Format-Pakete (Materialien, Projektpakete) gibt es **nur im
Epic Games Launcher**: der verlangt ein Projekt, das er kennt, deshalb liegt ein Stub unter
`~/Documents/Unreal Projects/Wattlands/`; der Paket-Cache landet unter dem benutzerdefinierten Ort
`/Users/Shared/UnrealEngine/Launcher/VaultCache/` und wird per `mv` nach `Content/` übernommen — unter dem
**Original-Ordnernamen**, weil die Materialien der Packs ihre Texturen unter diesem Pfad suchen. Einzelheiten
und die Fallen stehen in `Docs/technik.md` (94.9/5b).

### Klare Treffer

| Bedarf | Fab-Fund | Welt | Anmerkung |
|---|---|---|---|
| Palmen, ganze Bäume | [Realistic Palm Model](https://www.fab.com/listings/4320bd1a-a437-421f-a9ee-0f91bd55fe2b) (Next Spring) | Küste | high-poly FBX; schließt die Lücke aus 5a (dort gab es nur Wedel-Atlanten) |
| Palmen, Ergänzung | [Livistona Chinensis – Fan Palm](https://www.fab.com/listings/478c95c6-c8e4-4d44-9853-c4481d211d8a) (AllQuad) | Küste | 62 k Dreiecke, aber nur 1K-Texturen → mittlere Distanz |
| Straßenbelag | [Roads 05 – Scanned Photogrammetry Materials](https://www.fab.com/listings/c3c8f49c-c7d1-4b7e-9ef0-4b57bedbee0f) (ScansMatter) | alle | 7 kachelbare 8K-Materialien (Asphalt, Teer), triplanar; größter Einzelgewinn, das Spiel *ist* Straße |
| Küste, Hafen | [Smuggler's Cove Asset Pack](https://www.fab.com/listings/a0935013-5959-47c2-97d9-75478ded0e6b) (Poly Haven) | Küste | Steg-/Mole-Baukasten, Hafenrequisiten, Pflanzen, Küstenterrain; Schiffe 17. Jh. → Kulisse, nicht Marina |
| Wüste | [Realistic Desert Pack](https://www.fab.com/listings/3d1ccab4-8a4c-470f-a5b8-4a91ca5040d1) (DigitalTris Studio) | Wüste | 4×4 km Dünenlandschaft, 16 Felsarten, 8 Ground-Texturen, Pivot-Painter-Bewuchs |
| Laubbaum, fotoreal | [KV Beech Tree 01](https://www.fab.com/listings/fb155516-1b56-47b9-82ae-bba8343fad9b) (Kraynikkk) | Alpen, Dörfer | 1,6 Mio. Dreiecke, Nanite, Wind, Jahreszeiten, Niagara-Laub |
| Laubbaum, fotoreal | [HighPoly Tree Model](https://www.fab.com/listings/2f1f43fe-fd59-42ff-967d-c8eb1a0785e7) (Next Spring) | Alpen, Dschungel | ~500 k/Tree, Lumen/Nanite, je ein Blatt- und Stamm-Material |
| Wald | [European Forest Environment](https://www.fab.com/listings/c849e5f2-fb4a-4c22-ae57-36cb904a8a7c) (Blackridge) | Alpen, Dörfer | 29 Meshes, UE-nativ, PCG-tauglich |
| Nadelwald, Ferne | [Pine Tree Pack (Imposter)](https://www.fab.com/listings/1be6afff-f5db-4a8b-9fa3-ba554b9fe3f6) (Next Spring) | Alpen | Billboards für Lärchen/Zirben im Hintergrund |
| Fels, Klippen | [Cliff Rock Boulder Field](https://www.fab.com/listings/31a6384e-d154-4c03-bf1b-1b7e99a69089) (PersScans) | Alpen, Sella | Pyrenäen-Scan, 8K albedo/normal/roughness, FBX+OBJ+Blend |
| Beton | [Concrete 07 – Scanned Photogrammetry](https://www.fab.com/listings/4d4f8296-6d92-4839-85a6-6858662af969) (ScansMatter) | Stadt, Dörfer, Küste | 5 Materialien 8K: Stützmauern, Tunnelportale, Kaianlagen |
| Steinmauern | [Beige stone wall](https://www.fab.com/listings/b6db0c12-f7af-4f29-af65-d532c28775d4) (SKRUNDA) | Küste, Dörfer | sizilianischer Scan, 8K: Trockenmauern, Terrassen, Weinbergstützmauern |
| Schotterwege | [Dirt Track \| 8K PBR](https://www.fab.com/listings/44a2cfed-774c-4ff7-9148-390cdd393dab) (Dan Barnard) | Dörfer, Wüste | Scan in 2M/200K/60K Dreiecken, 8K/4K/2K |
| Freileitungsmasten | [Wood Utility Poles](https://www.fab.com/listings/f9234209-1878-478e-928e-56e043b341d0) (Eleanie) | Alpen, Dörfer | 5 Masten **mit Kabeln**, PBR 2K, FBX/OBJ |

### Bedingt (nach dem Download ansehen)

- Wasser: [Water Materials](https://www.fab.com/listings/063155ea-d9d2-4f29-b09f-33270b0bc861) (tharlevfx) — 12
  Materialien, aber aus UE 4.13/4.15; in 5.8 erst kompilieren lassen.
- Ferndeko: [Mobile Trees Model](https://www.fab.com/listings/87f57389-c909-415d-8533-863c221a1530),
  [Imposter Tree Pack (Desert)](https://www.fab.com/listings/d165b01e-e091-4f0a-87bd-1bb6bbb2d648),
  [Desert Terrain](https://www.fab.com/listings/566c89bb-7c12-4a78-8df8-711bd114f783).
- Scans ohne Poly-/Texturangabe: [Rocks](https://www.fab.com/listings/77d860b8-f579-4484-aec5-59ae9d85b18f),
  [Moss covered rock pile](https://www.fab.com/listings/e1d7c88a-308e-4e74-ae56-4fbe505c15b3).
- Dörfer/Stadt: [Dirty concrete wall](https://www.fab.com/listings/3b5bc07b-fadb-488b-a9b8-9cf23084487a),
  [ruined wall](https://www.fab.com/listings/70c20598-4acd-43c7-925c-fbe02bb98902),
  [Firewood](https://www.fab.com/listings/bcef939b-cb36-46aa-ae76-c25c7b98e0a5),
  [Abandoned House](https://www.fab.com/listings/d8fcc1b2-9e26-4964-839d-1c2fdbd29e8f) — die erste *fertige*
  Hausgeometrie für die Dörfer, aber als „simple" beschrieben.
- Brücke: [San Román de Entrepeñas – Puente](https://www.fab.com/listings/c9239c7f-f46c-4e7f-8e31-42ec51153e7a)
  — Einzeldenkmal als Landmarke, kein Katalog (Brücken bleiben sonst Eigenbau).
- Wiesen: [Grass Material Pack](https://www.fab.com/listings/d42c8d0d-a8f0-48b7-93d8-eff2bc266446) — 6× 4K
  prozedural.
- Betonleitwände: [Concrete Barrier](https://www.fab.com/listings/482542ac-0137-4b64-ae08-b306ed668f95),
  [Concrete scan No. 3](https://www.fab.com/listings/6e204779-5a79-4044-9155-28f124b0fcf4),
  [Yellow Concrete Barrier](https://www.fab.com/listings/a69bcb3b-e55a-4dde-8aad-1b6d7903cc21),
  [Concrete scan No. 4](https://www.fab.com/listings/fe4dcf42-7da7-4256-84a3-caeee3f4ae00) — vier Varianten
  desselben Requisits, **eine** reicht.

### Passt nicht

- **Stilisiert/low-poly** (widerspricht dem fotorealen Stil): Low Poly Tree Scene, Stylized Landscape and Grass,
  TREE PACK V1, Low Poly Trees Free, Ground Cover Foliage Showcase, Realistic Grass Pack, Game ready grass,
  Snow Trees Pack LOWPOLY, Billboard Tree Pack (nur 1–2K).
- **Fremde Straßen-/Terrainmeshes** (Jimbogies: American Road, Road Terrain, Hilly Terrain, Terrain, Overpass):
  Straße und Landscape kommen aus dem Spline und `BakeLandscape` — fremde Meshes sind unbrauchbar.
- **Falsche Region/Thema**: An Alien Landscape, Desert Castle (Mittelalter-Fantasie), KCISA Jejumok Gwana
  (koreanisches Kulturerbe).
- **Inhaltlich leer**: „Tree_test" (keine Angaben), Marble AquaBlue (keine Verwendung), einzelne Steine
  (Poly Haven hat die besseren).
- **Lizenz**: „Camping Fence Spline" ist als CC BY 4.0 gelistet, der Text sagt aber „free is for private use
  only" — für ein veröffentlichtes Spiel unbrauchbar, dazu ohne Texturen.

### Vor dem Import beachten

- **8K-Texturen** (ScansMatter, SKRUNDA, PersScans) in zwölf Karten kosten VRAM: nach dem Import auf 2K/4K
  komprimieren wie bei den Poly-Haven-Sets. Der Fels-Scan läuft deshalb schon im Konverter nur mit 4K
  (151 MB → 22 MB GLB).
- **UE-Projekt-Pakete** (Roads 05, Concrete 07, Desert Pack, Smuggler's Cove, European Forest, Water Materials)
  liefern `Content/*.uasset` statt loser Texturen und kommen über den Launcher-Vault (siehe „Technischer Weg").
  Die Ordner müssen dabei **ihren Originalnamen behalten**: das German-Forest-Kit sucht seine Texturen unter
  `/Game/German_Forest`, unter anderem Ordnernamen bleibt alles leer. Die Meshes des Kits kommen außerdem mit
  **leeren Material-Slots** — `setup_materials.setup_fab_trees()` setzt sie nach Slotnamen.
- Kiefern-Billboards („Pine Tree Pack (Imposter)") sind ein Sonderfall: als streuausgerichtete 6,3-m-Karten
  rendern sie von der Seite als schwarze Splitter und bleiben draußen.
- Jedes benutzte Asset kommt mit Titel, Link und Lizenz in `CREDITS.md` (Abschnitt „Fab unter Creative
  Commons CC BY").

## 5c. Holiday coast (Phase 105, 18.12.2026)

Downloaded by the user to `RawAssets/Fab_incoming/`, unpacked by `prepare_fab_assets.py` (models to
`RawAssets/FabModels/`, the sand surface to `RawAssets/PolyHaven/Textures/fab_thai_beach_sand`) and in use
(credits in `CREDITS.md`): the Sketchfab coconut and
date palms by evolveduk (CC BY, ASCII FBX from TreeIt, Y up, no materials — `make_fab_models.py` maps each object
to its textures), the Megascans Tropical Palm, Marram Grass and Thai Beach Rocks (Fab Standard) and the Thai Rippled
Beach Sand surface. Downloaded but not used yet: hibiscus and frangipani (PlantCatalog, LOD1 FBX unreadable, LOD0
works), the Azure Medina house (970 k triangles, too heavy), the banyan (262 k triangles in 4 004 objects) and the
8K Thai rock variants. In use since 105.6/105.8: the lighthouse (dylanheyes, CC BY, 158 k triangles; its lamp
carries an FBX scale animation that `make_fab_models.py` clears), the "Yacht" (MesXwi, CC BY — an Omega dinghy,
118 k triangles, maps cut to 1K) and the "Speedboat" (vrpspu, CC BY — a 16 m motor cruiser in inches; its 516 m
came from a sky dome and two planes, dropped). The zips carry no licence file: author and licence come from the
Sketchfab API, matched by the triangle count.

Also in use on the Coast since 105.11/105.13, from earlier downloads: the Megascans Downy Willow, European Spindle
and Field Poppy (`RawAssets/FabPlants/`) in the macchia, and the Poly Haven textures `white_stucco` (parapet) and
`seaworn_stone_tiles` (promenade) from the 104 list in section 5a.

Checked and turned down for the coast on 18.12.2026 (mostly desert assets, candidates for the Desert world):
„River Rocks Scan“ and „Dirt Ground Tracks Scan“ (commonspence, CC BY, rough phone scans), „Sandstone Rocky Ground“
and „Desert Western Cliff Layered XL 06“ (Megascans — good for the desert, the cliff only placed one by one),
„Sand Dunes“ (Helindu.Art, CC BY, generated terrain), „Realistic Ruins“ arch (Symphonie Studio, UE package only),
„Sapelo Island mid-stream sandbar“ (GeoAvatar, CC BY, a terrain mesh), „Desert Stone Arch“ (Kamilla Kraus, CC BY).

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
