# Selbst gebaute Objekte: was wir selbst gebaut haben und wo es steht

Stand: 11.11.2026. Diese Liste trennt, was im Projekt **selbst entsteht**, von den heruntergeladenen
CC0-Assets (Poly Haven, Quaternius, Rgsdev …). Selbst gebaut heißt hier dreierlei:

1. **Zur Laufzeit aus Grundformen** (Cube, Cylinder, Plane, Sphere aus `/Engine/BasicShapes`) in C++
   zusammengesetzt — kein Mesh-Asset, nichts gespeichert.
2. **Vorab per Skript modelliert** in Blender (Python) und als GLB nach Unreal importiert.
3. **Per Unreal-Python erzeugt**: Materialien, Materialinstanzen, Texturen, abgeleitete Cube-Meshes.

Ein `UProceduralMeshComponent` oder `CreateMeshSection` gibt es im Quelltext nicht (0 Treffer): alles
Prozedurale ist Komposition aus Grundformen oder ein vorab gebautes Modell.

Die Welten sind: Menu, Jungle, City, Alps, Coast, Villages, Desert, Ice, Neon, Station, Stelvio, Sella
(Liste in `Scripts/check.sh`). „Alle" heißt alle außer Menu, weil Menu keine Straße hat.

## 1. Zur Laufzeit aus Grundformen (C++)

### 1.1 Straße und Weltgeometrie — `WLRoad.cpp`

| Objekt | Gebaut in | Welten |
|---|---|---|
| Fahrbahnband, Schulter, Mittellinie, Randlinien | `AddRibbon` (`WLRoad.cpp:2911`), Aufrufe `:113-209` | alle |
| Bordstein, Gehsteig, Gullys | `WLRoad.cpp` (`BuildRoadFurniture`) | Bordstein und Gehsteig City, Neon, Station; Gullys nur noch Station — City und Neon haben seit 87.4 Kanaldeckel (Poly Haven) |
| Leitplanken (Rückfall ohne `guard_rail`) | `AddGuardRail` | alle außer City, Neon, Station |
| Steinschutzwände (trocken, niedrig, mittel, hoch, Parapet) | `BuildRoadFurniture` (`:2760-2857`) | Sella |
| Tunnel (Wände + Decke) | `AddTunnel` (`:2286`) | Jungle, City, Neon |
| Flussbrücke | `AddBridge` (`:1651`), `AddRiverBridge` (`:1782`) | Jungle |
| Galerie mit Unterführung | `AddGallery` (`:2330`) | Sella |
| Überführung | `AddOverpass` (`:2402`) | Sella |
| Betonparapet mit rot-weißem Band | `AddParapet` (`:2442`) | Sella |
| Startbogen, Segment-, Runden- und PowerUp-Tore | `:1410`, `:1424`, `:1450`, `:1472` | alle |
| Kreuzungen, Ampeln, Zebrastreifen | `AddJunctionFurniture` (`:1984`), `AddCrossStreets` (`:2081`) | City, Neon |
| Platz mit Brunnen und Bänken | `AddPlaza` | City — Bänke und seit 87.4 die Brunnenfigur sind Poly-Haven-Scans |
| Hafenbecken, Kaimauern, Poller, Geländer, Café-Kiosk, Container | `AddHarbor`, `AddHarborQuay` | City — Lampen, Bänke, Tische, Kisten und Rettungsringe sind Poly-Haven-Scans |
| Hochbahn (Stahlstützen, offene Träger mit Gleis, Prellböcke, Haltestelle mit Treppen, fahrender Zug aus drei Wagen) | `AddElevatedRail`, `PoseTrain`, Modelle aus `Scripts/make_transit_models.py` (113.4) | City, Neon |
| Kanal mit Kais und Geländer | `AddCanal` (117.3) | Neon |
| Bushaltestelle mit Bank, Fahrplan, Plakat und Schild der erfundenen Linie 7 | `AddBusStops`, Modell aus `Scripts/make_transit_models.py` (113.3) | City |
| Tempelruine (Stufenpyramide, Säulenstümpfe, Blöcke) | `AddRuins` (`:1708`) | Jungle |
| Wasserfall (Felswand + Wasserband) | `AddWaterfall` (`:1904`) | Jungle |
| Oasen (Teich + Palmenring) | `AddOases` (`:1865`) | Desert |
| Meer- und Eisfläche | `WLRoad.cpp:279-283` | Coast, Ice |
| Gelände (ALandscape) | `BakeLandscape` (`:3222`), ausgelöst von `Scripts/build_maps.py` | alle |

### 1.2 Raumstation — `WLRoadStation.cpp`

| Objekt | Gebaut in | Welt |
|---|---|---|
| Ringdeck, Hülle, Parapet, Fenster, Glasboden, Rahmen, Kantenlicht | `AddStation` (`:350`), `AddStationDecor` (`:637`) | Station |
| Fusionsreaktoren mit Plasmakern, Magnetspulen, Laserstrahl | `:684-757` | Station |
| Hangar (Plattform, Wände, Andocklichter) | `:758-808` | Station |
| Fracht-LKW | `:919-948` | Station |
| Outposts, Orbit-Schiffe, Rover | `:877-1166` | Station — **Kit-Meshes sind Fremdassets** (Quaternius), nur gestellt |
| Hangar-Wände, Reaktor-Säulen | `WLRoadStation.cpp` (87.6) | Station — **MegaKit-Meshes sind Fremdassets** (Quaternius), nur gestellt |
| Dock-Droiden | `WLRoadStation.cpp` (87.6) | Station — **Animated Robot ist ein Fremdasset** (Quaternius), nur gestellt |

### 1.3 Leben am Straßenrand — `WLRoadLife.cpp`

| Objekt | Gebaut in | Welten |
|---|---|---|
| Zuschauer-Plakate (Box + Text) | `AddSpectators` (`:205`), Plakate `:425-440` | Jungle, City, Alps, Neon, Stelvio, Sella |
| Fahnen (Mast + Stoffstreifen) | `:558-575` | dieselben Zuschauer-Welten |
| Rennbanner | `AddRaceBanners` (`:939`) | City |
| Vögel (zwei Flügel-Boxen, Flattern) | `AddBirds` (`:1004`) | Jungle, City, Alps, Coast, Villages, Desert, Ice, Neon, Stelvio, Sella |
| Tiere (Affen, Aras, Schlangen, Kamele, Echsen) | `AddAnimals` (`:1212`), Tabelle `:125` | Jungle, Desert |
| Neon-Bögen, Leuchtschilder, Bordsteinlicht, Lichtmasten, Marktstände, Tunnelringe | `AddNeon`, `AddNeonWallSigns` (117.2, 117.3), Schilder aus `Scripts/make_neon_signs.py` | Neon |
| Turm mit Lichtringen, Luftschiff, Drohnen | `AddNeonTower`, `AddAirship`, `AddBirds` (117.3, 117.4) | Neon |
| Werbetafeln Wattlands | `AddAds` (`:1510`) | Welten mit langer Runde (u. a. City, Alps, Ice, Neon, Stelvio, Sella) |
| km-Steine, Richtungs-, Orts- und Passschilder, Kurvenpfeile, Schneepfähle | `AddSigns` (`:1573`) | alle; Passschilder nur Sella |
| Boote auf See | `AddSeaBoats` (`:1989`) | Coast — **Rumpf ist ein Fremdasset**, nur gestellt |
| Partikel (Staub, Insekten, Spray, Schnee, Sterne) | `WLParticles.cpp:93`, `:147` | alle; Schnee Ice, Sterne Neon |
| Regen | `WLWeather.cpp:155` | alle außer Station |

### 1.4 Fahrer und Rad — `WLBike.cpp`

| Objekt | Gebaut in | Welten |
|---|---|---|
| Primitiv-Fahrrad: Laufräder, Speichen, Rahmen, Gabel, Cockpit, Sattel, Kette, Kurbeln, Pedale | Konstruktor `:90-231`, `AddPart` `:252`, `PlaceRod` `:1733` | alle (Fallback und Bots) |
| Fahrer und Rad aus GLB-Modellen | `LoadBikeMeshes` (`:398`), `LoadRiderMesh` (`:266`) | alle, sobald `/Game/Bikes` bzw. `/Game/Rider` vorhanden |

## 2. Vorab per Skript gebaute Modelle (Blender → GLB → Unreal)

| Objekt | Gebaut von | Ziel | Welten |
|---|---|---|---|
| Fahrradmodelle aller Rahmentypen, 3 Detailstufen, je 5 Teile | `Scripts/make_bike_models.py` (`build_bike:860`), Helfer `bike_mesh.py`, `bike_wheels.py`, `bike_drive.py`, `bike_cockpit.py` | `/Game/Bikes` | alle |
| Fahrerfigur: Körper, Rig mit 70 Knochen, Trikot, Helm, Brille, Schuhe, Weihnachtsmütze, 3 Detailstufen | `Scripts/make_rider_model.py` (`export:1817`) | `/Game/Rider` | alle — **Basis-Körper CC0**, alles andere Skript |
| Straßenfiguren in fünf Posen, 2 Detailstufen, animierte Variante | `Scripts/make_people_models.py` (`build:688`, `build_anim:755`) | `/Game/People` | Zuschauer und Passanten (Jungle, City, Alps, Neon, Stelvio, Sella) — auf dem CC0-Basiskörper aufgebaut; since 110.1 only the stand-in for the Microsoft Rocketbox figures (`Scripts/make_rocketbox_people.py`) and the people on the Sella passes |
| Liane, Blatt | `Scripts/make_jungle_models.py` (`new_object:168`, `:181`) | `/Game/Jungle` | Liane Jungle; Blatt derzeit ungenutzt |
| Sella-Häuser, Höfe, Hotels, Kapellen, Zäune, Brunnen, Bus, Schrein, Passplatz, Parkplatz, Lift, Schnee-, Dolomit- und Schuttfelder, Bäche, Pflanzen, Fernkulisse aus echten Höhendaten (`Scripts/dem.py`) | `Scripts/make_sella_models.py` (`VARIANTS:97-266`, `build:536`, `build_pass:613`, `build_village:779`, `build_prop:916`, `build_plant:1055`, `build_rock:1250`, `build_backdrop`) | `/Game/Sella/Houses` | Sella; Zäune auch Villages; since 120.2 houses, farms, church, hut, lift, pass square and flowers also in the Alps |
| W-beam guard rail, 4 m piece (120.1) | `Scripts/make_street_clutter.py` (`build_guard_rail`) | `/Game/City/Clutter` | every world with guard rails |
| Power line wires (`power_span`) and the mountains round the Alps from real heights (`alps_backdrop`, 120.1) | `Scripts/make_sella_models.py` (`build_prop`, `build_alps_backdrop`) | `/Game/Sella/Houses` | Alps |
| Dorfhäuser (Lehm, bayerisch, chinesisch), Texturen über `SKIN` | `Scripts/make_village_models.py` | `/Game/Villages/Houses` | Villages |
| Dorfplätze, Maibaum, Marktstand, Brunnen, Tor, Pavillon, Laternen, Mühle mit Rad, Hühner, Enten, Traktor, Pflug, Mais, Ballen (121.3) | `Scripts/village_props.py` | `/Game/Villages/Houses` | Villages |
| Pinien, Zypresse, Weinreihe, Agave, Trockenmauer mit Tor, Segelboot, Surfbretter mit Ständer, Möwen, Flamingos, Salzhaufen, Platz und Haltebucht (125) | `Scripts/make_coast_props.py` | `/Game/Coast/Props` | Coast |
| Häuser der Küstenorte, zwei Kirchenbauten (106.18, 125) | `Scripts/make_coast_models.py` | `/Game/Coast/Houses` | Coast |

## 3. Per Unreal-Python erzeugte Assets

| Objekt | Gebaut von | Welten |
|---|---|---|
| Alle Materialien und Materialinstanzen (M_Color, M_Bike, M_Jersey, M_Road, M_Trail, M_Track, M_Water, M_Waterfall, M_Stone, M_Facade, M_Neon, M_Ad, M_Rain, M_Spectator, MPC_Night/Season/Weather …) | `Scripts/setup_materials.py` (`new_material`, `create_asset`) | alle |
| Bodenmaterialien `MI_Ground_*` | `setup_materials.py:562-625` | Alps, Stelvio, Sella, Ice, Desert … |
| Fassaden-Cubes `SM_<name>` je Fassade, dupliziert aus dem Engine-Cube | `setup_materials.py` (`building`) | Glastürme in City und Neon, Coast, Jungle (Tempel); die Steinhäuser der City sind seit 87.1 Fremdgeometrie, siehe 4. |
| Space-Materialien (M_Deck, M_SpaceRoad, M_Sky, M_Plasma, M_Glass, M_Hull) | `Scripts/setup_space.py:48-231` | Station |
| Eigene Texturen: Deckplatten, Gitter, Sternenhimmel, Werbeplakate, Trikotdruck, Strick, Hautporen, Lack, Carbon, Felgen- und Reifenaufdruck | `Scripts/make_space_textures.py`, `make_ads.py`, `make_rider_textures.py`, `make_bike_textures.py` | Station, Werbetafeln, Fahrer/Rad in allen Welten |
| Menu-Boden (Plane) und Himmelkuppel (Sphere) | `Scripts/build_maps.py:1870-1877`, `:356-366` | Menu, Station |

## 4. Bewusst nicht in dieser Liste

- **Fahrzeuge** (`Scripts/make_car_models.py`): CC0-Pack von Rgsdev, nur konvertiert und umbenannt —
  die Geometrie ist fremd. Verwendung: City, Neon.
- **Poly-Haven-Kits** (Mülleimer, Bänke, Café-Set, Abdeckauto) aus `Scripts/merge_gltf_parts.py`:
  zusammengeführte Fremdgeometrie. Verwendung: City.
- **Space-Kit** (Schiffe, Rover, Kuppeln, Pflanzen, Solar) aus `Scripts/import_space_kit.py`:
  Quaternius-CC0. Verwendung: Station.
- **Sci-Fi-MegaKit** (87.6, `Scripts/import_scifi_kit.py`): je ein Wandpaneel, eine Säule und eine Kiste
  aus dem *Modular Sci-Fi MegaKit* (Quaternius, CC0, Standard-Zip von OpenGameArt; die 190 Modelle bleiben
  unimportiert, nur die drei Teile kommen nach `/Game/Quaternius/SciFi`). Verwendung: Station (Hangar-Verkleidung,
  Reaktor-Säulen, Fracht).
- **Dock-Roboter** (87.6, `Scripts/make_robot_model.py` + `import_scifi_kit.py`): der *Animated Robot*
  (Quaternius, CC0) wird in Blender zu einem skinned Mesh zusammengesetzt (das GLB hängt die starren Teile an
  Knochen) und spielt die Idle-Schleife an vier Posten (zwei am Hangar-Tor, zwei am Aussichtsdeck).
  Verwendung: Station.
- **Weidetiere** (87.7, `Scripts/import_animals.py`): Kuh, Bulle, Pferd, Esel, Alpaka und Hirsch aus dem
  *Ultimate Animated Animal Pack* (Quaternius, CC0, GLB von poly.pizza), als SkeletalMesh mit
  Eating-/Idle-Schleife; `place_pastures()` in `Scripts/build_maps.py` stellt sie in Herden auf die Wiesen.
  Verwendung: Alps, Villages.
- **Stadthäuser** (87.1, `Scripts/make_city_buildings.py`): ganze Häuser, aus den Poly-Haven-Kits
  `modular_urban_apartments_facade` und `modular_factory_facade` zusammengesetzt; die Geometrie ist fremd,
  nur die Anordnung ist eigen. Seit 113.3 sind Ladenfronten, Markisen, Rollläden, Feuerleitern und Dachaufbauten (Wassertank,
  Kühlgerät, Treppenkopf, Schornstein) eigene Geometrie; Schilder, Schaufenster und Graffiti zeichnet `Scripts/make_shop_signs.py`.
  Verwendung: City.
- **Wahrzeichen und abgestufte Hochhäuser** (113.4, `Scripts/make_landmarks.py`): Turm mit Spitze (400 m), Riesenrad mit
  20 Gondeln, das sich dreht, Wasserturm aus Backstein, dazu zwei abgestufte Hochhausformen. Die Geometrie ist eigen; Ziegel und
  Putz sind die Materialien der Stadthäuser, die Fassadenfotos kommen von ambientCG. Verwendung: City.
- **Eiswelt** (118.2, `Scripts/make_ice_models.py`): Schneewälle in drei Höhen, gefrorener Wasserfall aus 40 Eissäulen,
  Angelhütte, Schlitten, Eisloch mit Angel und Wimpel. Geometrie ganz eigen; Schnee und Eis sind Texturen von ambientCG, die
  Bretter die der Sella. Verwendung: Ice.
- **Strommasten** (87.5): zwei der fertigen Masten aus dem Kit `modular_electricity_poles`, per
  `merge_gltf_parts.py` zu je einem Mesh zusammengeführt; dazu Verteilerkästen und an den Station-Outposts
  Mondgestein (`moon_rock_01…07`), alles Poly Haven. Verwendung: Villages, Alps, Station.
- **Streuung** (`AWLRoad::Scatter`, `WLRoad.cpp:3362`): platziert Fremd- und Eigen-Assets, baut selbst
  nichts.

## 5. Kurz nach Welt

| Welt | Selbst gebaut (Auswahl) |
|---|---|
| Menu | Bodenplatte, Himmel, Rad und Fahrer des Spielers |
| Jungle | Straße, Tunnel, Flussbrücke, Tempelruine, Wasserfall, Liane, Zuschauer, Fahnen, Vögel, Tiere, Schilder, Partikel |
| City | Straße, Gehsteige, zehn Kreuzungen mit Ampeln, Platz mit Brunnen, Hafen, Hochbahn, Tunnel, Rennbanner, Zuschauer, Vögel, Werbetafeln, Fassaden-Cubes der Glastürme |
| Alps | Passstraße, Leitplanken, Dorf, Passplatz mit Lift, Almen, Fernkulisse, Stromleitung, Zuschauer, Fahnen, Vögel, Werbetafeln, Schilder |
| Coast | Küstenstraße, Meer, Vögel (Möwen), Schilder |
| Villages | Straße, Dorfhäuser, Plätze, Mühle, Tor, Pavillon, Hühner, Enten, Traktor, Mais, Ballen, Zäune, Vögel, Schilder |
| Desert | Straße, Oasen, Tiere, Vögel, Schilder |
| Ice | Straße, Eisfläche, Schneewälle und Schneestangen, gefrorener Wasserfall, Angelcamp, Berghütten (Sella), Schneepartikel, Polarlicht, Vögel |
| Neon | Straße, Gehsteige, acht Kreuzungen, Neon-Bögen und -Schilder, Passanten, Sterne, Fassaden-Cubes |
| Station | Ringdeck, Hülle, Reaktoren mit Laser, Hangar, Fracht-LKW, Outposts, Space-Materialien und -Texturen |
| Stelvio | Passstraße, Leitplanken, Zuschauer, Fahnen, Vögel, Werbetafeln, Schilder |
| Sella | Passstraße, Steinschutzwände, Galerie, Überführung, Betonparapet, Häuser, Höfe, Kapellen, Brunnen, Bus, Schrein, Passplatz, Lift, Felsen, Pflanzen, Zuschauer, Vögel, Passschilder |
