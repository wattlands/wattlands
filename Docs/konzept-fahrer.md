# Fahrer und Fahrerin: Modell, Haltung und Bewegung

Das Fahrermodell muss aus jeder Kamera stimmig aussehen: Die Hände umfassen den Lenker, der Helm sitzt,
Gesicht und Brille sind modelliert, und der Fahrer sitzt auf jedem der sieben Räder anders — Rennrad,
Aerolenker, Zeitfahrrad, Stadtrad, BMX, Damen- und Trekkingrad. Dazu kommen Bewegungen, die man von
hinten sieht (Fuß absetzen, Trinken, Ausschütteln, Siegerpose, Gesten) und eine Fahrerin mit eigener
Figur. Das Modell entsteht in Blender per Skript, Posen und Bewegungen laufen prozedural in C++.

Leitlinien:

- **Kamera:** Gefahren wird fast immer mit der Kamera hinter dem Fahrer. Was zählt, ist, was man von
  hinten und von der Seite sieht: wie der Fahrer sitzt, wie er sich bewegt, und dass das Feld nicht aus
  Klonen besteht.
- **Reihenfolge:** Sitz auf allen sieben Rädern samt Aero und Unterlenker; Bewegungen (Fuß absetzen,
  Trinken, Ausschütteln, Siegerpose, Gesten); Vielfalt samt Fahrerin; Nahbereich (Gesicht, greifende
  Hände, Helmsitz).
- **Fehlschlag wäre:** ein schöneres Standbild, aber schwebende Hände, ruckelnde Bewegungen oder ein
  Feld, das spürbar langsamer läuft.
- **Werkzeug:** Blender per Skript (`Scripts/make_rider_model.py`), Posen und Bewegungen prozedural in
  C++ (`AWLBike`), Abnahme mit Zahlen aus Tests, Renderbildern und Spiel-Screenshots.

Hintergrund und Messwerte: `Docs/research-fahrer.md`.

## 1. Grundlage

Das CC0-Paket (`RawAssets/HumanBaseMeshes`) enthält einen realistischen Frauenkörper mit
**identischer Topologie** wie der Mann. Die Finger sind modelliert, und automatische Gewichte trennen
sie sauber (gemessen: Nachbarfinger bewegen sich ≤ 8 mm). Ein Generator-Lauf dauert 10 s.

## 2. Ziele, Nicht-Ziele

**Ziele:** die Vorgaben am Kopf, gemessen an den Zielwerten in `Docs/research-fahrer.md` (Kniewinkel,
Rumpfwinkel je Rad, Griffarten, Abläufe für Stopp, Trinken, Siegerpose, Helmsitz).

**Nicht-Ziele (bewusst, meine Entscheidung):**

- **Ausgeschlossene Technik:** kein MetaHuman (braucht Epic-Login, passt nicht in die
  Skript-Pipeline), kein Motion Capture (Klips stehend, Lizenzen), keine Stoff- oder Haarsimulation,
  keine Mimik.
- **Rahmengrößen:** keine eigenen Größen je Rad. Größenunterschiede entstehen über eine gemeinsame
  Skalierung von Rad und Fahrer (3.3).
- **BMX:** bleibt das Rad, das es ist; kein echtes 20″-BMX.
- **Pose-Komponente:** kein Wechsel weg vom `UPoseableMeshComponent`, solange die Messung keinen
  Grund liefert.
- **Später, nicht jetzt:** kräftige Statur-Varianten und Bart. Erst wenn das Gruppenbild trotz Fahrerin,
  Größe, Hautton, Frisur und Haltungs-Streuung noch nach Klonen aussieht.

## 3. Entscheidungen

### 3.1 Ein Skelett, ein Slot-Satz, Zubehör hängt an eigenen Knochen

- **Ein Skelett für alle Figuren:** Alle Figuren und Detailstufen haben **dieselbe Knochenliste in
  derselben Reihenfolge**. Beide Figuren tragen den Zopfstreifen, an denselben zwei Knochen gewichtet;
  die Frisur entscheidet nur, ob er gezeigt wird. Damit gilt ein Skelettvertrag, und ein Wechsel kann
  keine Indizes verschieben.
- **Ein Slot-Satz:** Alle Figuren und Stufen haben **denselben Satz Material-Slots in derselben
  Reihenfolge**. Der glTF-Export verwirft leere Slots, deshalb bekommt jeder Slot in jeder Datei
  mindestens ein Dreieck. `rider_lods_check.py` prüft Knochen- und Slotliste über alle Dateien.
- **Zubehör an Hilfsknochen:** Straßenhelm, Zeitfahrhelm, Brille, Frisuren und die Flasche hängen je
  an einem eigenen Knochen `acc_*`, zu 100 % gewichtet.
  - **Ausblenden:** Skalierung ≈ 0 im Pose-Schreibvorgang. Das kostet nichts extra und übersteht jeden
    Mesh-Wechsel, weil die Pose jedes Bild neu geschrieben wird. Ein `ShowMaterialSection` entfällt
    ganz.
  - **Teile mit mehreren Farben:** Dunkle Teile eines Zubehörs (Helmfutter, Helmpaneele, Riemen)
    liegen im gemeinsamen dunklen Slot, aber am Knochen ihres Zubehörs. Sie verschwinden also mit ihm.
- **Slots (9):**

  | Slot | Inhalt |
  |---|---|
  | `Rider_Skin` | Haut, Augen und Gesichtsmasken (3.9) |
  | `Rider_Jersey` | Trikot |
  | `Rider_Shorts` | Hose und dunkle Teile: Handschuhe, Sohlen, Riemen, Futter |
  | `Rider_Socks` | Socken |
  | `Rider_Helmet` | beide Helmschalen; Futter und Riemen liegen im dunklen Slot |
  | `Rider_Glasses` | Brille, und das Visier des Zeitfahrhelms (38.7: Glaslook) |
  | `Rider_Shoes` | Schuhe |
  | `Rider_Trim` | Bänder, Flasche |
  | `Rider_Hair` | Kopfhaut unter dem Helmrand, Frisuren, Zopf |

  Sichtbar sind damit 9 Abschnitte je Fahrer, einer mehr als heute.
- **Slot-Suche:** Slots werden über `GetMaterialIndex(FName)` gesucht, also exakt. Das eigene
  `FindSlot` mit Teilstring-Suche entfällt.

### 3.2 Vielfalt

- **Zwei Figuren:** `male` und `female`, je drei Detailstufen. Asset-Namen `rider_<figur>_<stufe>`.
- **Größe:** Rad und Fahrer werden gemeinsam über `LeanPivot` skaliert, je Fahrer 0,94–1,05,
  Fahrerinnen im Mittel kleiner. Alle Ziele liegen im LeanPivot-Raum, also bleibt der Sitz exakt.
  Die Räder bleiben am Boden, weil der Pivot im Bodenursprung liegt.
- **Laufzeit-Knöpfe ohne neue Assets:**
  - Hautton: 10 Stufen nach der Monk-Skala, CC BY 4.0, Eintrag in CREDITS.
    100.2: ersetzt durch gemessene Hautalbedo (Hauttyp I–VI, physicallybased.info, CC0).
  - Haarfarbe und Frisur über `acc_hair_*`.
  - Brille an oder aus.
  - Farben von Helm, Brille und Schuhen.
  - Haltungs-Streuung je Fahrer: Rumpf ±4°, Ellbogen ±8°, aus der Recherche.
- **Bots:** Bots bekommen ein eigenes Aussehen über einen Seed je Fahrer, nicht mehr die Farben des
  Spielers. Mitfahrer einer Gruppe bekommen verschiedene Seeds.
- **38.11:** Bots ziehen Hautton (vier Töne), Helm-, Brillen- und Schuhfarben, Größe
  0,94–1,05 über `LeanPivot` und Rumpf ±4° aus `WLGear::BotLook(Name)`; der Spieler behält Profil,
  Figur 1,0 und Haltung 0. Mitfahrer hinter einem Pacer tragen denselben Gruppennamen, deshalb geht der
  Platz in ihren Seed ein — für Aussehen und Rad.
- **38.12:** Zehn Hauttöne (`WLGear::SkinTones`; bis 100.1 nach der Monk-Skala, seit 100.2 gemessene Hautalbedo
  Typ I–VI, physicallybased.info, CC0), vier Haarfarben
  (`WLGear::HairColors`), Frisur Kurz/Zopf und Brille an/aus, alles als eigene Garagenzeilen neben Figur
  und Hautton; die Wahl liegt im Profil (`RiderFigure`, `SkinTone`, `Hairstyle`, `HairColor`, `GlassesOn`)
  und wechselt Figur, Mesh und Tönung sofort am Rad im Garagenbild. Bots ziehen Figur (40 % Fahrerinnen),
  Frisur (80 % Zopf bei der Fahrerin, 10 % beim Fahrer) und Haarfarbe aus demselben Seed; ein Feld mischt
  beide Figuren.
  **Offen:** Ellbogen ±8° und die Haltungs-Streuung außerhalb der Sitzhaltung (Stopp-, Tuck- und Stehpose).
- **Eigene Wahl:** Die eigene Figur wird in der **Garage** gewählt, wo der Fahrer im Bild steht: Figur,
  Hautton, Frisur, Haarfarbe, Brille.
- **Online:** Andere Spieler sehen die Wahl über Protokoll 5 (Wire-Version 6, 38.13; 3.10).

### 3.3 Beinlänge und Sattel passen zueinander

- **Beinlänge (geändert in 38.3):** Jede Figur bekommt dieselbe Beinlänge `LEG_LEN` = 0,84 m (Hüftgelenk
  bis Knöchel, `make_rider_model.py`), das entspricht einem Fahrer von etwa 1,78 m.
  - **Warum nicht die Figur an den Sattel:** Der bisherige Sattel ist für einen größeren Fahrer gezeichnet.
    Eine Figur, die dort auf 38° Kniebeugung kommt, wäre 1,89–2,0 m groß.
  - **Stattdessen wie beim echten Bikefitting:** Das Rad wird an den Fahrer angepasst. 38.4 setzt die
    Sitzhöhe je Rad (`bike_contacts.py`) so, dass das Bein bei unterer Kurbelstellung **38° Kniebeugung**
    ergibt, die Mitte von 33–43°.
  - Das ersetzt die frühere Skalierung auf 1,75 m bis zur Helmspitze, die mit jedem Zubehör wandern würde.
- **Folgen (gemessen in 38.12):** Die Fahrerin ist bei gleicher Beinlänge 1,9 cm kleiner als der Fahrer
  (1,766 statt 1,785 m, Helmspitze eingerechnet); ihre Schulterkette (Schlüsselbein plus Oberarm) ist gut
  2,5 cm kürzer, der Arm selbst nur 2 mm, also greift die Haltung über das Ellbogen- und Rumpfziel nach. Das Konzept rechnete mit 4–5 cm, das Paar aus dem
  CC0-Bündel gibt aber nicht mehr her: Oberkörper und Kopf schrumpfen nur um gut ein Prozent, wenn die
  Beine gleich bleiben. Für den Sitz ist das ohne Folge — Sattelhöhe und Kniebeugung hängen an der
  Beinlänge, nicht an der Körpergröße —, und ein künstliches Strecken der Figur wäre teurer als der
  Gewinn. `Wattlands.Pose.Fit` prüft beide Figuren auf allen Rädern.
- **Größenstreuung:** kommt dazu über 3.2.

### 3.4 Pose-Kern

- **Rechnen:** `WLPose::Solve` ist eine reine Funktion.
  - **Eingaben:** Kurbelwinkel, Haltungsgrade, Lenkwinkel, laufende Aktion mit Zeit, Sitzdaten des Rads,
    das Referenzskelett des aktuellen Assets (Elternindizes, lokale Referenzpose), Mesh-in-LeanPivot und
    Body-in-LeanPivot (für den Boden beim Stopp).
  - **Ausgabe:** das **vollständige** lokale Transform-Array.
  - **Ablauf:** Es beginnt jedes Bild mit einer Kopie der Referenzpose. Dann folgen Becken, Wirbelsäule,
    Schlüsselbeine, Kopf und die Gliedmaßen, alles im Komponentenraum von oben nach unten.
    Zwischenstände entstehen durch einen vollen FK-Durchlauf (~60 Multiplikationen). Erst am Ende wird
    in lokale Transforms umgerechnet.
  - **Achsen:** Keine feste Knochenachse. Ausrichtung immer über die Richtung zum Kindknochen, wie
    heute `Aim`. Fingerbeuge-Achsen werden je Asset aus der Referenzpose abgeleitet (Kreuzprodukt aus
    Knochenrichtung und Handflächennormale), weil der glTF-Import Y und Z tauscht.
  - **Zustand:** Federnder Zopf und Zufallspläne liegen außerhalb und gehen als Eingabe hinein.
  - **Notbremse:** Enthält das Ergebnis NaN, bleibt die Referenzpose.
- **Schreiben:**
  - `AWLBike` kopiert das Array in `BoneSpaceTransforms` und ruft `MarkRefreshTransformDirty()` auf.
  - Sind die Größen verschieden (mitten im Asset-Wechsel), wird das Bild übersprungen.
  - Die Knochen-Indextabelle wird bei jedem `SetSkinnedAsset` neu aufgebaut. Der Asset-Cache ist nach
    (Figur, Stufe) geschlüsselt.
  - `RiderMesh->AddTickPrerequisiteActor(this)`: Die Pose wird im selben Bild gezeigt, in dem sie
    entsteht. Sonst rutscht der Fuß bei 90 U/min um ~2,7 cm gegen das Pedal.
- **Sofort posen:** `AWLBike::PoseNow()` = Solve, schreiben, `RiderMesh->RefreshBoneTransforms()`. Es
  wird aufgerufen nach jedem Asset-Wechsel (Stufe, Figur), nach `ReloadBikeMeshes` und nach
  Aussehensänderungen, **auch bei Pause und offenem Menü**. Die Garage zeigt eine definierte Pose:
  sitzend, Bremsgriffe, Kurbel auf 3 Uhr.
- **Unsichtbare Fahrer:** Ein Fahrer, der nicht gerendert wird, wird weder gelöst noch geschrieben. Die
  Frist, ab der ein Fahrer als unsichtbar gilt, wächst mit der Frame-Zeit (seit 45.2 mindestens 0,2 s,
  sonst drei Frames). `WasRecentlyRendered` erlaubt selbst schon einen Frame; bei GPU-Last läuft der
  Renderer dem Game-Thread aber weiter hinterher (im Messlauf bei 2,4 fps zwei Frames), und der sichtbare
  Fahrer galt als unsichtbar — die Beine standen still, während die Pedale weiterliefen. Drei Frames
  decken zwei Frames Rückstand ab.
  - `VisibilityBasedAnimTickOption = OnlyTickPoseWhenRendered` und feste Grenzen
    (`bComponentUseFixedSkelBounds`) sparen den Bone-Refresh unsichtbarer Fahrer.
  - Eine Drosselung „ferne Fahrer jedes zweite Bild“ gibt es nur, wenn die Messung sie verlangt.
- **Online-Fahrer:** dieselbe Haltungslogik über eine gemeinsame `TickPosture`. Damit sind die fehlenden
  Gesten und die fehlende Kurvenlage behoben. Schwellen in W/kg, weil ihre FTP nicht gesendet wird.
- **Wegfall:** Die Manny-Ersatzfigur und das alte Einzel-Mesh `rider.glb` sind mit der Rig-Karte
  (38.3) entfallen. Seitdem baut `build_all.sh` die Figur mit Blender, damit ein frischer Checkout nicht
  ohne Fahrer dasteht.

### 3.5 Kontaktpunkte: am Rad generiert, an der Figur Hilfsknochen

- **Eine Quelle für alle Rad-Kontaktpunkte:** `Scripts/bike_contacts.py`, reines Python ohne `bpy`.
  - **Inhalt:** Sattel-Sitzpunkt, Tretlager, Kurbellänge, Pedal und Fußabstand (Q); Griffe als Rahmen
    (Punkt, Achse, Durchmesser, Fingerhaltung) für Bremsgriffe, Unterlenker, Oberlenker, gerade Griffe,
    Aero-Auflagen, Aero-Enden und Basislenker; Flaschenhalter, Rumpfwinkel je Haltung, erlaubte
    Haltungen.
  - **Griffe je Rad (97.3):** ein Griff je Rad und Haltung, aus Mittellinie und Querschnitt des eigenen
    Lenkers abgeleitet. Die Lenkergeometrie steht in `Scripts/bike_bars.py` (reines Python), aus der auch
    `bike_cockpit.py` die Rohre baut (3.7).
  - **Geometrie:** `make_bike_models.py` baut die Geometrie aus diesen Werten.
  - **C++:** `bike_contacts.py --write` erzeugt `Source/Wattlands/WLBikeContacts.h`.
    `bike_contacts.py --selftest` läuft in `check.sh` und prüft, dass der eingecheckte Header dem
    erzeugten Text entspricht.
- **Neue Teile am Rad:**
  - Bremshebel am Rennlenker und an den geraden Lenkern, damit die Finger etwas greifen.
  - Flaschenhalter an allen Rädern.
  - Pedale als C++-Teile wie die Kurbeln, Fuß neben der Kurbel.
- **An der Figur:** Hilfsknochen ohne Verformung (`use_deform=False`, vor den automatischen Gewichten
  angelegt):
  - `ik_sit`: Sitzbeinkontakt unter dem Becken.
  - `ik_grip_l/r`: Mitte des Handgriffs.

  Der Löser legt sie auf die Punkte des Rads. Kein Name mit `SOCKET_`, sonst macht der Import einen
  Socket daraus.
- **Lenkung:** Griffziele folgen dem Lenkeinschlag (SteerPivot). Die Hände bleiben in Kurven am Griff.

### 3.6 Skelett

Das Skelett hat heute 21 Knochen. Alle bleiben mit ihren Namen. Neu dazu, mit UE-Namen:

| Knochen | Wozu | Gewichte |
|---|---|---|
| `clavicle_l/r` | Arme hoch (Sieg, Winken) ohne zerrissene Ärmel | automatisch |
| `neck_02` | Kopf hebt sich in Aero- und Unterlenkerhaltung, ohne Hals-Überdehnung | `neck_01` nach Höhe geteilt |
| `lowerarm_twist_01_l/r` | Handfläche nach unten ohne verdrehtes Handgelenk | Kind von `lowerarm`, Geschwister von `hand`; Unterarmgewicht nach Länge geteilt |
| `thumb/index/middle/ring/pinky_01..03_l/r` | 30 Fingerknochen, Hand umfasst Griff und Flasche | automatisch auf dem Grundnetz; Knöchel aus Kantenringen |
| `ponytail_01/02` | Zopf, in beiden Figuren gewichtet (die Frisur zeigt ihn) | Verlauf über die Zopfkarten |
| `ik_sit`, `ik_grip_l/r` | Kontaktpunkte (3.5) | keine |
| `acc_helmet_road`, `acc_helmet_tt`, `acc_glasses`, `acc_hair_a`, `acc_hair_b`, `acc_bottle` | Zubehör (3.1) | 100 % |

- **Gelenkpunkte:** Sie werden über Vertex-Indizes gefunden (Mann und Frau teilen die Topologie), nicht
  über männliche Startkoordinaten.
- **Korrekturen:**
  - Hüftgelenk heute x ±0,142 m, anatomisch ~±0,09.
  - Handgelenk 2–3 cm zu hoch.
  - Das Handknochen-Ende wandert zum Mittelfingerknöchel. Der Handschuh-Schnitt bekommt einen eigenen
    Wert.
- **Kit-Zonen:** Sie werden nur aus den 21 Kernknochen gebildet. Neue Knochen würden sonst die
  Zonen-Tabelle sprengen.
- **Hohe Stufe kleiner:** Die höchste Stufe geht von 281 k auf **~106 k Dreiecke**. Multires-Stufe 1
  ohne zusätzliches Subsurf: Nahaufnahmen sehen gleich aus, das GLB schrumpft von 10,2 auf 3,7 MB.

### 3.7 Hände

- **Griffe:** Jeder Griff ist ein Rahmen am Rad (3.5) plus eine Fingerhaltung, also Beugewinkel je
  Fingergelenk für die Griffart:

  | Griff | Fingerhaltung |
  |---|---|
  | Bremsgriff | Daumen innen, Zeige- und Mittelfinger am Hebel; Hand nach außen gerollt (halber Handschlag) |
  | Unterlenker | Handschlag: Handrücken außen, Finger um die Längsachse |
  | Oberlenker | Handfläche nach unten |
  | gerader Griff | voll umfasst, Finger über dem Hebel, Handfläche nach unten |
  | Aero-Ende | Handschlag um das Horn, leicht nach unten gekippt |
  | Aero-Aufsatz | Handschlag um die hochgebogene Spitze |

  89.1: Stangen in Fahrtrichtung werden im Handschlag gehalten, quer laufende mit der Handfläche nach unten
  (`GRIPS` in `Scripts/bike_contacts.py`; der Selbsttest prüft, dass die Fingerbeuge um die Stangenachse läuft).
  | Flasche | 74 mm |
  | Gesten | Faust, Daumen hoch, Zeigefinger, offene Hand |

- **Griff je Lenker (97.3):** `WLBikeContacts::Grips` hat eine Zeile je Rad und Haltung (14 statt 6).
  `bike_contacts.py` legt die Hand auf den echten Lenker (`bike_bars.parts`): `ik_grip` liegt entlang der
  Handflächennormale um Querschnittstiefe plus 0,95 cm Handballen über der Mittellinie. Die Haltung
  (`GRIPS`) gibt nur Rollwinkel, Knöchelrichtung und den Anker auf dem greifbaren Stück vor:
  - Bremsgriff: Knöchel geradeaus, 25° nach unten, Handfläche 46° nach innen gerollt.
  - Oberlenker: Zeigefinger an der Bandkante 7,5 cm neben der Mitte, kleiner Finger am Beginn der Biegung.
  - Unterlenker: kleiner Finger am Lenkerende.
  - Gerader Griff: kleiner Finger am Griffende, Handfläche 15° auf den Ergo-Flügel zurückgerollt.
  - Aero: Zeigefinger 1,1 cm vor dem Ende des Schalters.

  Je Fingerknöchel schreibt der Header die Stangenmitte und die Weite des Querschnitts alle 45° (`FBarAt`).
  `Wattlands.Pose.Fit` misst jeden Finger an seiner eigenen Stelle: Mittel-, Endgelenk und Spitze müssen
  0,4–1,6 cm über der Kontur liegen, für Mann und Frau, bei 0° und ±8° Lenkung; der Bremsgriff ist
  ausgenommen (Zeige- und Mittelfinger greifen nach vorn zum Hebel). Die Kontur kennt den Aero-Flügel
  (2,5 cm nach vorn) und den Ergo-Flügel (3,3 cm nach hinten). Die Fingerhaltung bleibt eine Zeile je
  Griffart (`WLPose::Curl`); ein Lenker, auf den sie nicht passt, legt Grad in den äußeren Gelenken dazu
  (`WrapDeg`: Aero-Flügel des Aeroad +8°, Ergo-Griffe von Trekking- und Damenrad +3°). Der Lenker des
  Damenrads schwingt an der Hand 33–43° zurück; seit 97.4 setzt `fit()` ihn um den Vorlauf des Schwungs an der
  Hand zurück (4,5 cm), so liegt auch dieser Griff in Armreichweite und wird ohne Ausnahme geprüft.
- **IK-Ziel:** Zuerst die Handausrichtung aus der Griffachse. Dann ist das Handgelenk-Ziel = Griffrahmen
  × inverse(lokaler Versatz von `ik_grip`).
- **Alle Stufen:** Fingerhaltungen gelten auch für die niedrige Stufe. Das ist billig, nur lokale
  Rotationen.

### 3.8 Haltungen

Die Haltung wird je Bild aus dem Zustand abgeleitet, gilt für Spieler, Bots und Online-Fahrer und ist
weich überblendet:

| Haltung | Wann | Räder |
|---|---|---|
| Bremsgriffe | Standard | Rennräder |
| Oberlenker | sitzend bergauf > 5 %, mäßige Last | Rennräder |
| Unterlenker | sitzend ≥ 1,3 × FTP, Sprint im Stehen, Abfahrt > 45 km/h | Rennräder |
| Aero | sitzend, > 25 km/h, < 4 % | Zeitfahrrad |
| Basislenker | bergauf, im Stehen, langsam | Zeitfahrrad |
| Gerade Griffe, aufrecht | immer | Stadt, Trekking, BMX |
| Stehen | wie heute | alle |
| Supertuck | wie heute | nur Rennräder |
| Stopp | < 0,3 m/s, 0 W und Tritt 0; die Pose blendet über 1 s | alle |

- **Griffwechsel per Zufall:** Gewechselt wird nicht nur nach Regel. Ein Griffwechsel per Seed alle
  3–10 min (sitzend) lässt Oberlenker und Unterlenker auch bei ruhiger Fahrt vorkommen; Profis wechseln
  alle 10–15 min.
- **Taste „Griff“ (L) und Chip:** schaltet Bremsgriffe → Oberlenker → Unterlenker (Zeitfahrrad:
  Basislenker ↔ Aero) und hält die Wahl für einige Minuten gegen die Automatik.
- **Aero-Reichweite:** Die Erweiterung des Zeitfahrrads ist für diese Figur lang. Die Hand greift deshalb
  am Schalter an der Spitze, und die Armauflage sitzt nur 2,1 cm über dem Vorbau: bei der ersten Auflage 4,6 cm
  über dem Vorbau und 9,4 cm vor ihm reichte der Oberarm nicht, der Unterarm lag 5 cm in der Auflage. So landet
  der Ellbogen 0,5 cm in der Auflage (Toleranz 1 cm), und die Aero-Haltung senkt den Rumpf auf 8°.
- **Hand am Schalter:** 97.3: der Zeigefinger 1,1 cm vor dem Schalterende; 97.5: 2 cm, hinter der Schaltwippe,
  die vorher durch den Handrücken stach, Fingerknöchel 23° statt 14° nach unten. 97.6: Die Wippe kommt am Ende
  des Schalters heraus statt in seiner Mitte. Dort lag sie auf Höhe des Daumens (0,3–0,5 cm über seiner Achse)
  und schaute von oben zwischen Daumen und Zeigefinger heraus; jetzt beginnt ihre Mittellinie über seiner
  Oberseite. 97.7: Der Daumen lag wie an den anderen Griffen über dem Lenker und lief am steilen Ende der
  Erweiterung quer durch den Schalter (0,6 cm neben dessen Achse). Jetzt läuft sein erstes Glied hinter dem
  steilen Ende der Erweiterung knapp unter dem Schalter vorbei (`WLPose::Solve`, `ThumbRound`): seine Achse liegt
  1,0 cm über der Oberfläche von Schalter und Erweiterung, bei 0,9 cm Daumenradius also 1 mm Luft. Die beiden
  äußeren Glieder beugen sich am Aero-Griff nach vorn statt nach hinten (Zeile `Aero` in `Curl`, Daumen 20/−35/−30)
  und haken sich innen um die Erweiterung; die Achse des Endglieds liegt 1,3 cm (Mann) bzw. 1,6 cm (Frau) über deren
  Oberfläche, das Endglied auf dem Mittelglied des Zeigefingers (Abstand nur von Hand gemessen, kein Test).
  `bike_contacts.py --selftest` prüft Zeigefinger, Daumen und Handfläche gegen Wippe, Schalter und Erweiterung;
  `Wattlands.Pose.Fit` schreibt den gelösten Daumen und Zeigefinger ins Log („aero thumb“), an dem das Modell
  gemessen ist.
- **Stopp-Ablauf:**
  1. Kurbel auf 6 Uhr.
  2. Gesäß vor den Sattel.
  3. Fuß auf den Boden, 10 cm neben der Pedallinie (Ball 26,5 cm von der Mittellinie, 97.8); das Rad
     kippt 6–8° zum Standbein.
  4. Kurbel auf 2 Uhr bereit.
- **Losfahren:** zurück in den Sattel, nach 1–2 Tritten eingeklickt.
- **Standbein:** links oder rechts, aus dem Seed.
- **Rennstart:** Beim Rennstart steht das Feld mit Fuß am Boden.

### 3.9 Kopf

- **Straßenhelm neu (38.14):**
  - Rand 1–2 Fingerbreit über den Brauen, waagrecht.
  - Schale rundum 20–25 mm über dem Schädel, mit Nackenbügel.
  - Riemen bilden ein V unter den Ohren.
  - Kinnriemen mit 1 Fingerbreit Luft.
  - **Umgesetzt:** `make_rider_model.py` prüft die gebauten Werte beim Bau und bricht bei Abweichung ab:
    Rand 20–21 mm über der Braue und Nackenbügel 10 mm unter der Ohrlinie an den gebauten Randpunkten.
    Schale 21 mm, Riemen-V 22 mm unter dem Ohr und Kinnriemen 17 mm Luft sind Konstruktionswerte (der
    Randpunkt wird mit der Schalenweite gebaut), die als Grenzen gesichert sind.
    Der Brillenbügel endet über dem Ohr, wo die Riemen ansetzen, und steht 4 mm von der Haut ab.
- **Zeitfahrhelm (neu):**
  - Kurzes Heck, das in Aero-Haltung am Rücken anliegt.
  - Visier bis zur Wangenhöhe.
  - Auf dem Zeitfahrrad ersetzt er den Straßenhelm, das Visier ersetzt die Brille.
  - Ein Zopf bleibt unter dem Heck, also gibt es eine eingeschlagene Zopf-Variante. **Umgesetzt (38.12):**
    der Zeitfahrhelm blendet den Zopf über den Zubehör-Bit aus, der Straßenhelm zeigt ihn.
- **Zopf (38.12):** Die zwei Knochen `ponytail_01/02` hängen an der Kopfkette, aber ihre Lage ist die des
  Rückens: `WLPose::Solve` setzt jeden der beiden Knochen auf den Wirbelsäulenknochen, über dem sein Drittel
  liegt (`spine_04` oben, `spine_03` unten), mit dem Abstand aus der Referenzpose — der Abstand, den der
  Streifen dort zum Rücken hat. Der Rumpf ist an dieselben Knochen gewichtet, also neigt sich der Zopf mit
  ihm und bleibt so weit vor dem Trikot, wie er gebaut ist. Ein am Kopf ausgerichteter Zopf stünde im Sitz
  nach hinten ab; ein nur um die Rumpfneigung gedrehter läge im Trikot, weil der Rücken beim Vorbeugen
  stärker wölbt als die Knochen.
  Die Spitze baut `WLPose::CarriedTailTip` aus derselben getragenen Linie, um die beiden Segmente
  verlängert, plus dem Wind: 10 cm je 100 km/h nach hinten, in der Kurve 3 cm je m/s²
  Querbeschleunigung nach außen. Sie liest dafür nie den letzten Solve — sonst schöbe sich die eigene
  Drehung des Zopfs Frame für Frame weiter nach hinten, bis er waagerecht steht. Ohne Spitze bleibt der
  Zopf so, wie die Wirbelsäule ihn trägt.
- **Brille:** Gläser mit Bügeln, die über den Helmriemen laufen. **Umgesetzt (38.14):** die Bügel enden
  oben am Ohr, wo die Riemen anfangen, und laufen 4 mm vor der Haut über sie hinweg.
- **Gesicht (38.14):**
  - **UV1:** Die Kopfhaut wird frontal in die linke zwei Drittel der Kachel projiziert (Mittellinie
    U 0,33, halbe Kopfbreite 0,31). Die Kachel ist im Maskenraum gezeichnet (v = 0 am Kinn) und liegt
    kopfüber im Bild; der Shader liest die Zeile über die glTF-V. Deshalb bekommt das Kinn glTF-V 1 und
    die Braue 0 (Blender-V = Höhe über dem Kinn, der Export spiegelt). Die Augen sind zwei Kugeln im Disc-Atlas
    rechts (0,85 / 0,55: Lederhaut 0,045, weich zu den Lidern auslaufend, Iris 0,022 mit Pupille 0,008; 89.2). Ohne diesen Atlas würde die frontale Projektion
    die Augen platt aufs Gesicht legen. Alles, was keine dieser UVs bekommt — Hinterkopf, Hals, Hände —,
    bleibt auf (0, 0), dem neutralen Texel der Maske. Die Ohren liegen im frontalen Streifen und bekommen
    die Projektion mit (dort ist die Maske neutral; Review 38.14) und sind unter dem Helmrand sichtbar.
  - **Prüfung:** `rider_lods_check.py` prüft neben Vorhandensein und Neutralfarbe auch die Richtung
    (Braue liest niedriges V, Kinn hohes): die gespiegelte Projektion aus dem Review 38.14 setzte Lippen
    über den Mund und Brauen aufs Kinn, und keine Sichtprüfung des Gesichts allein hätte das gefunden.
  - **Maskentextur:** **eine gemeinsame Masken-Textur** 1024² für beide Figuren, linear importiert.
    Die Brauen liegen über den Augen (die Projektion legt die Augen auf U 0,209/0,452); der Selbsttest
    der Textur prüft das und dass sie sich nicht über dem Nasenrücken zu einer Braue treffen (Review
    38.14: sie lagen auf halbem Weg und trafen sich).

    | Kanal | Maske |
    |---|---|
    | R | Brauen und Stoppeln (Rauschen); in der Iris Pupille und dunkler Rand (89.2) |
    | G | Lippen |
    | B | Lederhaut |
    | A | Iris |

  - **Material:** `M_RiderSkin` mischt Hautton → Haarfarbe, Hautton × `LipTint` (89.2: ein festes Lippenrot wirkte auf dunkler Haut wie Lippenstift), gedämpftes Weiß, braune Irisfarbe, dunkelt R × A zur Pupille ab, mit weniger
    Rauheit auf den Augen. Eine Farbtextur mal Hautton würde die Lederhaut bei dunkler Haut braun färben.
  - **Mund:** geschlossen.

### 3.10 Aktionen und Protokoll 5

- **Aktionen:** Aktionen sind zeitgesteuerte Abläufe aus einer Tabelle von Stützposen (Zeit,
  Handziele links/rechts, Fingerhaltung, Rumpf- und Kopfversatz, Treten an/aus). Eine Aktion läuft über
  der Haltung:

  | Nr | Aktion | Auslöser | Netz |
  |---|---|---|---|
  | 1 | Daumen hoch (Anfeuern, echter Daumen) | R, Chip | ja |
  | 2 | Winken | G, Chip | ja |
  | 3 | Ellbogen (Vorbeiwinken, deutlich) | B, Chip | ja |
  | 4 | Siegerpose: aufrichten, Arme im V, Kopf hoch, Treten stoppt | V, Chip; automatisch für den Führenden in den letzten 25 m, sonst an der Linie | ja |
  | 5 | Zeigen (Hinweis auf die Straße) | Chip | ja |
  | 6 | Trinken: freie Hand an den Oberlenker, Flasche aus dem Halter, Mundwinkel, 2–3 Schlucke, zurück; 6,5–9 s (97.2) | T, Chip; automatisch alle 4–8 min | nein, lokal per Seed |
  | 7 | Arme ausschütteln: ein Arm hängt und schüttelt 3–4 s, dann evtl. der andere | X, Chip; automatisch alle 5–10 min | nein, lokal per Seed |

- **Ausschütteln (97.5):** Die Hand hängt 85 % der Armlänge unter der Schulter, 8 cm dahinter und 14 cm
  außen, also neben dem Oberschenkel statt vor dem Knie (`Wattlands.Pose.Continuity`: ≥ 16 cm von Ober- und
  Unterschenkel über eine ganze Kurbelumdrehung). Das Handgelenk schlackert mit dem Schwung, ±20° eine
  Vierteldrehung hinter ihm.

- **Siegerpose kurz halten:** Die ganze Siegerpose dauert < 4 s, weil die Ergebnisliste 4 s nach dem
  Ziel öffnet.
- **Automatisch:** Trinken und Ausschütteln laufen nur sitzend, über 15 km/h, nicht in Aero, Tuck,
  Stopp oder Sprint, nicht im letzten Rennkilometer.
- **Flasche:** Die Flasche gehört zum **Fahrer-Mesh** (`acc_bottle`). Der Löser setzt den Knochen
  während der Fahrt auf den Halter des Rads, beim Trinken in die Hand. Am Rad sitzt nur der Halter.
- **Trinken im Ablauf (97.2):** Griff zum Halter 0,8 s (Oberkörper beugt sich und rollt 5° zur Flasche,
  Kopf blickt 8° nach unten), Zugreifen 0,25 s (die Finger schließen erst hier), Heben 1,3 s, am Mund
  1,8–4,3 s mit 2 Schlucken (ab 7,5 s 3), zurück spiegelbildlich. Die Flasche kippt beim Heben **über
  oben** (eine Neigung in der Längsebene des Rads bis 212°, Deckel 32° unter waagerecht; 97.5, vorher 220°/40°,
  da stand die Flasche mit der Hand vor der Brille), sie kommt schon
  gekippt am Mund an; ein Schluck hebt den Boden um 6°. Der Weg geht erst 6 cm entlang des Halters
  heraus, dann rechts am Oberrohr und vor der Brust vorbei und von vorn oben an die Lippen. Der Kopf
  neigt sich dabei 28° nach hinten (+2° je Schluck; 97.5, 18° sah man kaum), `MouthPoint` folgt der Neigung. Die Hand hält die
  Flasche **außen**: die Flaschenachse liegt `BottleOffset` = 5 cm neben `ik_grip` entlang der
  Handflächennormale, die Finger umschließen sie (Fingerhaltung `Bottle`, lockerer als die Faust), der
  Daumen zeigt zum Deckel; im Halter liegt die Handfläche 20° höher auf der oberen rechten Flaschenseite
  (`DrinkGripTilt`), damit die Finger nicht ins Unterrohr greifen, und wird beim Herausziehen waagerecht; am
  Ende des Hebens dreht sie sich 35° unter die Flasche (`DrinkUnderTilt`, 97.5), so bleibt die Hand ≥ 2,5 cm
  unter den Augen (`acc_glasses`). Der Ellbogen wandert mit der Kippung von außen-hinten nach unten-außen-vorn.
  Wie ein echter Fahrer senkt die Figur zuerst die rechte Schulter: das Schlüsselbein dreht sie um
  `DrinkShoulder` (3 cm vor, 8 cm tiefer, `FInput::ShoulderDrop`) zum Halter. Den Rest
  deckt die Vorbeuge: `DrinkLean` misst sie am Handgelenkziel und wiederholt die Messung an der gebeugten
  Pose, bis die Reichweite (≤ 0,95 Armlänge) passt. Geprüft von `Wattlands.Pose.DrinkPath` und
  `Wattlands.Pose.Continuity` (Kinn, Brust, Oberschenkel frei, Deckel an den Lippen, Kopf hinten,
  Ellbogen unten, Lippen ≥ 5 cm über dem Lenker, Schulter ≥ 6 cm gesenkt), für beide Figuren auf jedem
  Rad. Rennräder brauchen höchstens 35° Vorbeuge (Mann 21–30°, Frau 23–32°, vorher bis 45°; Zeitfahrrad
  14/17° am Basislenker, auf den Aufliegern startet kein Trinken). Ausnahme ist das Hollandrad: Halter
  103 cm von der Schulter, 60° beim Mann, 63° bei der Frau (Lippen 13,4 bzw. 10,9 cm über dem Lenker); bis
  der Halter dort höher sitzt, gilt für es 66° als Grenze. Mehr Rollen hilft nicht, es schiebt die Schulter nach außen.
- **Protokoll 5:** **ein** Versionssprung für Aussehen und Gesten-IDs 1–5.
  - **Aussehen in 8 festen Bytes:**
    1. Figur
    2. Hautton
    3. Frisur
    4. Haarfarbe
    5. Brille
    6. Helmfarbe (Katalog-Index)
    7. Brillenfarbe (Katalog-Index)
    8. Schuhfarbe (Katalog-Index)
  - **Prüfen:** Jeder Index wird beim Entpacken begrenzt; außerhalb gilt der Standard. Gesendet wird
    `Gesture ≤ 5`, nie Trinken oder Ausschütteln.
  - **Relay:** Pakete pro Datagramm von 12 auf 10 Fahrer. Dazu Selbsttest und die Hilfsskripte des
    privaten Repos (Gesten-Test, Lasttest).
  - **Release:** Der Sprung sperrt alle Fassungen vor 1.1 aus. Deshalb kommt er mit einem neuen Release
    (1.1). Wann der Server umgestellt wird, entscheidet der User.
  - **Umgesetzt (38.13):** Wire-Version 6. `Hello` und jede `Rider`-Zeile tragen die acht Bytes,
    `WLGear::ClampLook` begrenzt sie beim Entpacken, `AWLBike::NetState` sendet nur IDs 0–5, der Relay
    begrenzt ebenfalls auf 5 und packt 10 Fahrer je Datagramm. Geprüft von `Wattlands.Net.Codec`, dem
    Selbsttest des Relays und dessen Lasttest (privates Repo); Feld und Rechnung in der privaten Planung.

## 4. Messen

**Protokoll (jede Karte, die Knochen, Abschnitte oder Teile hinzufügt):**

1. Am Netz, Energiesparmodus aus. `pmset -g` und `pmset -g batt` kommen ins Log.
2. **Szenario A „Feld“:** Karte City, 1280×720, Detailgrad 2, `-wlriders=200 -wlwatts=250 -wlshot=20`.
3. **Szenario B „Pulk“:** `-wlrace -wlracebots=20`; Detailgrad 3, 1600×900. Das ist die GPU-gebundene
   Lage. Der Rennstart löscht alle Bots einschließlich der 9 Schrittmacher (38.14-Review: `StartRace`
   ruft `ClearBots`), gemessen werden also 20 Renn-Bots plus der Spieler. Die frühere Zeile „plus die
   9 Schrittmacher“ war nie erfüllt; Baseline und Vergleichsmessungen sind beide 21 Fahrer, der
   Vergleich bleibt gültig.
4. Je 3 Läufe; verglichen werden Mediane.
5. **Im Log:**
   - Game, Render, RHI und GPU in ms.
   - **neu:** Pose-Zeit aller Fahrer (`pose X ms` in der `WL perf`-Zeile), p99 und Maximum der
     Bildzeit, Ruckler (> 2× Median), LOD-Wechsel je Sekunde.
   - `LogRiderDrawStats` zählt künftig nur gezeigte Abschnitte gerenderter Fahrer, dazu Rad-Abschnitte
     und Namensschilder.
6. **Ein Insights-Trace** (`-trace=cpu,frame`) von Szenario A vor 38.1 zeigt, was die 22 ms wirklich
   sind.

**Grenzen:**

| Wann | Grenze |
|---|---|
| 38.1 | Pose-Zeit bei 210 Fahrern ≤ 1,0 ms; Game-Thread ≤ Basiswert − (Pose vorher − Pose nachher) + 5 %; Standardszene mit 10 Fahrern ≤ Basiswert + 0,3 ms |
| Rig-Karte | Pose-Zeit ≤ 1,5 ms mit ~70 Knochen |
| jede weitere Karte | Game-Thread Szenario A ≤ Wert nach 38.1 + 5 % |
| Bots nahe der Kamera (Kopf-Karte) | Szenario B: GPU ≤ Basiswert + 1,5 ms, p99 ≤ 1,5 × Median, kein Bild > 50 ms nach 3 s |
| Abschluss | im gepackten Spiel: Szenario A ≤ Wert nach 38.1 + 5 %; normale Fahrt auf Detailgrad 3 ohne „WL budget missed“ |
| Dreiecke je Figur | low 2–6 k, mid 8–20 k, high 80–150 k, jeweils für die **größte sichtbare Kombination**; `rider_lods_check.py` |
| Paket | höchstens +60 MB |

**38.15 (Abschluss, gemessen im Paket):** `Dist/Mac/Wattlands.app` vom 4.11.2026, je drei Läufe,
Mediane. Szenario A: Game 12,9 ms (Grenze 21,6 ms = 20,6 ms nach 38.1 + 5 %), Pose 0,64 ms, GPU 12,0 ms,
68,4 fps, p99 21,2 ms, höchstes Bild 23,9 ms, keine Hänger. Normale Fahrt auf Detailgrad 3 (1280×720, zehn
Fahrer): 66,6 fps, Game 1,9 ms, GPU 14,3 ms, ohne „WL budget missed“. Der Game-Thread liegt unter dem
Editor-Wert von 38.1, weil im Paket der Editor fehlt; die Grenze ist trotzdem mit Abstand erfüllt. Rohlogs
`Saved/Perf/packaged-city-field-38.15*.out` und `Saved/Perf/packaged-city-free-38.15*.out`.

**Fernziel:** Zeigt der Trace teure Nebenkosten, sind sie eigene kleine Aufgaben:
- versteckte Primitive zerstören statt verstecken;
- Namensschild-Größe nur bei Änderung setzen.

## 5. Werkzeuge für die Abnahme

**Entwickler-Flags** (nie `-wlrider=`, das ist der Online-Name):

| Flag | Wirkung |
|---|---|
| `-wlpose=N` | Handposition erzwingen (1 Bremsgriffe bzw. Basislenker, 2 Oberlenker bzw. Aero, 3 Unterlenker; auf dem Zeitfahrrad wird 3 auf Aero geklemmt, weil es nur zwei Haltungen gibt; auf Flachlenkern bleibt es bei der Standardhaltung) |
| `-wlgesture=1..7` | Aktion dauerhaft, auch für Bots mit `-wlbotgesture` |
| `-wlactiont=<s>` | Aktion an dieser Stelle der Zeitleiste anhalten |
| `-wlbody=male\|female` | Figur (auch `0`/`1`) |
| `-wlhair=0\|1` | Frisur: kurzer Schnitt oder Zopf |
| `-wllook=<seed>` | Aussehen aus diesem Seed, wie es ein Bot mit dem Namen trägt |
| `-wlposedump` | Komponentenraum-Positionen von Becken, Kopf, Händen, Füßen ins Log, zum Vergleich vor/nach einem Umbau |

**Automation-Tests** (laufen mit `-nullrhi` auf den echten Assets):

| Test | Prüft |
|---|---|
| `Wattlands.Pose.Solve` | Strichmännchen mit zufällig gedrehten Referenzknochen. Füße auf den Pedalen, Hände am Ziel, keine NaN, Referenz-Skalierung = 1 |
| `Wattlands.Pose.Idempotent` | zweimal Solve gibt dasselbe |
| `Wattlands.Pose.Fit` | jede Figur × 7 Räder × jede Haltung: Kniebeugung unten 33–43°, `ik_sit` ≤ 1 cm über dem Sattelpunkt, kein Sattel im Körper, `ik_grip` ≤ 1 cm vom Griff auch bei ±8° Lenkung, Rumpf ±5° zur Tabelle, Unterarm ≤ 1 cm über der Aero-Auflage (kürzerer Arm darf entsprechend tiefer greifen, siehe Review-Protokoll im privaten Repo) |
| `Wattlands.Pose.Continuity` | Solve mit 60 Hz durch jeden Haltungswechsel, jede Aktion, Stopp/Losfahren: kein Effektor springt > 3 cm, kein Finger > 15° je Bild; beim Trinken (97.2) zusätzlich Flasche an der Handfläche, Kinn/Brust/Oberschenkel frei, Deckel an den Lippen, Lippen ≥ 5 cm über dem Lenker, Vorbeuge ≤ 35° (Hollandrad 66°), für Mann und Frau |
| `Wattlands.Pose.Schedule` | Zufallsplan des Griffwechsels |
| `Wattlands.Pose.ActivitySchedule` | Zufallsplan für Trinken und Ausschütteln: Dauer 6,5–9 s (97.2) bzw. 3–4 s pro Arm (beide Arme nacheinander mit Umgreifen 6,3–8,3 s), Pause bei nicht erlaubter Fahrt |
| `Wattlands.Pose.DrinkPath` | Trinken ohne Rig (97.2): Flasche kippt über oben (Seitenanteil ≤ 0,35, Deckel zur Hälfte oben), Finger um die Flasche, Schluck hebt den Boden, Handfläche rechts der Flasche, Kopf ≥ 12° zurück, Finger schließen beim Zugreifen; Rollen senkt die rechte Schulter |
| `Wattlands.Rider.Look` | Bot-Seeds; Zubehör je Rad (Zeitfahrhelm nur auf dem Zeitfahrrad) auf allen drei Stufen; die Knochennamen sind der Vertrag für weitere Figuren |

**Kopien vom Ist-Stand:**

- Screenshots (Kontaktbogen, Vorschauen, Befehle) liegen unter `Saved/RiderBaseline/`, nicht in git.
- Vor der ersten Asset-Karte werden `Content/Rider` und die GLBs nach `Saved/RiderBaseline/` gesichert.
  Beide Ordner sind nicht in git.

## 6. Stufen

Jede Karte hat **Test**- und **Zeigen**-Zeile. README, Hilfetexte (`WLSettings` mit englischer
Übersetzung) und CREDITS werden in der Karte nachgezogen, die sie ändert.

| Karte | Inhalt | Abnahme | Zeigen |
|---|---|---|---|
| 38.1 | Pose-Kern (3.4): Basismessung und Insights-Trace vorab; `WLPose::Solve`, ein Schreibvorgang, `PoseNow`, Tick-Reihenfolge, unsichtbare Fahrer überspringen; `-wlposedump`; Ist-Bilder sichern | Posedump vor/nach ≤ 2 mm auf 5 Flag-Sätzen; Grenzen 38.1 (4) | — |
| 38.2 | Online-Fahrer: gemeinsame `TickPosture` (Kurvenlage, Stehen, Tuck, Gesten-Zeitgeber), W/kg-Schwellen | Zwei Instanzen: der ferne Fahrer winkt und kippt in Kurven | — |
| 38.3 | Rig v2 (Blender): Gelenkpunkte über Indizes, Hüft- und Handgelenk korrigiert, Beinlänge auf 38°, neue Knochen (Gewichte nur für Schlüsselbein, Hals, Unterarm-Drehung, Finger und Helm/Brille an `acc_*`), ein Slot-Satz, hohe Stufe ~106 k, `rider_male_<stufe>`, Import-Schleife löscht und importiert neu, `build_all.sh` baut die Figur, Manny und `rider.glb` raus (Code, Config, CREDITS, README) | alte Pose läuft auf dem neuen Mesh; `rider_lods_check.py` (Knochen, Slots, Budgets); Leistungsgrenze Rig | Renderbogen: neuer Fahrer, Hände an einem Lenkerstück |
| 38.4 | Sitz und Beine je Rad: `bike_contacts.py` mit Header und Selbsttest, Pedale, Fuß neben der Kurbel, `ik_sit`, Rumpf je Rad, Garage-Pose | `Wattlands.Pose.Fit` (Sitz, Knie, Rumpf) für 7 Räder | Renderbogen der 7 Räder |
| 38.5 | Hände: Bremshebel an den Lenkern, Griffrahmen, Fingerhaltungen, Lenkung | `Wattlands.Pose.Fit` (Griffe ±8° Lenkung) | Nahaufnahmen |
| 38.6 | Oberlenker, Unterlenker, Aero, Basislenker; Zufalls-Griffwechsel; Taste L und Chip „Griff“; `-wlpose` | `Wattlands.Pose.Fit` (Aero-Auflage), `.Continuity`, `.Schedule` | Seitenbilder je Haltung |
| 38.7 | Zeitfahrhelm (Blender) und Zubehör-Schalter (`acc_*`) je Rad | `Wattlands.Rider.Look` | Bild Zeitfahrrad in Aero |
| 38.8 | Fuß absetzen und Losfahren; Rennstart mit Fuß am Boden | `.Continuity` (Stopp/Losfahren) | 10-s-Clip |
| 38.9 | Aktionstabelle, Gesten 1–5, Siegerpose (auch Bots beim Sieg); Tasten V, Chip, Übersetzungen | `Wattlands.Pose.Actions`, `.Continuity` | Clip mit allen Gesten |
| 38.10 | Trinken und Ausschütteln, Flaschenhalter an allen Rädern, Flasche am Fahrer, Zufallsplan | `.Schedule`, `.Continuity`; Leistungsgrenze | Clip |
| 38.11 | Bots verschieden ohne neue Assets: Seeds, Mitfahrer-Seeds, Hautton, Ausrüstungsfarben, Größe, Haltungs-Streuung | `Wattlands.Rider.Look` (Seeds), Gruppenbild ohne Klone | Gruppenbild ohne Klone |
| 38.12 | Fahrerin (Blender): Körper, Trikotschnitt (Brust geglättet, Reißverschluss), Zopf mit Schwung, Druckhöhe je Figur; Garage-Zeilen Figur, Hautton, Frisur, Haarfarbe, Brille | `rider_lods_check.py` beide Figuren; `.Fit` für beide | Renderbogen und Spielbilder |
| 38.13 | Protokoll 5 mit Aussehen und Gesten-IDs; Relay, Lasttest, Demo; Release 1.1 | `WLNetTest`, Relay-Selbsttest | — |
| 38.14 | Kopf: Straßenhelm-Sitz, Brille, Gesichtsmasken, Augen, Mund; Bots nahe der Kamera mittlere Stufe | `rider_lods_check.py`; Szenario B | Nahaufnahmen, Garage von vorn |
| 38.15 | Abschluss: Messung im Paket, README | `check.sh` | — |

**Optional später:** kräftige Statur, Bart, Griff zum Unterrohr-Schalthebel am Stahlrad.

## 7. Offene Fragen

1. Wie oft sollen Bots automatisch trinken und ausschütteln, ohne dass es unruhig wirkt? Start mit
   4–8 bzw. 5–10 min je Fahrer, nach dem Gruppenbild nachjustieren.
2. Soll ein Online-Fahrer, der während der Sitzung in der Garage sein Aussehen ändert, sofort bei den
   anderen umspringen? Heute wird das Aussehen einmal beim Verbinden gesendet; Vorschlag: so lassen.
3. Wann wird der Server auf Protokoll 5 umgestellt? Das entscheidet der User mit dem Release 1.1.
