# Eigene Modelle erzeugen: was zu installieren ist

Damit ich fehlende 3D-Modelle (Rahmen, Laufräder, Anbauteile) selbst bauen kann, brauche ich ein
Werkzeug, das Geometrie prozedural per Skript erzeugt und als glTF/GLB exportiert. Das ist **Blender**
im Hintergrundmodus (`-b`, ohne Oberfläche). Alles andere ist optional.

## Pflicht: Blender

```bash
brew install --cask blender
```

Oder von [blender.org](https://www.blender.org/download/) installieren (ca. 1 GB). Blender bringt sein
eigenes Python mit, ein separates Python oder Add-on ist nicht nötig; es läuft ohne Konto und offline.

Prüfen:

```bash
"/Applications/Blender.app/Contents/MacOS/Blender" --version
"/Applications/Blender.app/Contents/MacOS/Blender" -b --python-expr "import bpy; print(bpy.app.version_string)"
```

Die zweite Zeile muss die Version ausgeben (z. B. `4.5.x`) und mit `Blender quit` enden.

## Optional

| Werkzeug | Installation | Wofür |
| --- | --- | --- |
| ImageMagick | `brew install imagemagick` | Texturen prüfen, PNG/JPG umwandeln, Alpha kontrollieren |
| glTF-Transform | `npm install -g @gltf-transform/cli` (braucht Node) | GLB prüfen, optimieren, Metadaten ansehen |
| Assimp | `brew install assimp` | Fremdmodelle inspizieren (`assimp info datei.glb`) |
| Meshy/Tripo/Rodin | Konto + API-Schlüssel beim Anbieter | generative Modelle aus Text; kostenpflichtig, extern |

Generative Dienste sind **nicht** nötig: Fahrradrahmen sind mechanisch, prozedural in Blender gebaut
werden sie sauberer, maßhaltiger und ohne Lizenzfragen. Wenn du so einen Dienst willst, lege den
Schlüssel in eine Umgebungsvariable (z. B. `MESHY_API_KEY`), nicht ins Repository; die Lizenz muss in
`CREDITS.md` passen.

## So läuft es danach

1. Ich schreibe ein Skript unter `Scripts/` (z. B. `Scripts/make_bike_models.py`), das in Blender die
   Rohre, Laufräder und Materialien baut und je Modell eine `.glb` nach `RawAssets/Models/Bikes/` legt.
2. Headless-Aufruf:

   ```bash
   "/Applications/Blender.app/Contents/MacOS/Blender" -b --python Scripts/make_bike_models.py -- --out RawAssets/Models/Bikes
   ```

3. Import in Unreal über den bestehenden Weg (`Scripts/import_assets.py`, danach
   `Scripts/setup_materials.py`), wie bei den Poly-Haven-Modellen. Das Skript ist die Quelle im
   Repository; `RawAssets/` (die `.glb`) und `Content/` werden wie die Downloads erzeugt und sind
   gitignored.

## Vorgaben, damit die Modelle ohne Umbau ins Spiel passen

- **Einheit Meter** in Blender (glTF ist Meter, Unreal skaliert beim Import auf Zentimeter).
- **Z nach oben, +Y nach vorn** (Fahrtrichtung), +X nach rechts; Ursprung `(0, 0, 0)` ist der
  Bodenpunkt unter dem Tretlager. So baut `Scripts/make_bike_models.py`; der Import in Unreal dreht
  das Mesh um 90° auf Unreals X nach vorn (`AWLBike::LoadBikeMeshes`), wer das Modell direkt im
  Unreal-Editor ansieht, dreht es genauso.
- **Maße des jetzigen Rads** (`Source/Wattlands/WLBike.cpp`, Canyon Aeroad CFR in Größe M):
  Laufradradius 34 cm, Hinterachse bei Y = −41 cm, Vorderachse bei Y = +58 cm, Tretlager bei
  Z = 30 cm, Lenkachse bei (X / Y / Z) = (0 / 41,7 / 80) cm. Sattel bei Z = 99 cm, Hände bei
  Z = 94 cm – daran hängen Fahrerpose und Pedal-IK.
- **Getrennte Dateien** für Teile, die sich gegeneinander bewegen, je ein Objekt pro Datei:
  `..._frame` (Ursprung am Boden unter dem Tretlager), `..._steered` (Gabel, Vorbau, Lenker;
  Ursprung auf der Lenkachse), `..._rear_wheel` und `..._front_wheel` (Ursprung in der Achse).
  `..._crank` (Kurbelgarnitur, Ursprung in der Tretlagerachse, rechter Arm nach vorn = Kurbelwinkel 180°;
  das Spiel dreht sie mit `CrankPivot`, seit 41.1). `make_bike_models.py` schreibt genau diese fünf, je in drei
  Detailstufen. Dateinamen `bike_<typ>_{frame,steered,rear_wheel,front_wheel,crank}.glb`
  (Typen: `aeroad`, `steel`, `alu`, `tt`, `bmx`, `damen`, `trekking`); welche Garage-ID auf welchen Typ
  zeigt, steht in `WLGear::BikeModel` (`Source/Wattlands/WLGear.h`).
- **Materialien**: einfaches glTF-PBR (BaseColor, Metallic, Roughness), 1k–2k-Texturen, kein Alpha
  außer bei durchsichtigen Teilen. Der Import nutzt die Master-Materialien unter `/Game/Materials/`
  (`M_Kenney`, `M_Color`, `M_Jersey`).
- **Texturen (47.1)**: Ab Detailstufe 3 nimmt `AWLBike::LoadBikeMeshes` `M_Bike` statt `M_Color`; die Stufen
  darunter bleiben flach (und behalten die Instanzfarben der Bots). `Scripts/make_bike_textures.py` zeichnet
  sechs nahtlose Kacheln nach `RawAssets/Bikes/Textures/`, `import_assets.py` legt sie nach
  `/Game/Bikes/Textures`: Lack-Orangenhaut als Normal Map und Rauheit, ein 2×2-Köpergewebe für die
  Carbongabel und -sattelstütze, einen Felgendruck (dunkle Fläche, helle Drehspuren und „WATTLANDS AERO“),
  Reifenflanken mit Gummi und „WATTLANDS 700x28C“ sowie die Sattelnaht. Die Schrift ist bewusst hell auf
  dunklem Grund, weil die Slot-Farbe die Textur multipliziert und nur Helleres noch durchkommt. Die
  Druckkacheln sind 4096 px breit und nur so hoch, dass ein Texel quadratisch bleibt; ein quadratisches
  Bild zöge das 25:1-Rechteck aus U und V jede Letter 25-mal in die Länge. Die Schriftgröße steht deshalb
  in Metern (rund 9 mm an der Reifenflanke, 8 mm an der Felge), und die Kopie auf der Gegenseite ist
  gespiegelt bzw. gedreht, damit sie von beiden Seiten richtig liest. Die UVs
  erzeugt der Blender-Bau für **alle**
  Stufen, weil ein Material alle LODs eines Teils versorgt: `box_uv` in Metern auf Rahmen und Cockpit,
  `revolve`/`torus` mit U als einer Umdrehung und V um den Querschnitt auf den Laufrädern, `planar_uv` auf
  dem Sattel (die Naht liegt dort bei U 0,5). `bike_lods_check.py` prüft, dass jedes Primitive UVs hat und
  Felgen und Reifen U von 0 bis 1 spannen.
- **Detailstufen (41.1)**: high ist die Datei selbst (LOD0, bis 5 m), mid `..._lod1.glb` (LOD1, 5–15 m), low
  `..._lod2.glb` (LOD2, das Modell aus 38.4). `import_assets.py` hängt mid und low als LODs an das Static Mesh
  des Teils, die Slots über den Materialnamen; die Umschaltabstände gelten für jedes Teil gleich (Bildgröße aus
  dem eigenen Begrenzungsradius). Budget je Rad: low 7 000–12 000, mid 15 000–60 000, high 60 000–250 000
  Dreiecke (heute etwa 8 500 / 40 000 / 175 000); Nanite ist dafür nicht nötig.
  `Scripts/bike_lods_check.py` (in `check.sh`) prüft Dateien, Budgets, Materialfolge und dass Sattelhöhe,
  Lenkerbreite, Reifenradius und Kurbel auf allen Stufen auf 8 mm gleich bleiben.

## Fertige Modelle

| Modell | Skript | Datei | Vorschau |
| --- | --- | --- | --- |
| Sieben Fahrradtypen: Aeroad, Stahl-Klassiker, Alu-Renner, Zeitfahrrad, BMX, Damenrad, Trekkingrad, je in drei Detailstufen | `Scripts/make_bike_models.py` mit `bike_wheels.py`, `bike_cockpit.py`, `bike_drive.py`, `bike_mesh.py` | `RawAssets/Models/Bikes/bike_<typ>.glb` (ganz, high) und `bike_<typ>_{frame,steered,rear_wheel,front_wheel,crank}{,_lod1,_lod2}.glb` (fürs Spiel) | `Saved/BikePreviews/bike_<typ>_<stufe>_side.png`, `..._three_quarter.png`; Nahansichten mit `--view cockpit/drive/wheel/saddle` |
| Front and rear lamp shared by all bikes (126.1), one level, slot `Lamp_Lens` glows | `Scripts/make_bike_models.py --lamps` (also built by a run without `--type`), mounts in `Scripts/bike_contacts.py` | `RawAssets/Models/Bikes/bike_lamp_{front,rear}.glb` | with `--render <folder>`: `bike_lamp_front.png`, `bike_lamp_rear.png` |
| Fahrer und Fahrerin (Beinlänge 0,84 m, drei Detailstufen mit rund 5 948 / 18 173 / 113 536 Dreiecken auf einem CC0-Basismesh; die Fahrerin 5 929 / 18 086 / 113 292) | `Scripts/make_rider_model.py` | `RawAssets/Models/Rider/rider_male_{low,mid,high}.glb` und `rider_female_{low,mid,high}.glb` | `Saved/RiderPreviews/rider_{male,female}_high_front.png`, `_side`, `_back`, `_head_front`, `_head_side`, `_head_back`, `_head_q`, `_grip` |
| Straßenfiguren männlich und weiblich, je fünf Posen und zwei Detailstufen (nah rund 6 200, fern rund 1 450 Dreiecke, rund ein Viertel) | `Scripts/make_people_models.py` | `RawAssets/Models/People/people_<figur>_<pose>_<stufe>.glb`, dazu `people_<figur>_anim.glb` mit sechzehn Schleifen | mit `--render <Ordner>` entsteht dort `people_<figur>_<stufe>.png` mit allen Posen in einer Reihe |
| Spectators from 14 Microsoft Rocketbox avatars (MIT, 110.1) on the same skeleton, near about 4 000, far about 1 300 triangles; first choice in the game | `Scripts/make_rocketbox_people.py`, loops from `Scripts/people_mocap.py` | `RawAssets/Models/People/people_rb_<name>_<pose>_<level>.glb`, `people_rb_<name>_anim.glb`, `Textures/T_RB_*` | see the head of the script |

Bauen und ansehen:

```bash
"/Applications/Blender.app/Contents/MacOS/Blender" -b --python Scripts/make_bike_models.py -- \
    --out RawAssets/Models/Bikes --render Saved/BikePreviews
```

`--type damen --type tt` baut nur diese Typen (auch mehrfach angebbar), das spart die übrigen sechs;
`--detail high` nur diese Stufe, `--view cockpit` (auch `drive`, `wheel`, `saddle`) rendert Nahansichten.
Die Teile baut je ein Modul: Rahmen, Gabel, Sattelstütze und Anbauteile `make_bike_models.py`, Laufräder mit
Reifen, Bremsscheibe und Kassette `bike_wheels.py`, Sattel und Cockpit mit Brems-/Schaltgriffen
`bike_cockpit.py`, Kurbel, Kette, Schaltwerk und Umwerfer `bike_drive.py`; Hilfen und Maße `bike_mesh.py`.
Seit 97.3 liegen Kontrollpunkte, Querschnitte und Radien der Lenker in `bike_bars.py` (reines Python ohne
`bpy`): `bike_cockpit.py` zieht seine Rohre daraus, `bike_contacts.py` legt die Hände auf dieselben
Mittellinien und Querschnitte.

Alle Typen teilen die Rahmengeometrie des Aeroad (Reach 393, Stack 580, Lenkwinkel 73,25°, Sitzwinkel
73,5°, Kettenstrebe 410, Radstand 988, Steuerrohr 142): Tretlager, Achsen und Steuerrohr sind gleich.
Sattel, Sattelstütze, Vorbau und Lenker stellt seit 38.4 `Scripts/bike_contacts.py` je Rad auf den
Fahrer ein, wie beim Bikefitting: Sattelhöhe für 38° Kniebeugung, Sitzwinkel, Rumpfwinkel, Ellbogen
und Lenkerhöhe je Radtyp; daraus folgen Sitzpunkt, Griffe und das Vorbauende. `make_bike_models.py`
liest diese Werte, `bike_contacts.py --write` schreibt dieselben für die Haltung nach
`Source/Wattlands/WLBikeContacts.h`, `--selftest` (in `check.sh`) prüft, dass der Header aktuell ist
und Vorbau und Sattelklemme im üblichen Bereich liegen. Die Griffe der geraden und Riser-Lenker enden am
Handgelenk-Ziel der Sitzfigur, damit die Handfläche auf dem Griff liegt statt hinter ihm; die erste Fassung
zeichnete sie drei Zentimeter davor. Für Oberlenker, Unterlenker und Aero hält der Header zusätzlich bis
zu zwei weitere Handpositionen je Rad samt Rumpfwinkel; `--selftest` prüft, dass jede davon in
Armreichweite der Figur liegt (die Aero-Hand greift am Schalter an der Spitze der Erweiterung; der Fit misst
die Auflage an einem Punkt 6 cm hinter dem Vorbauende (`PAD_AT`), die Auflage selbst ist 12,5 cm lang).
Seit 97.3 hat der Header einen Griff je Rad und Haltung (14 Zeilen statt einer je Griffart), abgeleitet aus
dem eigenen Lenker (`bike_bars.parts`): Handflächenpunkt um Querschnittstiefe plus Handballen über der
Mittellinie, Achse, Knöchelrichtung, Handflächennormale, Durchmesser, die Zusatzbeugung der Finger
(`WrapDeg`) und unter jedem Fingerknöchel die Stangenmitte samt Querschnittsweite alle 45° (`FBarAt`,
für die Fingerprüfung in `Wattlands.Pose.Fit`). Oberlenker: Zeigefinger an der Bandkante 7,5 cm neben der
Mitte, kleiner Finger am Beginn der Biegung; Unterlenker: kleiner Finger am Lenkerende; Aero: Zeigefinger
1,1 cm vor dem Ende des Schalters. `--selftest` prüft je Zeile Handfläche auf der Oberfläche, Rollwinkel,
Fingerbeuge entlang der Stange und die vier Finger auf dem greifbaren Stück. Seit 97.4 gilt das ohne Ausnahme
auch für das Damenrad: sein Lenker schwingt an der Hand 33–43° zurück, deshalb setzt `fit()` ihn um den Vorlauf
des Schwungs an der Hand zurück (4,5 cm), damit die Handfläche wie bei den anderen Rädern am Handgelenk-Ziel liegt.
`build_all.sh` baut die Räder, der Import ersetzt sie jedes Mal. Sie
unterscheiden sich außerdem in Rohrverlauf, Cockpit, Felgen und Anbauteilen:

- **Aeroad**: Aero-Rohre mit abgeschnittenem Profil, versenkte Sitzstreben, integriertes Cockpit
  mit 130 mm Drop, 55 mm tiefe Felgen.
- **Stahl-Klassiker**: schlanke Rundrohre, klassische Sitzstreben, Rundlenker mit Hoods, flache
  Felgen, brauner Sattel.
- **Alu-Renner**: gerade Rohre, abfallendes Oberrohr, Rennlenker, flache Felgen.
- **Zeitfahrrad**: Basislenker mit Hörnern nach vorn, Auflieger mit Armauflagen, tiefe Felgen.
- **BMX**: abfallendes Oberrohr, kurzer Vorbau, Riser-Lenker (der Rahmen bleibt radgroß, weil alle
  Typen dieselben Achsabstände haben).
- **Damenrad**: Tiefeinsteiger, ein einzelnes tief gezogenes Unterrohr, hoher Vorbau und nach hinten
  geschwungener Lenker für die aufrechte Haltung.
- **Trekkingrad**: Flachlenker, Schutzbleche an beiden Rädern, Gepäckträger hinten.

Bis Detailstufe 2 sind alle Rahmen einfarbig (die Garage färbt sie um); ab Stufe 3 kommen die gezeichneten
Texturen aus dem Abschnitt oben dazu. Markenlogos fehlen in jeder Stufe bewusst (Markenrecht).

Kurbel, Kettenblatt, Kette und Pedale sind **nicht** im Modell: Die zeichnet das Spiel selbst und
bewegt sie mit der Trittfrequenz (`Source/Wattlands/WLBike.cpp`); Kurbellänge, Pedalachse und Fußstellung
kommen ebenfalls aus `bike_contacts.py`.

## Fahrerfigur

```bash
"/Applications/Blender.app/Contents/MacOS/Blender" -b --python Scripts/make_rider_model.py -- \
    --out RawAssets/Models/Rider --lod high --render Saved/RiderPreviews
```

`--lod low|mid|high` wählt die Detailstufe (rund 5 948 / 18 173 / 113 536 Dreiecke, mehrfach angebbar;
ohne Angabe entstehen alle drei), `--body male|female` die Figur (ohne Angabe beide).
Alle Stufen und beide Figuren entstehen aus denselben Zahlen und teilen Knochen, Material-Slots und UVs, damit das Spiel
sie im Betrieb tauscht (`AWLBike::TickRiderLod`); `import_assets.py` importiert jede vorhandene Stufe und Figur nach
`/Game/Rider/rider_<figur>_<stufe>`, nachdem es den alten Ordner gelöscht hat. Die Vorschau heißt
`rider_<figur>_<stufe>_<ansicht>.png`; `grip` zeigt die rechte Hand um ein Lenkerstück.
Die Fahrerin ist mit 1,766 m 1,9 cm kleiner als der Fahrer (1,785 m) — das weibliche Basismesh ist bei gleicher
Beinlänge oben herum kleiner, und die Beine bestimmen die Sattelhöhe, also bleiben Rad und Sitz gleich; das
Konzept rechnete mit 4–5 cm (`Docs/konzept-fahrer.md` 3.3). Ihr Trikot überbrückt die Brust (`relax_chest`), und
der Zopf (`ponytail_01/02`) hängt in beiden Figuren am Skelett: beide tragen den Streifen im Mesh, die Pose
blendet ihn beim kurzen Schnitt und unter dem Zeitfahrhelm aus.

Den Körper liefert das CC0-Bündel „Human Base Meshes“ von Blender Studio
(`RawAssets/HumanBaseMeshes/human_base_meshes_bundle.blend`, rund 49 MB, nicht im Repository); fehlt die
Datei, lädt das Skript das Bündel beim ersten Lauf herunter. Alles andere schneidet das Skript in diese
Haut: Trikot mit Ärmeln, Hose, Socken und fingerlose Handschuhe als Materialzonen, dazu Bündchen, Kragen,
Reißverschluss, drei Rückentaschen, Helm mit Paneelen (100.6, vorher Belüftung) und Kinnriemen, Sportbrille und Radschuhe. 38.7
kommt der Zeitfahrhelm dazu: glatte Schale ohne Schlitze, kurzes Heck und ein Visier von der Stirn bis
zur Wange, gebaut in derselben Datei und an eigenen Hilfsknochen (`acc_helmet_road`, `acc_helmet_tt`,
`acc_glasses`) aufgehängt; die Haut
wiegt Blender am Skelett, die aufgesetzten Teile erben das Gewicht des nächsten Körperpunkts; am Ende
bleiben vier Einflüsse je Vertex. Alle Stufen behalten die modellierte Haut (Multires 1), die hohe
glättet sie zusätzlich einmal; sonst unterscheiden sich die Stufen im Dezimier-Ziel und in der
Zahl der Ringe an den aufgesetzten Teilen.

Die aufgesetzten Bänder — Kragen, Ärmelbündchen, Handschuhrand, Sockenbund, Saum — sitzen auf den
Schnittkanten der Haut. `cut_kit` schneidet jeden Kit-Rand in den Körper und gibt die Schnittkanten
zurück; `band_part` legt ein Profil aus vier bis sechs Reihen darauf, jede Reihe auf der Haut, die auf ihrer
Radialen außerhalb des Schnittpunkts liegt, um ihr Versatzmaß angehoben. 38.5: Die Schnittpunkte
werden dabei in der Reihenfolge der Kanten abgelaufen, nicht nach dem Winkel um ihren Mittelpunkt
sortiert. Am Handgelenk ist der Querschnitt wegen des Daumens nicht sternförmig; die Winkelsortierung
faltete das Band über sich selbst, und der weiße Handschuhrand riss beim Faustschluss auf. Von einem
Schnitt bleiben außerdem manchmal mehrere Stücke übrig (an den groben Stufen am Ellbogen Splitter);
das Band nimmt das längste.

Die Figur steht neutral (aufrecht, Füße auf dem Boden), die Haltung auf dem Rad entsteht im Spiel:
`AWLBike::UpdatePose` setzt das Becken auf den Sattel und richtet die Gliedmaßen per IK auf Lenker
und Pedale. Darum müssen die Knochennamen zu diesem Code passen: `pelvis`, `spine_01`–`spine_04`,
`neck_01`, `head`, `upperarm/lowerarm/hand_*`, `thigh/calf/foot/ball_*` (`_l`, `_r` für die Seiten).
Die Knochenlängen misst das Spiel beim Start und schreibt sie ins Log; die Kontaktpunkte (Sattel,
Lenker, Pedale) stehen fest im Code am Radmodell.

Kleidung steckt in derselben Haut, getrennt nur über Materialslots: `Rider_Skin`, `Rider_Jersey`,
`Rider_Shorts`, `Rider_Socks`, `Rider_Helmet`, `Rider_Glasses`, `Rider_Shoes` und `Rider_Trim`.
Hose, Handschuhe, Riemen, Sohlen, Helminnenfutter und -belüftung teilen sich den dunklen
Slot, damit die Figur bei acht Draw Calls bleibt; ohne diese abgesetzten Flächen liest sich das Trikot
wie ein T-Shirt.
Trikot, Helm, Brille und Schuhe färben die Garage (`WLGear`); eigene Helfer- oder
Schuhmodelle lohnen sich erst, wenn die Garage mehr als eine Farbe verkauft. `WLBike.cpp` sucht die
Slots über die Materialnamen statt über feste Nummern. Zubehör an den `acc_*`-Knochen schaltet das Rad
(38.7): `WLPose::Solve` schreibt den Helm, den es nicht trägt, auf Maßstab 0; das Visier des
Zeitfahrhelms liegt dabei im Brillen-Slot `Rider_Glasses`, damit es wie eine Scheibe aussieht. Die Figur gibt es in drei Auflösungen mit rund
5 644 / 17 869 / 112 856 Dreiecken (siehe oben). Die UV0 liegt zylindrisch um
die Körperachse, `u` ist eine Umdrehung (`atan2(x, y) / 2π + 0,5`, Naht hinten), `v` läuft nach unten
(`1 − Höhe / 1,8 m`, wie glTF es exportiert und wie die Engine es unverändert übernimmt) — so sitzen
Punkte, Streifen und Gewebe in Zentimetern fest.

Die Texturen zeichnet `Scripts/make_rider_textures.py` (Pillow/numpy) nach `RawAssets/Rider/Textures`
und `import_assets.py` importiert sie nach `/Game/Rider/Textures`: Strickgewebe als Normal Map
(`_N`) und als Rauheit (`_R`, Gewebe plus eine Welle im Zentimeterbereich für den Glanz), der
Trikotdruck als Maske (`_P`, weiß = Trikotfarbe, schwarz = ein dunklerer Ton derselben Farbe) und
Poren für die Haut (`_N`). Die Kacheln sind nahtlos, weil jede Welle ganze
Sinuszyklen je Kachel hat; U liegt auf einer Umdrehung um den Körper, V auf `1 − Höhe / 1,8 m`, deshalb
sitzen Chevron und Saumstreifen in Höhenmetern fest. `M_Jersey` und `M_RiderSkin` entstehen in
`setup_materials.py`; fremde Texturen (etwa aus einem gekauften Modell) kommen nicht infrage.

Im Spiel lädt `AWLBike::LoadRiderLod(<Figur>, 2)` `/Game/Rider/rider_<figur>_high/SkeletalMeshes/rider_<figur>_high` auf
den `UPoseableMeshComponent`; fehlt sie, fährt das Rad ohne Fahrer und das Log warnt. Die Figur kommt aus dem Profil
(`RiderFigure`, in der Garage wählbar) und bei Bots aus `WLGear::BotLook`; ein Wechsel tauscht nur das Mesh, die
MIDs für Haut und Haar bleiben und werden neu getönt. Danach wählt `TickRiderLod` die Stufe nach
der Kameraentfernung: unter 12 m hoch, unter 29 m mittel, darüber niedrig; die laufende Stufe dehnt die
Grenze um einen Meter, damit die Figur an der Linie nicht hin und her springt. Bots fahren immer niedrig.

Im Spiel: `import_assets.py` importiert die vier Dateien jedes Typs nach
`/Game/Bikes/<Datei>/StaticMeshes/`; welchen Satz `AWLBike::LoadBikeMeshes` lädt, entscheidet der
gerüstete Rahmen über `WLGear::BikeModel` (`bike_standard` fährt das Stahlmodell, Carbon und Aero
das Aeroad). Es hängt sie an `LeanPivot`, `SteerPivot` und die beiden Rad-Pivots, dreht sie um 90°
und färbt die importierten Materialnamen (`<Typ>_White`, `<Typ>_Black`, `<Typ>_Saddle`, `<Typ>_Rim`,
`<Typ>_Metal`, `<Typ>_Rotor`) auf die flachen Farben des Spiels. Die Primitiv-Teile (Rahmen, Gabel,
Lenker, Sattel, Räder) werden dann ausgeblendet; Kurbel, Kettenblatt, Kette, Schuhe, Helm und Brille
bleiben, weil sie das Spiel animiert. Ein Rahmenwechsel in der Garage ruft `ReloadBikeMeshes` auf,
damit das neue Modell geladen wird. Fehlt `/Game/Bikes`, baut `WLBike.cpp` weiterhin das Primitiv-Rad
und schreibt eine Warnung ins Log. Ein neu gebautes `.glb` ersetzt das alte erst, wenn
`/Game/Bikes/<Datei>` vorher gelöscht ist — der Import überspringt vorhandene Ordner.

## Straßenfiguren (Zuschauer und Passanten)

```bash
"/Applications/Blender.app/Contents/MacOS/Blender" -b --python Scripts/make_people_models.py -- \
    --out RawAssets/Models/People --render Saved/PeoplePreviews
```

Dieselben CC0-Basismeshes wie beim Fahrer, dasselbe Gerüst und dieselben Gewichte, aber Straßenkleidung
statt Trikot: T-Shirt mit kurzen Ärmeln, Hose, Schuhe und Haare als Materialzonen, die mit Schnittebenen
sauber in den Körper geschnitten werden — jede Kante mit Saum. Die Kleidung liegt einen halben bis einen
Zentimeter über der Haut, damit die Figuren nicht wie bemalte Körper wirken. Pro Datei wird eine Pose
gebacken (stehen, winken, jubeln, gehen, halten); das Spiel stellt davon viele Instanzen auf. `--figure
male|female`, `--pose …` und `--lod near|far` bauen nur den gewünschten Teil. Mit `--anim` behält die
nahe Figur ihr Gerüst und bekommt sechs Ein-Sekunden-Schleifen (46.1/46.4) für die Zuschauer direkt neben
dem Fahrer; die gebackenen Posen bleiben für den Rest des Feldes.

Die Posen stehen in Metern (X = rechts der Figur, Y = vorn, Z = hoch), der Ursprung liegt auf dem Boden.
Die nahe Stufe hat rund 6 200 Dreiecke, die ferne rund 1 450, also rund ein Viertel — an der Straße reicht die ferne, am
Bürgersteig, an dem die Kamera vorbeifährt, die nahe. Die Dateien heißen
`people_<figur>_<pose>_<stufe>.glb`; UV0 ist dasselbe zylindrische Layout wie beim Fahrer, daher tragen
die Figuren dessen Stoff- und Hauttexturen (`M_PersonCloth`, `M_PersonSkin`) unverändert. `import_assets.py`
legt die nahe Datei nach `/Game/People`, die ferne als LOD1 daneben; `Scripts/people_lods_check.py` (in
`check.sh`) prüft Dreiecksbudget, Kopfanteil, Materialplätze in fester Reihenfolge, UVs, Höhe, Schrittweite
und dass sich Jubel- und Gehpose von der Stehpose unterscheiden. Fehlt eine Figur, treten die Quaternius-Posen als Rückfall ein
(siehe `CREDITS.md`), und das Log nennt die fehlende Datei.

## Was ich außerdem von dir brauche

- Blender installiert und einmal gestartet (macOS fragt beim ersten Start nach Freigaben).
