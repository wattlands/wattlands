# Credits

Die externen Inhalte stehen unter CC0 1.0 (Public Domain) oder CC BY 4.0; bei CC BY ist die
Namensnennung Pflicht, die Zeile dafür steht unten wörtlich. Ausnahmen sind die Inhalte des Motors
(Grundformen, Signalton, Schrift; Engine-EULA), der FIT-Parser im Prüflauf (MIT) und die Megascans von Fab
(Fab Standard License, nur im gebauten Spiel, nie als Rohdatei im Repository). Geprüft am
24.11.2026 gegen die Lizenzseiten der Quellen, Fab am 27.11.2026.

## Geprüfte Lizenzen

| Quelle | Inhalt | Lizenz | Nachweis |
|---|---|---|---|
| [Poly Haven](https://polyhaven.com) | 74 Modelle und 16 Texturen (Boden, Fels, Putz) | CC0 1.0 | <https://polyhaven.com/license> — „You do not need to give credit.“ |
| [ambientCG](https://ambientcg.com) | drei Gebäudefassaden | CC0 1.0 | <https://docs.ambientcg.com/license/> — „Creative Commons CC0 1.0 Universal“ |
| [Quaternius](https://quaternius.com) über [OpenGameArt](https://opengameart.org/content/lowpoly-posed-humans) | „Posed Background Characters“: 20 Posen und 8 Frisuren, davon acht Posen im Einsatz | CC0 1.0 | Lizenzfeld der OpenGameArt-Seite |
| rgsdev (Raphael Gonçalves) über [OpenGameArt](https://opengameart.org/content/free-low-poly-vehicles-pack) | „Free Low Poly Vehicles Pack“: der Bus im Stadtverkehr, die übrigen Fahrzeuge nur, wenn die Sketchfab-Autos fehlen | CC0 1.0 | `License.txt` im Paket: „This asset is under CC0 License … Credit is not required.“ |
| Daniel Zhabotinsky über [Sketchfab](https://sketchfab.com/DanielZhabotinsky) | neun Low-Poly-Fahrzeuge im Stadtverkehr (87.9) | CC BY 4.0 | `license.txt` in jedem Zip; Pflichtzeilen unten |
| Razvan Savescu (SingleWayArt) und Agor_2012 über [Sketchfab](https://sketchfab.com/razvansavescu) | neun Low-Poly-Leute als Zuschauer und Passanten (87.10) | CC BY 4.0 | `license.txt` in jedem Zip, Lizenzfeld der Modellseite beim GLB; Pflichtzeilen unten |
| [Blender Studio](https://studio.blender.org/characters/human-base-meshes/) | „Human Base Meshes“ (Bündel v1.4.1): Grundkörper der Fahrerfigur (`Scripts/make_rider_model.py`), der Straßenfiguren, wenn die Sketchfab-Leute fehlen (`Scripts/make_people_models.py`), und das Skelett aller Straßenfiguren | CC0 1.0 | Bündel von <https://mirror.blender.org/demo/asset-bundles/human-base-meshes/>; Blender Studio stellt seine Asset-Bündel unter CC0 |
| [Physically Based](https://physicallybased.info) (Anton Palmqvist) | die zehn Hauttöne der Garage und der Bots (`WLGear::SkinTones`, 100.2), log-interpoliert zwischen den gemessenen Hauttypen I–VI | CC0 1.0 | <https://api.physicallybased.info/v2/materials> — Kopf mit `"license": "CC0 1.0 Universal"`, dazu `LICENSE` (CC0 1.0) in <https://github.com/AntonPalmqvist/physically-based-api>, geprüft am 2.12.2026 |
| [Quaternius](https://quaternius.com) über [OpenGameArt](https://opengameart.org/content/ultimate-space-kit) | „Ultimate Space Kit“ (Station, 87.6) | CC0 1.0 | Zip von <https://opengameart.org/sites/default/files/ultimate_space_kit-glb.zip> |
| [Quaternius](https://quaternius.com) über [OpenGameArt](https://opengameart.org/content/modular-sci-fi-megakit) | „Modular Sci-Fi MegaKit“: Wandpaneele, Säulen, Frachtkisten im Hangar (87.6) | CC0 1.0 | Zip von <https://opengameart.org/sites/default/files/modular_scifi_megakitstandard.zip> |
| Quaternius über [poly.pizza](https://poly.pizza) | „Ultimate Animated Animal Pack“ (Tiere in Dschungel und Wüste, `Scripts/import_animals.py`) und „Animated Robot“ (Dock-Droiden, 87.6) | CC0 1.0 | GLB über <https://static.poly.pizza/> (CC0-Spiegel des Quaternius-Pakets) |
| AWS Open Data „Terrain Tiles“ (Mapzen) | Höhen der Sella-Kulisse (`Scripts/dem.py`); nur abgeleitete Höhen, keine Kacheln im Repo | Quelle und Bedingungen: <https://registry.opendata.aws/terrain-tiles/> |
| Archivo und IBM Plex Mono (Website-Schriften) | selbst gehostete WOFF2 unter `Website/assets/fonts` | SIL Open Font License 1.1 | `Website/assets/fonts/OFL-Archivo.txt`, `OFL-IBM-Plex-Mono.txt` |
| Quixel Megascans über [Fab](https://www.fab.com) | Straßendecals (94.2, 94.4), Wiesenpflanzen der Alpenwelten (94.5) | Fab Standard License | <https://dev.epicgames.com/documentation/fab/licenses-and-pricing-in-fab> — Nutzung im Spiel erlaubt, Weitergabe der Rohdaten für sich allein nicht; Liste unten |
| fitparse | FIT-Referenzparser für den Prüflauf, nicht im Paket | MIT | `Scripts/vendor/fitparse-LICENSE` |

## Poly Haven (CC0)

Modellnamen sind zugleich die Asset-IDs: <https://polyhaven.com/a/&lt;Name&gt;>.

| Bereich | Modelle |
|---|---|
| Dschungel | `island_tree_01`, `island_tree_02`, `island_tree_03`, `calathea_orbifolia_01`, `anthurium_botany_01`, `fern_02`, `shrub_02`, `grass_medium_02`, `rock_moss_set_01`, `rock_moss_set_02`, `boulder_01`, `root_cluster_01`, `dead_tree_trunk`, `tree_stump_01`, `mountainside` |
| Stadt | `jacaranda_tree`, `tree_small_02`, `street_lamp_01`, `fire_hydrant`, `planter_box_01`, `dutch_ship_medium`, `painted_wooden_bench` |
| Stadt, Häuser (87.1, zu ganzen Blöcken zusammengesetzt von `Scripts/make_city_buildings.py`) | `modular_urban_apartments_facade`, `modular_factory_facade` |
| Stadt und Küste, Kleinteile (87.4) | `water_manhole_cover`, `gothic_statue`, `lateral_sea_marker` |
| Land und Station (87.5) | `modular_electricity_poles`, `utility_box_01`, `utility_box_02`, `moon_rock_01` … `moon_rock_07` |
| Stadt, Straßenmöbel und Alltag | `metal_trash_can`, `modular_street_seating`, `planter_box_02`, `planter_box_03`, `outdoor_table_chair_set_01`, `street_lamp_02`, `concrete_road_barrier`, `modular_chainlink_fence`, `covered_car`, `trashbag`, `plastic_crate_01` |
| Wüste (87.3, Karoo) | `quiver_tree_01`, `quiver_tree_02`, `namaqualand_boulder_02`, `namaqualand_boulder_03`, `namaqualand_boulder_05`, `namaqualand_boulder_06`, `wild_rooibos_bush`, `cheiridopsis_succulent` |
| Alpen | `fir_tree_01`, `pine_tree_01`, `fir_sapling`, `pine_sapling_medium`, `rock_face_01`, `rock_face_02`, `namaqualand_cliff_01`, `namaqualand_boulders_01`, `namaqualand_rocks_01`, `namaqualand_stones_01`, `rock_07`, `rock_09`, `weed_plant_02`, `shrub_03`, `shrub_04`, `dandelion_01`, `grass_medium_01`, `dry_branches_medium_01` |

| Bereich | Texturen (2K, PBR) |
|---|---|
| Boden, Fels und Straße | `forrest_ground_01`, `leafy_grass`, `rocky_terrain_02`, `asphalt_02`, `concrete_pavement`, `aerial_grass_rock`, `red_laterite_soil_stones`, `snow_02`, `coast_sand_01`, `painted_plaster_wall`, `mossy_sandstone`, `gravel_road`, `brown_planks_04`, `plastered_wall_03`, `cobblestone_pavement`, `asphalt_track` |

Verwendet für Dschungel, Alpen-Nadelwald, Park, Straßenrand, Landscape, Schnee, Strand, Küstendorf, Straße,
Waldweg, Wüste, Hafen und Stadtplatz; in der Sella-Runde für Porphyr-Schotter am Straßenrand, Lärchenholz,
verputzte Häuser und Steinplatten auf den Passplätzen.

## ambientCG (CC0)

`Facade001`, `Facade005`, `Facade006` — Fassaden der Glastürme in Stadt und Neon,
2K-JPG-Pakete (<https://ambientcg.com/a/&lt;Name&gt;>).

## Megascans über Fab (Fab Standard License)

Von Hand geladen nach `RawAssets/Fab/` (nicht im Repository, nicht im öffentlichen Export), im Spiel nur als
gekochte Texturen. Straßendecals: [„Road Damage“](https://www.fab.com/listings/be3e9161-7566-4892-8cdf-5c3d52a8a00d) (`sfkmasg`),
[„Asphalt Patch“](https://www.fab.com/listings/48a48eb7-7024-4c0a-aeaa-ca8337b709b9) (`sdeleti`).
Pflanzen der Alpenwelten (`RawAssets/FabPlants/`): „Tundra Grass“, „Rough Meadow Grass“,
„Cocksfoot Grass“, „Toad Rush“, „Downy Willow“, „European Spindle“, „Field Poppy“.

## Sketchfab (CC BY 4.0)

Die Verkehrsschilder der Welt (87.8) sind Auszüge aus „Road pack (not including the road)“ von drcrazzie;
`Scripts/make_sketchfab_models.py` schneidet die Schilder heraus. Die Lizenz verlangt diese Zeile im Paket:

> This work is based on "Road pack (not including the road)"
> (https://sketchfab.com/3d-models/road-pack-not-including-the-road-021707f910d04907ab576c856a749628)
> by drcrazzie (https://sketchfab.com/drcrazzie) licensed under CC-BY-4.0
> (http://creativecommons.org/licenses/by/4.0/)

Die Fahrzeuge im Stadtverkehr (87.9) sind neun Low-Poly-Modelle von Daniel Zhabotinsky, ohne Innenraum,
Kennzeichen und Embleme (`Scripts/make_sketchfab_cars.py`). Die Lizenz verlangt diese Zeilen im Paket:

> This work is based on "Ace '11 - Low Poly model" (https://sketchfab.com/3d-models/ace-11-low-poly-model-055ff8a21b8d4d279debca089e2fafcd) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Asti Stradale '89 - Low poly model" (https://sketchfab.com/3d-models/asti-stradale-89-low-poly-model-97b15b067111443ebe05840137b49c65) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Compact '07 - Low poly model" (https://sketchfab.com/3d-models/compact-07-low-poly-model-25c6874d173a4f6ca63e150bbd505686) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Fairheaven SW '84 - Low poly model" (https://sketchfab.com/3d-models/fairheaven-sw-84-low-poly-model-aa0becb6e854422596cac6b21bf79787) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Illinois '90 Taxi #1 - Low poly model" (https://sketchfab.com/3d-models/illinois-90-taxi-1-low-poly-model-72d91f4bce814818b3cd1f2de60f8ef2) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Kiri '10 - Low poly model" (https://sketchfab.com/3d-models/kiri-10-low-poly-model-7fd6e15785fa4aa9bfd6e31eb7c97ba6) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "LCT 3000 '07- Low poly model" (https://sketchfab.com/3d-models/lct-3000-07-low-poly-model-3be03b6a43aa41898c9ca806b8787052) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Shvan '92 - Low poly model" (https://sketchfab.com/3d-models/shvan-92-low-poly-model-09d718c9cf72401b8534d265a06a803f) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)
>
> This work is based on "Urban '10 - Low poly model" (https://sketchfab.com/3d-models/urban-10-low-poly-model-2866efdfa943484391ef8313768e074d) by Daniel Zhabotinsky (https://sketchfab.com/DanielZhabotinsky) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Die Zuschauer und Passanten (87.10) sind neun Low-Poly-Leute von Razvan Savescu (SingleWayArt) und Agor_2012,
auf das Skelett der eigenen Straßenfiguren umgesetzt und mit deren Posen und Gesten bewegt
(`Scripts/make_sketchfab_people.py`). Die Lizenz verlangt diese Zeilen im Paket:

> This work is based on "Low-poly Man" (https://sketchfab.com/3d-models/low-poly-man-7b93db2d46d847f191cf5e841b322856) by SingleWayArt (https://sketchfab.com/singlewayart) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Woman" (https://sketchfab.com/3d-models/low-poly-woman-752778128b9a4b578586dbce40c0366f) by SingleWayArt (https://sketchfab.com/singlewayart) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Girl" (https://sketchfab.com/3d-models/low-poly-girl-3e79fef9da5f4db7b6a46f3e0ff89328) by SingleWayArt (https://sketchfab.com/singlewayart) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Man Casual Clothes 2" (https://sketchfab.com/3d-models/low-poly-man-casual-clothes-2-4a834adf1e33405c979e94555e7955c6) by Razvan Savescu (https://sketchfab.com/razvansavescu) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Man Casual Clothes 5" (https://sketchfab.com/3d-models/low-poly-man-casual-clothes-5-2cb8c4b198e64a92b4bc9d32a0f2973d) by Razvan Savescu (https://sketchfab.com/razvansavescu) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Woman Casual 2" (https://sketchfab.com/3d-models/low-poly-woman-casual-2-7b127f7a90e645eca0a3a48f056fc928) by Razvan Savescu (https://sketchfab.com/razvansavescu) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low-poly Woman Casual 3" (https://sketchfab.com/3d-models/low-poly-woman-casual-3-b71bf9a6065c4836b291258f1d8587b9) by Razvan Savescu (https://sketchfab.com/razvansavescu) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Bearded man - Low poly animated" (https://sketchfab.com/3d-models/bearded-man-low-poly-animated-5718a53d18a142f686b1d9f02a637773) by Agor_2012 (https://sketchfab.com/Agor_) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

> This work is based on "Low poly ordinary man in shirt and pants" (https://sketchfab.com/3d-models/low-poly-ordinary-man-in-shirt-and-pants-f658b9e1bb324f2ab1e9f00d7d6b4065) by Agor_2012 (https://sketchfab.com/Agor_) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

## Quaternius (CC0)

„Posed Background Characters“: 20 Figuren in eingefrorenen Posen und 8 Frisuren. Im Spiel sind acht Posen:
`Male_Standing`, `Female_Standing`, `Male_Standing_Waving`, `Male_Standing_Hips`, `Female_Standing_Hips`,
`Female_LookingUp`, `Male_Walking`, `Female_Walking` — als Zuschauer an der Strecke und Passanten in der Stadt.
Die Frisuren werden nicht importiert.

## Epic Games (Engine-EULA)

Aus dem Motor kommen die Grundformen
(`/Engine/BasicShapes`, Würfel, Kugel und Zylinder für Rad, Partikel und Gebäude), der Signalton
(`/Engine/EngineSounds/1kSineTonePing`), die Standardschrift der Oberfläche und die Engine-Ressourcen
`WhiteSquareTexture`, `FlatNormal` und `DefaultVirtualJoysticks`; die Lizenzhinweise des Motors
(u. a. FreeType) legt der Cooker als `NOTICES.txt` ins Paket.

## Eigene Inhalte

Strecken, Gelände, Gebäude, Requisiten aus Grundformen, Materialien, HUD, Geräusche (synthetisch, keine
Audiodateien) und der eigene Code entstehen im Projekt. Ausnahmen sind fremder Code (der FIT-Parser im
Prüflauf, MIT, `Scripts/vendor`) und die Musik, beide siehe unten; die Schriftformen der Werbetextur kommen
aus einer Systemschrift (weiter unten).
Die Werbetextur mit Logo und Schriftzug zeichnet `Scripts/make_ads.py` mit Pillow; Wörter und Logo sind eigene,
die Buchstabenformen kommen aus der Systemschrift Arial beziehungsweise Helvetica (macOS).

## Musik (Suno)

`Assets/Music/Wattlands_intro.m4a` (3:19 min, im Spiel `/Game/Music/wattlands_intro`) ist mit
[Suno](https://suno.com) im Pro-Abo erzeugt (6.11.2026). Nach den Bedingungen dieses Tarifs liegen die Rechte
am Titel beim Projektinhaber; kommerzielle Nutzung und Weitergabe sind erlaubt.

## Bezug der Dateien

Poly Haven, ambientCG und das Figuren-Paket lädt `Scripts/fetch_assets.py` nach `RawAssets/` (nicht im Git),
`Scripts/import_assets.py` importiert sie nach `Content/`. Die Quaternius-Pakete holen `import_scifi_kit.py`,
`import_space_kit.py` und `import_animals.py`, die Sketchfab-Zips legt man von Hand nach `RawAssets/` (Skripte
`make_sketchfab_*.py`), die Höhenkacheln `Scripts/dem.py --fetch`. `Content/`, `RawAssets/` und die Rohdaten
sind nicht im Repository. CC0 verlangt keine Attribution; diese Datei nennt die Quellen trotzdem.
