# Wattlands — technische Referenz

Die ausführliche Beschreibung des Projekts: jede Welt, jedes Menü, die Startoptionen (`-wl…`), Messungen,
die Bau-Pipeline und der Aufbau des Codes. Der Einstieg steht in der [README_de.md](../README_de.md)
(English: [README.md](../README.md)); Pfade in diesem Dokument sind relativ zum Projektordner.

## Voraussetzungen

- Unreal Engine 5.8 über den Epic Games Launcher, installiert unter `/Users/Shared/Epic Games/UE_5.8`
  (anderer Pfad: Umgebungsvariable `UE_ROOT` setzen)
- Xcode mit Metal Toolchain, ohne sie startet das Spiel nicht:
  `xcodebuild -downloadComponent MetalToolchain`
- Für den Trainer: Python 3 (bei macOS dabei)
- Für `build_all.sh` (Musik-Import) und das Demo-Video: ffmpeg (`brew install ffmpeg`)

## Projekt starten

### 1. Einmalig: alles bauen

Modelle, Texturen, Materialien und Maps sind nicht im Git. Ein Skript lädt sie herunter und erzeugt sie,
inklusive C++-Build:

```sh
./Scripts/build_all.sh          # Downloads (~600 MB), C++, Asset-Import, Materialien, Maps
```

Der erste Lauf dauert lange, weil die Bäume Millionen Polygone haben und zu Nanite-Meshes werden.

Ein Paket lädt der Bau nicht immer selbst: die Grundkörper für Fahrer und Zuschauer („Human Base Meshes“ von
Blender Studio, CC0). Der Blender-Server lehnt Skript-Downloads manchmal mit „HTTP 403“ ab; dann baut
`build_all.sh` ohne Fahrer und Zuschauerfiguren weiter (die Sella-Pässe bleiben ohne Leute, die Fahrer-Tests
in `check.sh` schlagen fehl) und nennt die Schritte. Von Hand: im Browser
<https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip> laden,
`human_base_meshes_bundle.blend` aus dem Zip nach `RawAssets/HumanBaseMeshes/` legen und `build_all.sh` noch einmal
starten. Wer schon einen gebauten Checkout hat, kopiert die Datei von dort.

Nach Änderungen nur am C++-Code reicht der Build:

```sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" \
  WattlandsEditor Mac Development -project="$PWD/Wattlands.uproject"
```

Dabei muss der Editor geschlossen sein.

### 2. Editor öffnen

`Wattlands.uproject` im Finder doppelklicken, oder im Epic Games Launcher unter Bibliothek → Meine Projekte.
Per Terminal:

```sh
open -a "/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app" --args "$PWD/Wattlands.uproject"
```

Der Editor lädt die Dschungel-Strecke. Der erste Start dauert einige Minuten, weil Shader kompiliert werden.

Der Editor startet einen MCP-Server auf `http://127.0.0.1:8000/mcp`, über den Claude Code den laufenden Editor steuern kann
(Plugins `ModelContextProtocol` und die Toolsets Editor, Live Coding, Automation Test, Config Settings). `.mcp.json` verbindet
Claude Code damit. Den Autostart setzt einmalig `Saved/Config/MacEditor/EditorPerProjectUserSettings.ini`:

```ini
[/Script/ModelContextProtocolEngine.ModelContextProtocolSettings]
bAutoStartServer=True
```

Solange der Editor läuft, kann `Build.sh` das Spielmodul nicht ersetzen (es entsteht `libUnrealEditor-Wattlands-0001.dylib`).
Für die headless Skripte unten den Editor vorher schließen.

### 3. Losfahren

Im Editor auf **Play** klicken. Für ein eigenes, größeres Fenster im Menü neben Play die Option „Neues Editor-Fenster“ wählen.

Zuerst erscheint das Hauptmenü auf der Startkarte `Menu`: beleuchtete Fläche, Himmel und der eigene Fahrer rechts, keine
Straße und keine Bots. „Jetzt fahren“ lädt die gewählte Welt; auch Rennen, Gruppenfahrt, Workout und FTP-Test laden sie
erst und starten dann darin. Hoch/runter wählt eine Zeile, links/rechts ändert den Wert,
Enter löst aus. Die Zeilen stehen in drei Abschnitten mit orange beschrifteter Kopfzeile (Fahren, Sammlung, System):
Jetzt fahren, Welt & Strecke, Workout, Rennen, Gruppenfahrt; Garage (Shop für Rahmen, Laufräder, Trikots, Helme,
Brillen und Schuhe, zeigt die Watt-Punkte), Fahrten, Profil; Geräte und Beenden. Kopfzeilen selbst sind keine
Zeilen: hoch/runter und Klicks überspringen sie. Die drei Unterseiten Welt & Strecke, Workout (Bibliothek aus
`Workouts/`, Trainingsplan) und Profil (Gewicht, FTP, maximaler Puls, FTP-Test als Rampentest oder 20-min-Test) öffnen mit Enter,
Esc oder M führt eine Ebene zurück. Die Weltenseite (90.1) zeigt die markierte Welt auf einer Bühne: ihr Foto
(`/Game/WorldShots`, auf 760 × 330 zugeschnitten) mit Sperrlevel, Nummer („4 / 11“), Name, Fortschritt und dem, was Enter
tut; darunter ein Streifen mit fünf Vorschaubildern, der um die Auswahl mitläuft, so passt jede Zahl von Welten;
liegen weitere Welten jenseits des Streifens, steht an dessen Rand ein dunkler Pfeil („‹“ bzw. „›“), damit die Seite
nicht wie eine Liste aus fünf Welten aussieht.
Links/rechts (auch Steuerkreuz und Mausrad) blättert (am Ende geht es von vorn los), ein Klick auf ein Vorschaubild wählt, Enter oder ein Klick auf die
Bühne lädt die Welt und öffnet ihre Routen. Gesperrte Welten lassen sich ansehen (abgedunkelt, „Gesperrt bis Level 18“),
Enter meldet dann nur das nötige Level. Andere Welten zeigen die gefahrenen Routen („0 Routen gefahren“), die geladene
Welt den Routen-Fortschritt („geladen · 0/18 Routen“). Die Routenseite listet die Routen der geladenen Welt mit Distanz,
Höhenmetern und Zubringer, `aktiv` an der laufenden Route und `✓` an gefahrenen; Enter startet sie, der Akzent der Welt
(`FWLWorld::Accent` in `WLWorlds.h`) tönt die Auswahl. Die Karte daneben zeichnet die markierte Route, so zeigt
jede Zeile ihre Form (Runde, Schleife, Punkt-zu-Punkt). Die beiden festen Strecken (Stelvio, Sella Ronda)
bieten dazu Startpunkte an: links/rechts auf einer Route schaltet sie durch (`WLStartPoints` in `WLWorlds.h`),
die Leiste darunter nennt den gewählten („Start: Passo Pordoi“), und Runde, Rundenzeit und Abzeichen beginnen an
diesem Ort (`WLLapPositionFromStart` in `WLRoadNetwork.h`). Ein Rennen und eine Gruppenfahrt starten immer am Starttor,
und eine Bestzeit ab einem anderen Startpunkt steht als eigene Zeit da. Beim Weltwechsel deckt ein Ladebildschirm das eingefrorene
Bild: Marke, Weltname, kurze Akzentlinie, darunter Route mit Distanz und Höhenmetern. Workout listet „Freie Fahrt“, jede `.zwo` aus `Workouts/`
mit Dauer und mittlerem FTP-Anteil und darunter die nächste Trainingsplan-Einheit; die Hilfezeile erklärt die markierte
Zeile (Beschreibung und Blöcke wie `10:00 Z2 · 3× 10:00 Z4`), Enter startet sie. In der Garage steht die Liste links,
rechts dreht sich der Fahrer mit der ausgerüsteten Ausrüstung langsam als Vorschau; die Karte weicht dabei.
Auf den übrigen Seiten bleibt die rechte Spalte leer — die Karte gehört zur Routenseite, zur Zusammenfassung
nach der Fahrt und zum Pausenmenü; die Weltenseite hat ihre Bühne statt der Karte.
Mit Entwickler-Optionen (`-wlshot=`, `-wlstartkm=`, `-wlworkout=`, `-wlftptest=`) startet die Fahrt direkt.

Jeder Weltwechsel (Welt-Zeile, „Weiter“ in der Zusammenfassung, F1–F9) zeigt einen Ladebildschirm: Der Name der
Zielwelt und „Lädt …“ decken das alte Bild ab. In der neuen Welt stehen für zwei Sekunden Weltname, Route, Länge und
Höhenmeter da, bei Routen mit Zubringer auch dessen Länge. Auf der Startkarte gibt es keinen Ladebildschirm, das Menü
steht sofort da. Der Wechsel selbst passiert einen Frame später, damit das Overlay vor dem
blockierenden Laden noch gezeichnet wird.

Das Zahnrad rechts in der Kopfzeile (oder O) öffnet die Einstellungen von jeder Menüseite aus; auf der
Einstellungsseite schließt es sie wieder, genau wie „Zurück“, Esc oder M. Oben stehen fünf Reiter — Profil, Garage,
Trainer, Anzeige, Welt & Grafik —, die man anklickt, mit Tab und Shift+Tab oder mit den Schultertasten durchschaltet.
Profil: Gewicht, FTP, maximaler Puls und FTP-Test. Garage: der ganze Katalog neben dem drehenden Fahrer. Trainer: Gerätestatus
(Enter öffnet die Gerätewahl), Trainer-Schwierigkeit. Anzeige: HUD › öffnet die eigene HUD-Seite (Fahrmodus,
Hauptschalter, je Anzeige eine Zeile zum An- und Ausschalten, Zurücksetzen auf den Standard des Modus, dazu der
HUD-Stil), Einheiten (km oder Meilen), Sprache (Deutsch oder English), Auflösung (vier Voreinstellungen),
Renderauflösung (100, 85, 67 oder 50 % des Fensters), Bildrate (Unbegrenzt, 30, 60, 120), Ton (An oder Aus),
Musik und Effekte (je 0–100 %). Welt & Grafik: Detailgrad, Tageszeit (Echtzeit, Morgen, Mittag, Abend, Nacht),
Wetter (Sonne, Bewölkt, Regen, Nebel), Jahreszeit (Automatisch, Sommer, Herbst, Winter) und Lebendigkeit (Wenig,
Normal, Viel).
Enter auf „Grafik“ wählt den Detailgrad per Hardware-Test. Gewicht, FTP, HUD, HUD-Stil, Einheiten, Sprache, Ton, Musik, Effekte,
Tageszeit, Wetter, Jahreszeit, Lebendigkeit und Bildrate speichert das Fahrerprofil (GameUserSettings.ini), die
Auflösung und die Renderauflösung schreibt die Engine in dieselbe Datei. Die Renderauflösung bleibt beim Wechsel des
Detailgrads erhalten (der Hardware-Test misst sie neu); die 3D-Welt wird hochskaliert (TSR), HUD und Menüs bleiben
scharf. Englisch übersetzt nur die Oberfläche; Routen-, Workout- und Ausrüstungsnamen bleiben deutsch.
Die HUD-Seite (Einstellungen → Anzeige) zeigt je Modus, welche Elemente eingeschaltet sind.

Die Lebendigkeit (`WLLife.h`) ist ein Faktor beim Weltaufbau — Wenig 0,5, Normal 1, Viel 1,6: Bäume, Felsen und
Bewuchs stehen entsprechend dichter (Gebäude behalten ihren Abstand), Zuschauergruppen und Passanten werden größer,
dazu mehr Vogelschwärme und Tiere, zwei bis sechs Fahrzeuge je Fahrtrichtung im Querverkehr und mehr Parkplätze belegt. Normal
lässt jede Welt genau wie vorher; ein Wechsel im Menü baut die Strecke neu auf.

Die Tageszeit dreht Sonne, Himmelslicht und Dunst; morgens und abends färbt sich das Licht warm, nachts stehen Mond
statt Sonne, dichterer Dunst und schwaches Himmelslicht. Fenster leuchten dann warm, Straßenlaternen glühen über eine
gemeinsame Nachtstufe (`MPC_Night` im Material). „Echtzeit“ startet um 8 Uhr und braucht 24 Minuten je Tag (eine
Stunde je Minute); für Screenshots setzt `-wlhour=22` eine feste Stunde.

Das Wetter legt Wolken, Sonne, Dunst und Nässe fest: „Sonne“ blendet die Wolkendecke aus, „Bewölkt“ dämpft die
Sonne und hebt das Himmelslicht, „Regen“ macht die Fahrbahn über eine gemeinsame Nässe (`MPC_Weather` im Material)
dunkler und glatter, sodass sich Licht auf ihr spiegelt, und stellt Regentropfen in einem Kasten um den Fahrer;
„Nebel“ lässt die Wolkendecke weg und zieht dichten, grauen Dunst auf. Das Wetter läuft nach der Tageszeit und
senkt deren Lichtwerte nur weiter ab. Für Screenshots erzwingt `-wlweather=2` einen Modus.

Die Jahreszeit färbt über eine eigene Parametersammlung (`MPC_Season`) das Laub herbstlich und legt im Winter
Schnee über den Boden, überall bis ins Tal, während die Blätter unter dem Schnee nur grau werden; ohne Winter
bleibt der Schnee in den Alpen auf den Gipfeln über der Schneegrenze. „Automatisch“ wählt je Welt: Stadt und Alpen im Herbst, Dschungel, Küste und Wüste sommerlich; Neon und Spielbrett bleiben laubfrei.
Bäume und Felsen hängen am glTF-Material und bleiben grün. Für Screenshots erzwingt `-wlseason=3` einen Modus.

Kleine Details entstehen wie der Regen aus Instanzen mit gefärbten Varianten des Regenmaterials
(`MI_Particle_*`): auf Schotter wirbelt hinter dem Rad Staub auf, im Dschungel schwirren Insekten um den Fahrer,
und bei Nässe spritzt Wasser hinter dem Rad hoch. Was vom Himmel fällt, folgt der Welt: in der Eiswelt fällt
zügig Schnee, in Neon sinken langsam leuchtende Sterne; alle übrigen Welten bleiben ohne fallende Partikel
(`WLParticles::FallForMap`). Im
Dschungel taumelten bis 82.4 Laubblätter (eigenes, prozedural gezeichnetes Blattmodell aus
`make_jungle_models.py`); im Video lasen sie sich wie Dreck im Bild, dort schwirren jetzt nur noch die
Insekten.
Nur der Spieler wirft Partikel, die Bots bleiben schlicht.

Drei Welten haben einen weichen Abschnitt kurz nach dem Start: In der Wüste liegt Sand auf der Straße, auf dem Eis
Schnee und in den Dörfern Wiese (Anteile der Runde in `WLSoftGround.h`). Der Belag rollt schwerer (Rollwiderstand
Sand 0,02, Schnee 0,01, Wiese 0,014), Sand und Schnee klingen dumpfer, und Sand wie Wiese werfen Staub. Jeder Fahrer legt dort
Reifenspuren: alle 2 m ein Stück in Fahrtrichtung, 40 Stück im Kreis, die nach 6 s verblassen (`WLTracks.h`).
Ein Stück ist so breit wie ein Rennradreifen (4 cm, `WLTracks::WidthM`), damit die Spur als Reifenlinie und nicht
als Fahrspur zu lesen ist.
Asphalt und Kopfsteinpflaster bleiben sauber, die Schotter- und Erdwege des Netzes tragen Spuren wie Sand, und die
Spuren sind ein einziges Instanzennetz je Fahrer (`M_Track`), ein Draw Call für alle Stücke. Auch Bots legen Spuren,
aber nur innerhalb von 120 m um den Spieler; weiter weg wäre kein Stück davon zu sehen.

Im Eis folgt auf den Schnee eine blanke Eisdecke (2,5 bis 5,5 % der Runde): blaugrau, glänzend, mit Rissen als
dünne dunkle Splitter auf dem Belag, und wie Sand und Schnee nimmt sie Reifenspuren an. Der Grip hängt am Belag
(`WLPhysics::Grip`: Asphalt 1, Kopfsteinpflaster 0,9, Schotter 0,8, Wiese 0,7, Schnee 0,6, Sand 0,55, Eis 0,25):
Vor Kurven bremst das Rad auf Eis auf die halbe Geschwindigkeit des Asphalts ab und legt sich dort nur noch flach
in die Kurve. Am Ufer des zugefrorenen Sees liegen flache Eisschollen, über dem Eisabschnitt stehen steile
Gletscherzungen (`build_maps.py`, Ebenen mit eigenem Material).

Die Fahrt klingt: die Fahrgeräusche entstehen im Spiel selbst, ohne Audiodateien. Fahrtwind wird mit dem Tempo
lauter, die Reifen klingen je Belag verschieden (Asphalt leise, Kopfsteinpflaster dumpf, Schotter hell, Sand und
Schnee gedämpft, Eis hell und fein, Wiese mittel), die Kette
klackert im Tritt der Kurbel, und die Umgebung legt ein Bett darunter — Verkehr und gelegentlich Publikum in der
Stadt, Vogelrufe im Dschungel, sonst nur leiser Wind. Dazu läuft im Menü wie auf der Fahrt die Wattlands-Musik als Schleife (56.3, 3:19): Quelle
`Assets/Music/Wattlands_intro.m4a` (im Git), `Scripts/import_music.py` wandelt sie mit ffmpeg nach
`RawAssets/Music` (WAV) und importiert sie als SoundWave `/Game/Music/wattlands_intro` mit Schleife; `build_all.sh`
ruft den Import auf. Ohne das Asset bleibt es still (Logzeile `WL music: … missing`). Das Demo-Video trägt
dieselbe Musik, auf seine Länge geschleift, mit 1 s Einblenden und 3 s Ausblenden.
„Ton: Aus“ schaltet alles stumm, „Musik“ und „Effekte“ regeln die beiden Kanäle getrennt von 0 bis 100 %.

M öffnet während der Fahrt das Pausenmenü (Welt steht, Karte daneben): Weiterfahren, Route, Grafik,
Trainer-Schwierigkeit, Zonen (Zeit je Leistungszone seit dem Start), Fahrt beenden und Beenden. M schließt es wieder.
„Fahrt beenden“ zeigt die Zusammenfassung der Fahrt: oben Strecke (km und Höhenmeter), Zeit und Leistung (Schnitt
und W/kg) als drei Karten, darunter die Leistungskurve (beste 5 s, 1 min, 5 min, 20 min), Zeit je Leistungs- und
Pulszone, die besten Sessionzeiten an Sprint, Berg und Runde sowie die gesammelte Erfahrung. Enter auf „Weiter“
lädt die Welt neu und zeigt das Hauptmenü.
Die Tasten 1–8 wechseln die Kameraansicht (hinten, nah, Kopf, Seite, von vorn, Vogel, Drohne, dynamisch), Taste 9
schaltet die automatische Kamera ein, die im Minutentakt durch alle Ansichten läuft. Die dynamische Kamera (85.1,
`WLCameraDirector.h`) ist ein kleiner Regisseur, der in fester Folge durch sechs Einstellungen geht, jede 12–22 s:
Gleiter (umkreist den Fahrer langsam auf überlagerten Sinuswellen), Streckenrand, tief seitlich, Front-Zug (der
Fahrer fährt in die Kamera), Streckenrand, Kran (steigt hinter dem Fahrer auf) und Heli. Die Streckenrandkamera
steht 35 m voraus 7 m neben der Route auf der tieferen Seite, 2 m über Straße oder Gelände, schwenkt mit und zoomt
wie ein Teleobjektiv; sie endet, wenn der Fahrer 12 m vorbei ist, und fällt aus, wenn die Route voraus kürzer als
50 m ist (Ende eines Seitenwegs). Zwischen den mitfahrenden Einstellungen blendet sie 6 s weich über, in die und aus
der Streckenrandkamera schneidet sie hart; jeder Schnitt schreibt `WL camera: dynamic shot <n>` ins Log. Armlänge,
Versatz, Drehung und Sichtfeld fahren in etwa einer Sekunde weich zum Ziel. In der Kopfansicht wird der eigene
Körper ausgeblendet. Keine Ansicht prüft die Sicht auf Hindernisse: Bäume, Mauern, Galerie und Leitplanken
haben keinen Kollisionskörper, und nah genug für den Federarm liegt nur der Boden unter dem Fahrrad. Das
Gelände des Korridors liegt nominell 15 cm unter dem Asphalt, das Gitter der Landschaft (2-m-Samples, 4-m-
Quadrate) hebt es stellenweise darüber; die Kamera-Sonde (12 cm Radius) begann darin und riss Vogel und
Drohne auf dem betroffenen Abschnitt (bis 160 m) auf den Fahrer zurück (Karte 54.15).

P öffnet den Fotomodus: Die Welt steht, das HUD verschwindet, die Kamera fliegt frei (Maus blickt, WASD bewegt,
Q/E hebt und senkt, Shift dreifach schnell) und die Tiefenschärfe liegt auf dem Fahrer (Blende 0,8), sodass Umgebung
und Hintergrund weich werden. Enter speichert das Bild ohne HUD in `Saved/Screenshots/MacEditor/`, P oder Esc führt
zurück in die Fahrt. Die Bewegungsunschärfe ist dabei aus, sonst bliebe das letzte Bild verwischt.

R, G, B und V lösen für drei Sekunden eine Geste aus: Daumen hoch (Faust neben dem Kopf, Daumen nach oben),
Winken (Hand über dem Kopf, schwingt), Ellbogen (Ellbogen nach außen) und Siegerpose (Oberkörper aufrecht,
beide Arme im V). Die Hand zeigt dabei die passende Fingerstellung (ausgestreckter Daumen, gestreckter
Zeigefinger oder offene Hand); „Zeigen“ (Zeigefinger nach vorn) sitzt nur im Gesten-Aufklapper der Leiste. Der rechte Arm
löst sich dafür vom Lenker und gleitet weich zurück (die Siegerpose nimmt beide Arme). Im Rennen nimmt der Führende in den letzten 25 Metern
und der Sieger an der Linie von selbst die Siegerpose ein (online der Sieger, den der Relay meldet); sie
hält kurz, damit die Ergebnisliste sie nicht überdeckt.

T nimmt die Flasche aus dem Halter am Unterrohr: Der Oberkörper neigt sich zum Griff, die rechte Hand löst
sich vom Lenker, holt die Flasche, führt sie aufrecht zum Mund, kippt sie dort mit zwei bis drei Schlucken
und setzt sie zurück. X schüttelt einen Arm aus, erst den rechten, manchmal danach den linken; beide laufen
fünf bis acht beziehungsweise drei bis vier Sekunden. Von selbst trinkt der Fahrer alle vier bis acht
Minuten, schüttelt alle fünf bis zehn Minuten aus; beides nur im Sitzen, ohne Sprint, Aero oder Tuck, ab
15 km/h und nicht auf dem letzten Kilometer eines Rennens. Jedes Rad trägt einen Flaschenhalter.

Den Griff wechselt der Fahrer sitzend von selbst: bergauf über 5 % bei mäßiger Last an den Oberlenker, im
harten Antritt (ab 1,3 × FTP) und auf schnellen Abfahrten in den Unterlenker, im Sprint im Stehen; auf dem
Zeitfahrrad über 25 km/h und flacher als 4 % in den Auflieger, sonst an den Basislenker. Stadt-, Trekking- und BMX-Räder
bleiben am geraden Griff. Alle drei bis zehn Minuten ändert sich seine Gewohnheit, damit auch ruhige
Fahrten beide Haltungen zeigen. L wechselt den Griff von Hand und hält die Wahl drei Minuten gegen die
Automatik; die Plakette „Griff“ im HUD zeigt die aktuelle Haltung.

#### Tastaturbelegung

| Taste | Funktion |
|---|---|
| Pfeil hoch / runter | Leistung (Watt) erhöhen / senken; im Workout mit Trainer stattdessen die Basis (FTP) um ±1 % (bis ±10 %) |
| N | Im Workout: den laufenden Abschnitt überspringen (springt an den Anfang des nächsten); auf dem letzten Abschnitt tut N nichts |
| Pfeil links / rechts | Spur wechseln (weich, das Rad dreht in die neue Richtung, bis 1 m vor den Straßenrand); vor einer Abzweigung: Pfeil zur Abzweigung nimmt sie, der andere bleibt auf der Route. Mit „Lenken: Selbst“ drehen sie den Lenker (siehe unten) |
| Bild auf / Bild ab | Virtueller Gang (1–12) am Trainer (virtuelles Schalten): höher = schwerer |
| Shift (halten) | Bremsen: 5 m/s², auch bergab |
| E | Beim Workout: ERG (Trainer hält die Zielwatt) oder SIM (Steigung und Gang) |
| Leertaste | Aufgesammeltes Power-up aktivieren |
| 1 – 7 | Kameraansicht: hinten, nah, Kopf, Seite, von vorn, Vogel, Drohne (weicher Übergang) |
| 8 | Automatische Kamera: der nächste Wechsel kommt nach einer Minute, danach jede Minute die nächste Ansicht |
| F1–F9 | Dschungel / Großstadt / Alpen / Küste / Wüste / Eis / Neon / Spielbrett / Dörfer laden, sobald das Level sie freigibt (auf dem Mac mit Fn) |
| M | Pausenmenü öffnen / schließen (Route, Grafik, Trainer-Schwierigkeit, Fahrt beenden) |
| O | Einstellungen öffnen / schließen (im Menü; dasselbe wie ein Klick auf das Zahnrad) |
| P | Fotomodus: Welt steht, HUD aus; Maus blickt, WASD fliegt, Q/E hebt und senkt, Shift dreifach schnell, Enter speichert ein Bild (ohne HUD), P oder Esc zurück |
| R / G / B / V | Geste für drei Sekunden: Daumen hoch, Winken, Ellbogen, Siegerpose („Zeigen“ im Aufklapper der Leiste) |
| T / X | Trinken (Flasche aus dem Halter, zum Mund) / einen Arm ausschütteln |
| L | Griff wechseln: Bremsgriffe → Oberlenker → Unterlenker (Zeitfahrrad: Basislenker ↔ Aero); die Wahl hält drei Minuten gegen die Automatik |
| H | Tastenübersicht ein- und ausblenden (Tastatur, Gamepad, Maus) |
| Esc | Menü schließen; sonst die Fahrt im Editor beenden (eigenständiges Spiel: Cmd+Q) |

#### Selbst lenken (Phase 86)

Normal lenkt das Spiel: das Rad folgt der Straße, links/rechts wählen nur die Spur. Die Menüzeile „Lenken:
Automatisch / Selbst“ (Pausemenü und Einstellungen, Reiter Trainer; `UWLProfile::SteerMode`, Dev-Flag `-wlsteer`)
gibt den Lenker in die Hand:

- **Eingabe**: Pfeil links/rechts schlagen voll ein, der linke Stick analog (ab 20 % Auslenkung), ein Druck auf die
  Click-Fernbedienung lenkt 0,3 s. Das Rad hält seine Richtung in der Welt; ohne Eingabe dreht die Straße unter ihm
  weg und es läuft in der Kurve nach außen an den Rand. Die Kurvenbremse der Automatik ist aus — bremsen muss man
  selbst (Shift oder L2, 5 m/s²).
- **Modell** (`WLPhysics::SteerStep`, Test `Wattlands.Physics.Steer`): Fahren im Rahmen der Straße (Kante, Spur,
  Winkel zur Straße) nach den Frenet-Gleichungen, Teilschritte von höchstens 0,05 s. Voller Einschlag ist ein Radius
  von 3 m (`SteerMinRadiusM`; eine Wende braucht gut 6 m), der Lenker folgt der Eingabe in 0,15 s (`SteerTauS`), die
  Reifen halten höchstens 4,5 m/s² quer, mal der Haftung des Belags (Kopfstein 0,9, Schotter 0,8, Wiese 0,7, Schnee
  0,6, Sand 0,55, Eis 0,25) — mit 40 km/h ist auf Asphalt also kein Bogen enger als 27 m, zu schnell in die Kehre
  heißt weit hinaus. Unter 1 m/s dreht der Lenker das Rad wie geschoben fast auf der Stelle.
- **Rand**: Das Rad bleibt auf der Fahrbahn, dreht parallel zum Rand und verliert 40 % × sin(Auftreffwinkel) an
  Tempo (`SteerKerbLoss`); wer am Außenrand einer Kurve entlangschleift, bremst so laufend ab. Logzeile
  `WL steer: kerb right at 55.1 km/h (the edge takes 84 km/h)` einmal je Kontakt (er endet 10 cm vom Rand; der
  Klammerwert ist das Tempo, das die Reifen auf dem Bogen des Randes halten, „any speed“ auf der Geraden), dazu ein
  kurzer Stoß im Gamepad (86.5, 0,2 s, je steiler der Aufprall, desto stärker).
- **Umkehren** geht überall, langsam (unter etwa 13 km/h, sonst reicht die Haftung nicht für 3 m) und mit vollem
  Einschlag; auf 6,5 m breiten Passstraßen streift die Wende meist einmal den Rand, Platz für eine Wende ohne Rand
  haben nur Großstadt (14 m), Neon (12 m) und Raumstation (10 m). Rückwärts fährt das Rad über alle Kanten
  zurück (`WL steer: riding backwards, back onto edge N`, einmal je Rückwärtsfahrt); eine Sackgasse hält es an
  (`WL steer: dead end`).
- **Abzweigungen** wählt die Fahrspur: rechts ab nur am rechten Rand (0,5 m), links ab 1 m links der Mitte, sonst
  weiter auf der Route; der Hinweis heißt „Abzweigung: an den rechten Rand / links halten“. Rückwärts gibt es keine
  Abzweigung, das Rad bleibt auf seiner Straße.
- **Was der Fahrtrichtung folgt** (86.4): rückwärts zählen keine Segmente, Runden oder Power-ups, ein Segment nur
  vorwärts in einem Zug vom Start bis zum Ziel. Eine Runde zählt am Startbogen erst, wenn seit der letzten fast eine
  Runde Straße vorwärts gefahren ist (`FWLLapGate`, für jeden Fahrer, auch im Modus Automatisch; ein Sprung setzt den
  Bogen zurück) — Rückwärtsmeter zählen dagegen, ein Seitenweg zählt mit seinen Metern, Kreisen am Bogen bringt
  nichts; ein Power-up-Bogen gibt nach einer Aufnahme erst nach 15 % der Runde vorwärts wieder etwas. Der
  Rennfortschritt sind die Meter entlang der Strecke (`CourseM`) statt des Tachos; Windschatten gibt es nur von
  Fahrern in derselben Richtung. Das 1-km-Profil, der Pfeil der Minikarte, „Fahrer in der Nähe“ (+ heißt vor mir in
  meiner Fahrtrichtung), der Pacer-Hinweis und die Streckenkamera folgen der Fahrtrichtung. Der Relay trägt den
  Lenkwinkel weiter (Protokoll 8), so stehen Mitfahrer nach dem Wenden auch bei den anderen verkehrt herum und rollen
  rückwärts weiter.
- **Prüfläufe**: `-wlsteer` schaltet das Selbstlenken ohne das Profil (das Profil-„Selbst“ gilt in `-wlshot`-Läufen
  nicht, damit `check.sh` gleich bleibt), `-wlturn=8,110` lässt einen Autopiloten fahren und zu den Sekunden wenden.
- **Probefahrt** (86.5, 5.12.2026, mit dem Autopiloten statt Hand am Lenker): Stelvio bergauf ab km 8,4 mit 250 W
  durch die erste Kehre (km 8,6) mit 13–15 km/h ohne Randkontakt; Wende bei km 10,5 streift den Rand einmal
  (9 km/h), danach 1 km rückwärts bergab mit 50–57 km/h (damals noch nach dem Randverlust geloggt, bei flachem Streifen wenige
  Prozent unter dem Aufpralltempo; seither nennt die Logzeile das Tempo beim Aufprall) und 15 kurzen Randkontakten, fast alle in Bögen, die der
  Rand mit 67–174 km/h hielte — das ist die träge Spurregelung des Autopiloten, der nie bremst, nicht die Haftung;
  Großstadt (`-wlnocars`, 150 W) wendet auf 14 m mit einem Streifen während der Wende (11 km/h). Die Werte (3 m, 0,15 s,
  4,5 m/s², 40 %) bleiben deshalb; die Abnahme mit Hand am Lenker (Serpentinen am Stelvio, Wende in der Stadt)
  steht noch aus.

#### Gamepad und Maus

Gamepad: linker Stick lenkt analog, Steuerkreuz hoch/runter stellt die Leistung, L1/R1 schalten den Gang,
L2 bremst, X aktiviert das Power-up, Y schaltet die Kamera weiter, Start öffnet das Pausenmenü. In Menüs wählen Steuerkreuz
oder linker Stick die Zeile, links/rechts ändern den Wert, A löst aus, B geht zurück. In den Einstellungen schalten
die Schultertasten den Reiter weiter, L1 zurück.

Maus in Menüs: Klick auf eine Zeile wählt sie und löst sie aus, die rechte Taste geht zurück, das Mausrad ändert
den Wert der gewählten Zeile (wie links/rechts). Auf langen Listen (Welt & Strecke, Garage, Workouts, Fahrten) bewegt
das Mausrad stattdessen die Auswahl, Bild auf/ab springt eine Seite weiter. Das Zahnrad in der Kopfzeile öffnet die Einstellungen,
ein Klick auf einen Reiter unter der Akzentlinie wechselt den Reiter.

Maus beim Fahren: Unten links steht statt der Tastenzeile eine Leiste mit Knöpfen für Kamera (mit Aufklapper über
die acht Ansichten), Gang ±, ERG/SIM, Foto, Gesten (Aufklapper mit Daumen hoch, Winken, Ellbogen, Siegerpose,
Zeigen, Trinken und Arme ausschütteln), Griff
(zeigt die aktuelle Haltung und schaltet weiter), Tasten und Pause.
Gedrückthalten wiederholt: der Gang schaltet weiter, die Kamera wandert durch die Ansichten. Ein Knopf ist ausgegraut,
wenn seine Taste gerade nichts täte; der Zeiger verschwindet, wenn er drei Sekunden still steht, und kommt mit der
nächsten Bewegung oder einem Klick zurück — ein Klick zählt also immer sofort. Über einem Knopf steht eine kurze
Erklärung in einer eigenen Plakette über der Leiste; sie verändert die Leiste nicht. Die Fahrt läuft dabei weiter. Im Workout steht links neben dem Panel eine Spalte mit drei kleinen Symbolknöpfen:
`+` und `−` verschieben die Workout-Basis um ein Prozent, `»` springt wie N zum nächsten Abschnitt; Halten
wiederholt die Schritte. Die Prozentanzeige steht oben in der Kopfzeile. Die Knöpfe halten sich zurück: ein
schwacher Schleier mit dem Rahmen des Stils, der erst unter dem Zeiger die volle Chipfarbe annimmt. Ausgegraut
wird wie bei den Tasten: `+` und `−` ohne Trainer und im FTP-Test, `»` im FTP-Test und auf dem letzten Abschnitt.
Liegt ein Power-up im Gepäck, ist seine Zeile oben links ebenfalls ein Knopf: ein Klick löst es aus, wie die
Leertaste. Ein laufendes Power-up zeigt dort nur seine Restzeit.

Ohne Editor als eigenständiges Spiel:

```sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor" "$PWD/Wattlands.uproject" /Game/Maps/City -game -DisablePython -windowed -ResX=1600 -ResY=900
```

Beim ersten Start misst das Spiel CPU und GPU und wählt den Detailgrad selbst. Die Wahl wird in
`Saved/Config/.../GameUserSettings.ini` gespeichert. Der Detailgrad steuert die Unreal-Scalability
(Lumen, Schatten, Sichtweite, Nachbearbeitung) und die Dichte von Gras und Unterholz.
„Maximum“ ist die Kino-Stufe: am realistischsten, braucht aber eine starke GPU.

Bildrate pro Stufe (MacBook, 1280×720, 250 W, Akku und Energiesparmodus — im Netzbetrieb und mit
normalem Energiemodus höher). Ziel und Messung vom 25.10.2026 (Stadt vom 23.10.2026; die Stadt läuft
seit 2.11.2026 auf Stufe 3 mit 54 statt 45 fps und auf Stufe 4 mit 47 statt 18, siehe unten):

| Stufe | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| Ziel (fps) | 60 | 45 | 30 | 24 | 15 |
| Dschungel | 88 | 53 | 43 | 22 | 15 |
| Stadt | 120 | 120 | 80 | 45 | 18 |

Messläufe (`-wlshot=…`) schreiben `WL fps` ins Log und melden eine verfehlte Zielbildrate als Warnung
(„WL Budget verfehlt“). Für eine lange Fahrt statt eines Screenshots schreibt `-wlperf=60` dieselben
Zahlen plus belegten Speicher und Zahl der lebenden Objekte einmal pro Minute — so lässt sich ein
Ruckeln nach einer Stunde in der Log-Zeile nachlesen statt nur zu fühlen. Dazu stehen das längste Bild
der Minute (echte Zeit zwischen zwei Bildern, nicht die bei 0,4 s gedeckelte Weltzeit), die Zahl der
Bilder über 100 ms und jedes davon als eigene Zeile mit Spielminute und Thread-Zeiten im Log.
`Scripts/perf_long_ride.sh` fährt die 90 Minuten und druckt die Zeilen als Tabelle
(`--analyse <Log>` wertet einen vorhandenen Lauf aus). Teuer sind Fläche vor der
Kamera, Licht und Schatten: die Sichtweite der Bäume zu kürzen bringt nichts (300 m statt 6 km:
29,4 statt 28,8 fps, Messung vor 23.1), und die Bäume ab 60 m auszudünnen auch nicht (2,0 → 2,8 m
Abstand, ab 250 m 3,0 → 4,5 m: 42,5 → 43,2 ms), weil der Dunst sie ohnehin verdeckt.

Viele Fahrer (`-wlriders=200`, Messung vom 24.10.2026, Stadt, 250 W): 210 Fahrer entsprechen
1 680 Rider-Draw-Calls (8 Material-Slots je Fahrer) und 1,02 Mio. Rider-Dreiecken — der Spieler hoch
(327 642), damals alle Bots niedrig (3 330; seit 38.14 nahe der Kamera mittel). Auf der GPU kostet das fast nichts (Stufe 2, 1280×720: 11,9 →
11,2 ms, 82,6 → 45,2 fps; Stufe 4, 1280×720: 40,3 → 41,3 ms, 24,6 → 24,0 fps), die Game-Zeit steigt
dagegen von 2,2 auf 22,2 ms — die Fahrlogik und die Pose je Fahrer sind der nächste Posten für sehr
große Felder. Bei 1920×1080 und Stufe 4 reichen 210 Fahrer dann nicht mehr (12,6 fps, Game 24,2 ms,
GPU 78,9 ms, Budget-Warnung) — der Posten ist dort die Auflösung, nicht die Fahrer.

Im Netzbetrieb (Apple M4 Pro, Stadt, 1600×900, 250 W, Detailgrad 3) hing das Spiel an der GPU: 45 fps bei
21,2 ms GPU- und 3,0 ms Spielzeit, rund 2 900 Draw Calls, keine CPU-Grenze. Seit dem 2.11.2026 sind es
**54,6 fps** (Median aus drei Läufen, 18,3 ms Render, 17,5 ms GPU; Einzelläufe 54,2/54,6/54,8), Detailgrad 4
statt 18 fps jetzt **47 fps**; Szenario B (Rennen mit 20 Bots) 44,6 → 53,4 fps, Szenario A (Feld mit
200 Fahrern, Stufe 2, 1280×720) unverändert 46,6 fps, weil es dort am Game-Thread hängt (21,4 ms).

`Config/DefaultScalability.ini` übersteuert dafür fünf Werte des Engine-Presets „Episch“ (und für
„Maximum“ das Lumen- und Schattenkapitel aus „Film“): ScreenProbeGather auf 32× statt 16×, Mesh-SDF-Tracing
aus, das Ergebnis der Probe in halber Auflösung integriert, die virtuellen Schatten der Sonne eine Mip
weniger scharf (0,0 statt −1,5) und den temporalen Verlauf auf 100 % der Bildfläche. Die Lumen-Szene
(Atlas, Karten, Radiosity), Sichtweite, Himmel und Nachbearbeitung bleiben, wie die Stufe sie setzt — an derselben
Stelle ist kein Unterschied zum vollen Preset zu sehen. Im Einzelnen, Messung vom 2.11.2026
(Stadt, 1600×900, je ein Lauf, letzte 5 s):

| Stellschraube | fps | GPU ms |
|---|---|---|
| vorher (Probe 32×, Mesh-SDF aus) | 45,0 | 21,2 |
| Lumen-GI ganz aus (nur als Vergleich) | 64,2 | 14,6 |
| Probe 256× statt 32× (ohne Wirkung) | 45,2 | 21,0 |
| temporalen Verlauf auf 100 % | 47,0 | 20,4 |
| dazu die Schatten eine Mip weniger scharf | 52,8 | 18,1 |
| dazu die Probe in halber Auflösung integriert | 54,2 | 17,5 |

Die Reihe lief mit der Probe auf 256×; der Endstand steht in der Datei auf 32×, der Unterschied liegt bei
0,2 fps.

Was nichts bringt (je 0–2 fps über der Ausgangslage): Adaptive Probes, kürzere AO, Radiance-Cache, Spatial
Filter, Nanite, Wolken, Nebel, dünnere Bäume, Volumennebelgitter. Eine Lumen-Stufe tiefer („Hoch“) bringt
1 fps (46,0); abgeschaltete virtuelle Schatten 3,2 fps (48,2), nehmen aber den Schattenwurf ganz weg. Die
Renderauflösung bleibt der zweite Hebel (Menüzeile Anzeige → Renderauflösung, wirkt sofort):
85 % 49 fps, 67 % 61 fps (Messung vom 28.10.2026).

### 4. Mit Smart Trainer fahren

Zuerst die Brücke im Terminal starten, dann das Spiel. Sie verbindet den Trainer per Bluetooth (FTMS),
schickt Watt und Kadenz an das Spiel und stellt am Trainer den Widerstand passend zur Steigung ein.

```sh
python3 -m venv Scripts/.venv && Scripts/.venv/bin/pip install bleak   # einmalig
Scripts/.venv/bin/python Scripts/trainer_bridge.py                      # Trainer suchen und verbinden
Scripts/.venv/bin/python Scripts/trainer_bridge.py --name KICKR         # nur Geräte mit diesem Namen
Scripts/.venv/bin/python Scripts/trainer_bridge.py --simulate           # ohne Trainer testen
```

Ohne Terminal geht es auch direkt: `-wlble` beim Start lässt das Spiel selbst per Bluetooth suchen,
verbinden und steuern (FTMS). Ein reines Powermeter (Cycling Power 0x1818) wird nach 5 s genommen,
wenn kein Trainer auftaucht; es liefert dann nur Leistung und Kadenz, keine Steuerung. Daneben
verbindet sich ein Pulsgurt (0x180D) oder Trittfrequenzsensor (0x1816) als zweites Gerät. Die
Brücke bleibt der Fallback für andere Plattformen und zum Testen.

Der native Weg läuft auf dem Mac über CoreBluetooth (`Mac/WLBleMac.mm`) und auf Windows über WinRT
(`Windows/WLBleWin.cpp`, seit 12.8, `WindowsApp.lib`). Beide treffen dieselben Entscheidungen und lesen
dieselben Paketformate (`WLBleParse.h`); der Windows-Weg ist noch auf keinem Windows-Rechner gelaufen
(`Docs/aufbau-windows.md`, Abschnitt 9).

Messwerte werden nach Verbindung verteilt (98.4): die zweite Verbindung (Pulsgurt, Trittfrequenzsensor)
liefert nur Puls und Sensor-Trittfrequenz, Leistung und Control Point kommen allein von der Leistungsquelle;
jede Verbindung zählt die Kurbel getrennt für Cycling Power und Speed/Cadence. Puls 0 im Trainerfeld
(0x2AD2) gilt als „kein Puls“ und überschreibt den Gurt nicht. Wie der UDP-Weg kappt der Parser Leistung bei
3000 W und Puls bei 250 bpm, damit ein kaputtes Paket keine Bestzeit wird.

Batteriestand (101.1): Trainer und Gurte, die den Battery Service (0x180F, Batteriestand 0x2A19) anbieten,
werden beim Verbinden danach gelesen (Mac und Windows). Geräteliste und Geräteseite zeigen
„· Batterie 84 %“; fällt ein verbundenes Gerät unter 10 %, erscheint einmal je Gerät die Meldung
„Batterie schwach: …“. Nicht verbundene Geräte haben keinen Wert — der Dienst ist nur während der
Verbindung lesbar.

Verbindungsprobleme (101.1): Bleibt ein Verbindungsaufbau zum Sensor 12 s ohne Erfolg und ohne Fehler, bricht
das Spiel ihn ab und sucht neu, statt den Platz bis zum Sitzungsende zu belegen. Meldet CoreBluetooth
`Peer removed pairing information`, hält macOS eine Kopplung, die das Gerät nicht mehr hat (nach Firmware-
Update, Batteriewechsel oder „Gerät entfernen“ in einer Hersteller-App); dann scheitert jeder weitere
Versuch gleich. Die Geräteliste markiert das Gerät mit „Paarung veraltet – Gerät in macOS entfernen“, und
die Suche verbindet es von selbst nicht mehr; erst eine neue Gerätewahl im Spiel oder das erneute Öffnen
der Geräteseite (das die Markierung löscht) versucht es noch einmal. Abhilfe: Systemeinstellungen →
Bluetooth → Gerät entfernen (beim H10 hilft zusätzlich, die Batterie kurz herauszunehmen), dann im Spiel
neu wählen.

Geräte wählt man im Spiel: Hauptmenü, Zeile Geräte, Enter. Der Bildschirm sucht
und zeigt je Kanal Leistung, Trittfrequenz und Puls die gefundenen Geräte mit Signalstärke; links/rechts
schaltet Automatisch, Aus oder ein Gerät, die Wahl steht danach im Profil und wird beim Start wieder
verbunden. Ein Kanal, an dem gerade ein Gerät hängt, wird grün („verbunden“); auf „Automatisch“ steht dahinter,
was die Suche gefunden hat („Automatisch · KICKR CORE“). Trittfrequenz zeigt ohne eigenen Sensor die
Leistungsquelle, denn Trainer und Powermeter liefern sie mit (56.2). In der Geräteliste eines Kanals (Enter auf Leistung, Trittfrequenz oder Puls) trennt die
Taste D das Gerät und schaltet dabei den Autoconnect aus, damit die Suche es nicht sofort wieder
verbindet; die Wahl bleibt gespeichert, Enter auf dem Gerät verbindet es wieder. Steht der Kanal auf
Automatisch, stellt D ihn auf Aus. Die Zeile Steuerung zeigt, ob das Gerät einen Control Point hat (ERG und Steigung); ohne
Wahl verbindet das Spiel wie bisher selbst. Die Fahrt nutzt Bluetooth für die Leistung, sobald
eine Leistungsquelle gewählt ist, auch ohne `-wlble`; ein gewählter Pulsgurt oder Trittfrequenzsensor
allein lässt die Leistung bei der Brücke. „Aus“ beendet das Suchen für diesen Kanal.

Die Zeile Kalibrieren startet bei einem Trainer mit Control Point den FTMS-Spindown (Enter): zügig
auf etwa 30 km/h treten und ausrollen lassen; der Bildschirm zeigt den Status (läuft, fertig,
fehlgeschlagen/nicht unterstützt, nicht treten). Ein reines Powermeter kann nicht kalibriert werden.

Eine Click-Fernbedienung (v1) liest das Spiel mit `-wlbuttons` (oder wenn Bluetooth ohnehin
läuft): Plus wirkt wie Pfeil rechts, Minus wie Pfeil links, also Spurwechsel und Abzweigung. Die
Tasten kommen im Klartext nach dem Handshake-Text der Fernbedienung. Neuere BLE-Fernbedienungen
(Click v2 und Lenker-Controller) verschlüsseln ihre Pakete (ECDH/AES) und werden nicht unterstützt.
Nach fünf fehlgeschlagenen Verbindungsversuchen gibt die Suche auf; Puls- und Trittfrequenzsensoren
verbinden sich weiterhin automatisch.

Die Fernbedienung wird am Bluetooth-Gerätenamen „Zwift Click“ erkannt. Zwift und Zwift Click sind Marken
der Zwift, Inc.; Strava ist eine Marke der Strava, Inc.; Garmin, Wahoo, Tacx und Elite sind Marken ihrer
Inhaber. Wattlands steht mit keinem dieser Unternehmen in Verbindung.

- Trainer wecken (kurz treten) und von anderen Trainings-Apps oder der Hersteller-App trennen.
- Beim ersten Start fragt macOS nach Bluetooth für das Terminal: erlauben.
- Die Trainer-Schwierigkeit (0–100 %, Standard 50 %) stellt man im Spiel ein: Pausenmenü (M) oder im Reiter Trainer der Einstellungen. Sie
  skaliert nur die Steigung am Trainer (10 % fühlen sich bei 50 % wie 5 % an), Gefälle werden zusätzlich halbiert,
  damit der Trainer bergab nicht durchdreht. Geschwindigkeit und Physik im Spiel nutzen weiter die echte Steigung.
  Die Brücke reicht die Steigung unverändert durch; ihre frühere Option `--difficulty` gibt es nicht mehr.
- Virtuelles Schalten: Bild auf/ab wählt Gang 1–12 (Anzeige im HUD, nur mit Trainer). Ein Gang verändert die
  Streckenphysik nicht; die Brücke skaliert den Widerstand am Trainer (Steigung, Rollwiderstand und CdA mit
  0,70x bis 1,25x), damit Schalten auch in der Ebene spürbar ist. Manche Trainer werten nur die Steigung aus.
- ERG: Während eines Workouts hält der Trainer die Zielwatt (FTMS „Set Target Power"). E schaltet im HUD zwischen
  ERG und SIM um; SIM schickt wieder Steigung und Gang an den Trainer, die Zielwatt bleiben nur Anzeige.
  Manche Trainer übernehmen ERG erst nach dem Verbinden; die Brücke fordert die Steuerung beim Start an.
- Das HUD zeigt oben links die aktive Quelle. Kommen 3 s keine Trainerdaten, übernimmt die Tastatur.
- Puls: Reicht der Trainer einen gekoppelten Brustgurt in den FTMS-Daten durch, schickt die Brücke ihn mit
  (`<watt> <kadenz> <puls>` per UDP) und das HUD zeigt ihn. Ein eigener Pulsgurt geht nur den direkten
  BLE-Weg mit `-wlble` (0x180D) oder über die ANT+-Brücke; die Bluetooth-Brücke kennt ihn nicht.

#### ANT+ über USB-Stick

Mit einem ANT+-USB-Stick übernimmt `ant_bridge.py` die Rolle der Brücke. Sie spricht dasselbe
UDP-Protokoll wie `trainer_bridge.py`, im Spiel ist nichts umzustellen.

```sh
python3 -m venv Scripts/.venv                               # falls noch nicht vorhanden
Scripts/.venv/bin/pip install openant                       # einmalig, dazu libusb (macOS: brew install libusb)
Scripts/.venv/bin/python Scripts/ant_bridge.py              # FE-C-Trainer, Powermeter und Pulsgurt
Scripts/.venv/bin/python Scripts/ant_bridge.py --no-power   # Leistung nur vom FE-C-Trainer
Scripts/.venv/bin/python Scripts/ant_bridge.py --no-hr      # ohne Pulsgurt
```

Der FE-C-Kanal steuert den Trainer über Seite 51 (Steigung und Rollwiderstand) und für ERG über
Seite 49 (Zielwatt); Leistung und Kadenz kommen vom Trainer oder, wenn vorhanden, vom
ANT+-Powermeter, der Puls vom Pulsgurt. Kalibrieren (Spindown) geht nur über Bluetooth. Der Stick
darf nur von einer Anwendung belegt sein, und es läuft immer nur eine Brücke; `-wlble` parallel
nicht starten.

### 5. Fahrerprofil

Gewicht, Größe, FTP und maximaler Puls stehen in `Saved/Config/<Plattform>/GameUserSettings.ini` im Abschnitt
`[/Script/Wattlands.WLProfile]` (`WeightKg`, `HeightCm`, `FtpW`; Standard 75 kg, 178 cm, 200 W),
dort auch die Trainer-Schwierigkeit (`TrainerDifficultyPct`, Standard 50), die Erfahrung (`Xp`, Standard 115.740,
also Level 99), die Watt-Punkte, die
Garage (`OwnedGear`, `EquippedBike`, `EquippedWheels`, `EquippedKit`, `EquippedHelmet`, `EquippedGlasses`,
`EquippedShoes`; `BikeKg` und `Aero` ergeben sich aus Rahmen plus Laufrädern), der Abzeichen-Fortschritt
(`TotalKm`, `Koms`, `RidesDone`, `Badges`) sowie der Stand des Trainingsplans (`PlanDone`; die Listen mit je einem
Eintrag pro Zeile).
Bis es ein Profil-Menü gibt, setzt man sie per Startoption (siehe Entwickler-Optionen unten) oder in der Datei.
Werte außerhalb sinnvoller Bereiche werden beim Laden begrenzt. Nach jedem Speichern des Profils liegt eine Kopie
der ini als `GameUserSettings.ini.bak` daneben (nur wenn die ini den Profilabschnitt enthält); fehlt der ini beim Start
der Profilabschnitt (Absturz beim Schreiben), liest das Spiel das Profil aus der Kopie und schreibt es zurück, Log
`WL profile: … restored from …` (98.5). Wer das Profil zurücksetzen will, löscht deshalb ini und `.bak`. Die Physik rechnet mit Fahrer plus Rad als Masse,
der Luftwiderstand (CdA) wächst mit Größe und Gewicht, das HUD zeigt W/kg mit dem echten Gewicht.
Ohne Leistung rollt das Rad frei aus.
Zonen: Die große Leistungszahl steht in der Farbe ihrer Zone (Z1 grau bis Z6 rot, aus der FTP des Profils); der Puls
hat eine eigene Zeile in der Farbe seiner Pulszone (Z1–Z5 aus 60/70/80/90 % des maximalen Pulses, Einstellungen → Profil, Standard 190).
Die Fahrzeit je Leistungszone und Pulszone sammelt das Rad; Pausenmenü und Zusammenfassung zeigen sie.
Erfahrung: 20 XP je vollem Kilometer und 10 XP je Workout-Minute. Für den Aufstieg von Level n sind 200 + 20·(n−1) XP
nötig, Level 100 ist das Ende (zusammen 116.820 XP). Ein frisches Profil startet auf Level 99 (115.740 XP), damit
alle Welten offen sind und das HUD von Anfang an Level 99 zeigt; ein vorhandenes Profil behält seinen Stand. Das
HUD zeigt `Level n · a/b XP`, beim Aufstieg erscheint kurz die Meldung. Welten schalten mit dem Level frei:
Großstadt ab Level 3, Alpen ab 6, Küste ab 9, Wüste ab 12, Eis ab 15, Neon ab 18, Spielbrett ab 21, Dörfer ab 24;
der Dschungel ist von Anfang an offen. Im Hauptmenü erscheinen nur freigeschaltete Welten.
Watt-Punkte: Je Kilometer gibt es 10 bis 50 Watt-Punkte nach dem FTP-Anteil der Leistung (10 + 20 × Leistung/FTP, höchstens
das Doppelte der FTP) plus 1 je Höhenmeter. In der Garage (Hauptmenü, ein Reiter der Einstellungen) kauft man Rahmen, Laufräder, Trikots, Helme,
Brillen und Schuhe. Rahmen und Laufräder haben je ein Gewicht und einen Aero-Wert (Faktor auf das CdA, 100 % =
Standard; beide zusammen ergeben Radgewicht und Luftwiderstand), die übrigen Teile eine Farbe, die Trikots zusätzlich
ein Punktmuster: neun Designs, fünf einfarbig und vier gemustert (Tupfen, feine Punkte, Karo, Neon), gezeichnet von
`M_Jersey` aus Grundfarbe, Punktfarbe, Rasterweite und Punktgröße. Die Liste zeigt die
Werte von Rahmen und Laufrädern; gekauftes wird sofort ausgerüstet, ein neuer Rahmen tauscht auch das Modell am
Fahrer aus (siehe unten). Ein in der Fahrt gewonnenes Segmenttrikot bleibt bis zum
Weltwechsel stehen. Über den Teilen stehen fünf Zeilen für die eigene Figur (Figur Fahrer/Fahrerin, Hautton 1–10
als gemessene Hautalbedo von Typ I bis VI (100.2), Frisur Kurz/Zopf, Haarfarbe Schwarz/Braun/Blond/Rot, Brille an/aus); jede Änderung landet sofort im Profil
(`RiderFigure`, `SkinTone`, `Hairstyle`, `HairColor`, `GlassesOn`) und im Bild daneben. Die Vorschau rechts zeigt jede Änderung sofort: Die Kamera umkreist das Rad auf Kniehöhe (15°/s,
Welt pausiert), das Menü scrollt mit der Auswahl, weil nicht alle 31 Teile auf einmal Platz haben. Auf den fünf Zeilen der
eigenen Figur fährt sie halbnah an Kopf und Oberkörper (Arm 2,6 m) und pendelt ±35° um die Vorderansicht, damit Gesicht
und Haar zu sehen sind (100.5); der Demo-Clip öffnet die Garage auf der ersten Teile-Zeile (`settings1:5`), und
während `-wlgaragesteps` läuft, bleibt sie beim ganzen Rad. In der Garage und auf der
Startkarte steht das Rad im Studiolicht (101.1): Es verlässt Lighting Channel 0, sodass die Sonne der Welt es nicht
färbt, drei Rechtecklichter auf Channel 1 (Führung oben links, kühle Aufhellung unten rechts, Kante von hinten)
kreisen mit der Kamera, und die Belichtung steht fest (Weißpunkt-Luminanz 1,5, ohne den Belichtungs-Bias der Welt), damit Abend und
Nacht den Fahrer nicht überstrahlen; die Welt dahinter behält ihre Tageszeit.
In Kurven begrenzt die Querbeschleunigung (4,5 m/s²) die Geschwindigkeit: bei Radius 50 m etwa 54 km/h, bei 100 m
etwa 76 km/h. Über 60 km/h bergab nimmt der Fahrer automatisch die Abfahrtsposition (Supertuck, CdA 0,75x) ein,
unter 58 km/h richtet er sich wieder auf; das HUD zeigt dann `Tuck`.
Fahrer und Fahrerin sind eigene, geriggte Figuren aus `Scripts/make_rider_model.py` (Blender, headless): 1,79 m
(Beinlänge 0,84 m) in drei Detailstufen mit rund 5 950, 18 800 und 117 700 Dreiecken (`--lod low|mid|high`,
`--body male|female`), die sich Knochen, Material-Slots und UVs teilen und als
`/Game/Rider/rider_male_low|mid|high` und `rider_female_low|mid|high` importiert werden. Das Spiel wählt die Stufe nach der
Kameraentfernung: unter 12 m hoch, unter 29 m mittel, darüber niedrig, mit einem Meter Hysterese; Bots fahren
niedrig, wechseln aber nahe der Kamera in die mittlere Stufe (hinein unter 22 m, hinaus über 26 m, nie hoch), damit
Helm, Brille und Gesicht auch an ihnen lesbar sind. Die Fahrerin ist bei gleicher Beinlänge 1,9 cm kleiner (hoch 1,766 statt 1,785 m); ihr Trikotschnitt
überbrückt die Brust, statt sie nachzuzeichnen, und ihre Schulterkette (Schlüsselbein plus Oberarm) ist mit den
kürzeren Knochen des weiblichen Basismeshs gut 2,5 cm kürzer; der Arm selbst nur 2 mm. Das Konzept rechnete mit 4–5 cm (`Docs/konzept-fahrer.md` 3.3); mehr gibt das Paar aus
dem CC0-Bündel nicht her, und die Sattelhöhen bleiben für beide dieselben, weil die Beinlänge gleich ist. Unter dem
Rennhelm trägt sie einen Zopf, der im Wind nach hinten schwingt, unter dem Zeitfahrhelm bleibt er eingeschlagen.
Es ist eine skinned Mesh mit neun Material-Slots für Haut, Trikot, Hose, Socken, Helm, Brille, Schuhe,
Zierrat (Kragenband, Bündchen, Sockenstreifen, Reißverschluss) und Haar. Die dunklen Teile — Handschuhe, Riemen, Sohlen,
Helminnenfutter und die Paneele des Straßenhelms — teilen sich den Hosen-Slot. Ohne diese abgesetzten Flächen liest sich das Trikot
wie ein T-Shirt. Der Körper kommt als CC0-Basismesh von Blender Studio (`RawAssets/HumanBaseMeshes/`, das Skript
lädt es beim ersten Lauf); alles andere schneidet das Skript hinein: Trikot mit Ärmeln, Hose, Socken und
Fingerhandschuhe als Materialzonen, dazu Bündchen, Kragen, Reißverschluss, drei Rückentaschen, Helm mit
Paneelen und Kinnriemen, Sportbrille und Radschuhe. Die Haut wiegt Blender am Skelett, die aufgesetzten Teile
erben das Gewicht des nächsten Körperpunkts, am Ende bleiben vier Einflüsse je Vertex.
Das Skelett hat 67 Knochen (38.3): Schlüsselbeine, zwei Halswirbel, Unterarm-Drehung, 30 Fingerknochen,
Hilfsknochen für Sattel, Griffe und Zubehör sowie zwei Zopfknochen; beide Figuren teilen es samt Slots und UVs.
Fehlt `/Game/Rider`, fährt das Rad ohne Fahrer. Die Haltung setzt
`AWLBike::UpdatePose` über `WLPose::Solve` jeden Frame per IK, ohne Animation Blueprint: Sitzknochen (`ik_sit`) auf dem
Sattel, Oberkörper im Winkel des Rads, Hände an den Griffen (Handfläche auf `ik_grip`, Fingerhaltung je
Lenkerbauart, mit der Lenkung drehen die Griffe mit), Fußballen auf den Pedalen neben der Kurbel mit der echten
Kadenz. Jedes Rad ist wie beim Bikefitting auf den Fahrer eingestellt (`Scripts/bike_contacts.py`, 38.4): Sattelhöhe für
38° Kniebeugung unten, Rumpf vom Zeitfahrrad (32°) und Rennrad (40°) bis zum Damenrad (65°, aufrecht), Vorbau und
Lenker dort, wo die Arme hinreichen. Dieselben Zahlen bauen die Radmodelle und stehen für die Haltung in
`WLBikeContacts.h`; `Wattlands.Pose.Fit` prüft sie mit der echten Figur. In der Garage sitzt der Fahrer, Kurbel
rechts vorn. Sitz, Hände und seit 38.14 auch der Kopf (Helm, Brille, Gesicht) sitzen wie gemessen. Die Fahrerin hat
eine eigene Figur und einen eigenen Renderbogen. Im gepackten Spiel (`Dist/Mac/Wattlands.app` vom
4.11.2026) braucht Szenario A mit 210 Fahrern 12,9 ms Game-Thread (Median aus drei Läufen, Detailgrad 2,
1280×720; Grenze 21,6 ms nach 38.1 + 5 %) und die normale Fahrt auf Detailgrad 3 läuft mit 66,6 fps ohne
Budget-Warnung (beide 1280×720, Rohlogs `Saved/Perf/packaged-city-field-38.15*.out` und `-free-38.15*.out`). Zusätzlich neigt sich das Rad
mit jedem Tritt minimal nach rechts und links — rechts getreten nach rechts, links getreten nach links, im Sprint
und Wiegetritt deutlicher als bei ruhiger Fahrt, mit steigender Trittfrequenz etwas stärker
(`WLPhysics::PedalLeanDeg`). Der Oberkörper folgt der Leistung
(aufrecht bei ruhiger Fahrt, flacher an der Schwelle), ein leichter Pendelzug und ein weiches Überblenden in
Supertuck und Wiegetritt nehmen dem Modell das Roboterhafte. Trikot, Helm, Brille und Schuhe färben die Garage; das
Trikot hat einen Kragen, einen Reißverschluss und drei Rückentaschen, die Figur Kinnriemen mit Schloss und
Fingerhandschuhe. Der Straßenhelm folgt seit 100.6 einem Aero-Straßenhelm: eine geschlossene Schale, die gut 1 cm weiter nach
hinten reicht (3 cm Heck, davon nimmt der Kamm-Schnitt 14 mm) und in einem flachen Kamm-Heck endet, dazu dunkle
Paneele 2 mm über der Schale (auf Mid 4 mm) —
Dachfeld, je ein Kanal neben dem Nasenschild, ein langer Kanal, der an jeder Seite nach hinten steigt, und der Diffusor
unter dem Heck; ein dunkles Innenfutter. Echte Öffnungen schnitten die Booleans (EXACT wie MANIFOLD) in Stufen entlang
des Schalenrasters, deshalb Paneele. Die Vorschau-Renders blenden den Zeitfahrhelm aus, der vorher über dem
Straßenhelm lag.
Die Texturen zeichnet `Scripts/make_rider_textures.py` selbst (Pillow, keine fremden Bilder): ein Strickgewebe als
Normal Map und Rauheit für das Trikot, ein Druck mit Chevron über der Brust und zwei Streifen am Saum, Poren für
die Haut und Strähnen fürs Haar (100.4). Sie liegen nahtlos auf der zylindrischen UV der Figur (U um die Körperachse, V = 1 − Höhe / 1,8 m) und werden
nach `/Game/Rider/Textures` importiert; `M_Jersey` und `M_RiderSkin` tasten sie ab.
Seit 38.14 trägt der Kopf ein eigenes Gesicht: eine UV1-Maske (`T_RiderFace_M`, eine Textur für alle Figuren) legt
Brauen und Stoppeln in den roten Kanal (in der Iris seit 89.2 Pupille und Irisrand), die Lippen in den grünen, Lederhaut in den blauen und die Iris ins Alpha; die
Kopfhaut wird frontal in die linke zwei Drittel projiziert, die Augen sitzen im Disc-Atlas; die Ohren liegen im
frontalen Streifen und bekommen die Projektion mit (die Maske ist dort neutral), Nacken und Hals fallen auf den
neutralen Texel. `M_RiderSkin` mischt die Kanäle über Hautfarbe, Haarfarbe, Hautfarbe × `LipTint` (89.2) und die
Lederhaut und nimmt die Haarfarbe je Fahrer an. Seit 100.3 ist die Haut Subsurface (eigenes Profil
`SSP_RiderSkin`, Specular 0,35, halbe Streumenge): `setup_materials.py` setzt das Profil bei jedem Lauf auf ein Viertel der
Werksreichweite (mittlere freie Weglänge 0,65 mm) und eine weniger rote Streufarbe (1 / 0,45 / 0,35), sonst blutet
der Rotkanal in jeden Kontaktschatten (roter Saum unter Brille und Helmrand). `r.SSS.Burley.Quality=0` in
`DefaultEngine.ini` nimmt den trennbaren Filter, weil Burleys Stichproben im stehenden Garagenbild rot rauschen.
Blender backt Umgebungsverdeckung (24 Strahlen, nur gegen Körper und Augen, jedes Bein gegen seine Seite) und Rötung an
Ohren, Nase, Wangen, Knien, Knöcheln und Ellbogen als Vertex Color `SkinShade` (R Verdeckung, G 1 − Rötung, B Haaransatz
im Haarslot), weil UV0 überlappt; alle übrigen Slots tragen Weiß, denn die Importer-Materialien multiplizieren die
Vertex Color. `rider_lods_check.py` prüft beides, die Augen glänzen nass (Rauheit 0,08).
Das Haar trägt `M_RiderHair` (100.4): Strähnen-Normal und -Schattierung (`T_RiderHair_N`/`_M`) laufen entlang der
Höhe, so zieht sich das Glanzlicht in Haarrichtung; die Haarfarbe kommt wie bei `M_Color` über `BaseColorFactor`.
Der Straßenhelm sitzt nach Zielwerten (Rand 20–21 mm über der Braue,
Nackenbügel 10 mm unter der Ohrlinie), die Brillenbügel enden über dem Ohr und laufen 4 mm vor der Haut über die
Riemen; `Scripts/rider_lods_check.py` prüft die UV1-Richtung (Braue auf niedrigem V, Kinn auf hohem V) und die neutralen Stellen.
Am Berg ab 7 % und 90 % FTP sowie im Sprint ab 160 % FTP geht er in den Wiegetritt (Becken vor und hoch,
Pendeln im Tritt); nach einer Segmentbestzeit wechselt die Trikotfarbe (siehe Segmente).
Das Rennrad ist wie der Rest der Welt aus Grundformen gebaut (Rahmenrohre, Scheibenlaufräder mit Speichen, Gabel,
Vorbau, Bremsgriffe, Kette, Kettenblatt, Kurbeln). Der Rahmen folgt der Geometrie eines Canyon Aeroad CFR in Größe M
(Reach 393, Lenkwinkel 73,3°, Sitzwinkel 73,5°, Kettenstrebe 410, Radstand 990 mm), mit flachen Aero-Rohren statt
Rundrohren, abgesenkten Sitzstreben, durchgehender Aero-Sattelstütze und integriertem Cockpit; Stack und
Tretlagerabsenkung sind an die Fahrerfigur angepasst (580 statt 560, 40 statt 70 mm), damit Hände, Sattel und
Pedalachse bleiben, wo die IK sie erwartet. Räder und Kurbeln drehen mit Geschwindigkeit und Kadenz; in Kurven
legen sich Rad und Fahrer zusammen in die Kurve (bis 14°, abhängig von Radius und Tempo), der Lenker schlägt leicht mit
ein. Die Kamera bleibt dabei waagerecht.
Außer dem Aeroad gibt es sechs weitere Modelle: Stahl-Klassiker, Alu-Renner, Zeitfahrrad, BMX, Damenrad und
Trekkingrad. Alle behalten die Maße des Aeroad und bestehen aus denselben vier Teilen (Rahmen, gelenkter Teil mit
Gabel und Cockpit, zwei Laufräder), unterschieden werden sie über Rohre, Cockpit (klassischer Bügel, Auflieger,
Riser, Flachbügel), Felgenprofil und Anbauteile (Schutzbleche und Gepäckträger am Trekkingrad, Tiefeinsteiger beim
Damenrad). `WLGear::BikeModel` ordnet jedem Rahmen der Garage sein Modell zu; fehlt es unter `/Game/Bikes`, bleibt das
Primitiv-Rad. Der Rahmen trägt die Farbe des ausgerüsteten Rahmens, ein Rahmenwechsel in der Garage lädt sofort das
neue Modell.
Ab Detailstufe 3 (Episch) tragen Rahmen, Gabel, Sattelstütze, Laufräder und Sattel gezeichnete Texturen statt flacher
Farben: Klarlack mit feiner Orangenhaut samt Rauheit, ein 2×2-Köpergewebe auf Carbongabel und -stütze, Felgen mit
Schriftzug, Drehspuren und einer helleren Flanke, Reifenflanken mit „WATTLANDS 700x28C“ und feinem Gummi sowie eine
Sattelnaht mit Stichkerben. Die Kacheln zeichnet `Scripts/make_bike_textures.py`; `M_Bike` tastet sie ab und
`AWLBike::LoadBikeMeshes` setzt Textur, Kachelgröße und Rauheit je Slot. Die Stufen darunter behalten `M_Color` mit
flachen Farben, damit nah wie fern die Bildrate bleibt (die LODs des Teils teilen sich das Material, die Textur
wirkt also auch auf die ferneren Stufen); die UVs legt der Blender-Bau für alle Stufen an
(Metrum auf Rahmen und Cockpit, U als eine Umdrehung auf den Laufrädern, Sattel planar), weil ein Material alle LODs
eines Teils versorgt.
Mit Pfeil links/rechts wechselt man die Spur: Der Abstand zur Straßenmitte folgt weich und bleibt 1 m vor dem
Straßenrand stehen. Das Rad schiebt dabei nicht nur seitwärts, es dreht auch in die neue Richtung: Der Winkel kommt
aus der Seitenbewegung selbst — 2 m/s seitwärts sind bei 35 km/h 11,5° — und wird in 0,15 s nachgeführt, höchstens
3° je Bild; ist die neue Spur erreicht, läuft der Winkel in gut einer halben Sekunde wieder auf 0 aus. Am
Straßenrand nimmt die Begrenzung den Winkel zurück, damit Vorder- und Hinterrad auf der Fahrbahn bleiben
(Vorderachse 58 cm vor, Hinterachse 41 cm hinter dem Tretlager) und das Rad nicht über die Kante zeigt — dort
schneller als 3° je Bild, bei vollem Lenkweg bis 3,8°.
Unter Schritttempo braucht es keinen Winkel: Er läuft bis 0,5 m/s auf 0 aus. Bots und die Fahrer der anderen Seite
drehen genauso mit; `-wllane=<m>` setzt für Screenshots eine Spur, die das Rad dann anfährt (mit `-wllaneat` zu
einer Spielzeit).

Drei Pacer-Gruppen fahren mit: 2,0, 3,0 und 4,0 W/kg, je ein Pacer mit zwei Fahrern im Windschatten dahinter. Alle
folgen demselben Straßennetz und derselben Physik wie der Spieler, mit eigenem Trikot und eigener Spur. Rahmen und
Laufräder wählt jeder Bot über seinen Namen aus dem Katalog (`WLGear::BotItem`): derselbe Bot fährt immer dasselbe
Rad (gezählt wird der Name in der Anzeigesprache, in einer anderen Sprache würfelt die Auswahl neu), Gewicht und
Luftwiderstand kommen aus diesen beiden Teilen statt aus der Garage des Spielers. Das Trikot wählen die Rennfahrer
ebenso nach Namen aus den neun Designs; die drei Pacer-Gruppen tragen Blau, Rot und Weiß in fester Reihenfolge (so
bleiben sie unterscheidbar), der Gruppenleiter Gelb, und die Gruppenfahrer immer das Trikot ihres Vordermanns. Seit
38.11 bekommt jeder Bot auch sein eigenes Aussehen aus demselben Namen (`WLGear::BotLook`): einen von vier Hauttönen,
Helm-, Brillen- und Schuhfarben aus dem Katalog, eine Körpergröße von 0,94 bis 1,05 (Rad und Fahrer zusammen über
`LeanPivot`, damit der Sitz stimmt) und eine Rumpfhaltung mit ±4° Streuung. Die beiden Mitfahrer hinter einem Pacer
tragen denselben Gruppennamen, deshalb geht ihr Platz in den Seed ein — auch für Rahmen und Laufräder. Der Spieler
behält die Ausrüstung, Figur und Haltung aus seinem Profil. Die
Gruppenfahrer halten ihre Lücke über die Leistung (`WLPhysics::PaceFactor`: zu weit weg mehr Watt, zu nah weniger,
geklemmt auf 70–130 %), damit die Gruppe zusammenbleibt. Kommt man an einen Pacer heran, meldet das HUD einmal Name und W/kg, man kann sich
dahinter hängen. Die Fahrer sammeln keine Bestzeiten, Power-ups oder Abzeichen und schreiben weder Kilometer noch
Erfahrung ins Profil; auch die Leistungsquellen des Spielers bleiben unberührt. Der Windschatten
(`WLPhysics::DraftFactor`, bis 30 % weniger Luftwiderstand direkt hinter einem Fahrer, abnehmend mit Abstand und
seitlichem Versatz) gilt für alle Räder, auch innerhalb der Gruppen.
Bots weichen Vorausfahrenden aus: Wer 6 m voraus und höchstens 1,2 m seitlich versetzt im Weg steht, wird mit 1,6 m
Versatz umfahren (`WLPhysics::AvoidSide`/`AvoidLane` wählen die Seite mit mehr Platz). Reicht der Platz auf dieser
Seite nicht bis zum Fahrbahnrand, wird die andere Seite genommen — aber nur, wenn dort mindestens 1 m Abstand zum
Hindernis bleibt; sonst bleibt der Bot in seiner Spur. Die Spur bleibt bis 2,5 m hinter dem Hindernis gehalten, damit der Bot beim Passieren
nicht zurückschwenkt; ist auch die andere Spur belegt, bremst er hinter dem Hindernis, statt durchzufahren. Der Spieler
weicht nicht automatisch aus und kann Bots noch durchdringen — eine Kollisionsauflösung auf Spielerseite braucht eine
Reaktion des Fahrers und deshalb bewusst nicht Teil dieser Fassung. Die Fahrerliste folgt.

**Rennen** im Hauptmenü öffnet erst eine Seite mit dem Feld (du und fünf Bots mit 2,7 bis 3,9 W/kg), der Strecke
(eine Runde) und dem Countdown; „Rennen starten“ beginnt die Fahrt. Die Pacer-Gruppen verlassen dafür die Welt;
Spieler und Bots stehen im Meterabstand nebeneinander an der Startlinie, ein Countdown (5 s) hält das Feld fest.
Die Bots fahren 2,7 bis 3,9 W/kg und greifen alle 20–35 s für 8 s mit 120 % an; auf den letzten 300 m sprinten sie mit
145 %. Wer die Runde zuerst beendet, steht oben in der Ergebnisliste (`FWLRace` in `WLRace.h`, Platz nach Zeit, gleiche
Zeit in Einlaufreihenfolge). Mit dem Ziel des Spielers ist das Rennen beendet; vier Sekunden später öffnet sich die
Zusammenfassung mit Platz, allen Zieleinläufen und dem Rückstand der noch Fahrenden. Die Pacer-Gruppen kommen danach
nicht zurück, die Rennfahrer bleiben auf der Runde; ein neues Rennen stellt ein frisches Feld auf. `-wlrace` startet
es direkt, `-wlracedist=km` kürzt die Runde (Screenshots).

**Gruppenfahrt** im Hauptmenü zeigt zuerst eine Seite mit Leiter (gelbes Trikot, 2,5 W/kg), drei Mitfahrern und dem
Warten; „Gruppenfahrt starten“ stellt sie nebeneinander an die Startlinie. Der Leiter fährt vorn; liegt der Spieler mehr als 40 m zurück, pedalisiert er mit halber Leistung, bis
der Abstand unter 15 m gefallen ist (die Gruppe bleibt zusammen). Die Mitfahrer halten ihre Lücke mit einer weiter geklemmten
Variante desselben Faktors (`WLPhysics::GroupPaceFactor`, 0,5–1,8 statt 0,7–1,3), sodass ein Zurückgefallener wieder
heranfährt. `-wlgroup` startet die Gruppenfahrt direkt (Screenshots).

Jede Fahrt wird aufgezeichnet: ein Punkt je Sekunde mit Leistung, Puls, Kadenz, Tempo, Höhe und Position, beim
Fahrtende (auch beim Weltwechsel) als JSON unter `Saved/Rides/<Karte>-<Start>.json`. Daneben entsteht dieselbe
Fahrt als `.fit` (Garmin-FIT-Aktivität, `Source/Wattlands/WLFit.h`): Zeitstempel, Höhe, Tempo, Leistung, Puls,
Kadenz, dazu Runde, Session und Activity mit Distanz und Schnittwerten — bereit für Garmin Connect, Strava oder
intervals.icu. Die Fahrt ist als virtuelle Fahrt gekennzeichnet (`sub_sport` 58, Strava zeigt „Virtual Ride“), eine
`device_info` nennt „Wattlands“ als Gerät, und sie trägt keine Position: eine Fahrt auf der Rolle hat keine, und
ein erfundener Kurs würde bei Strava eine Landkarte zeichnen (58.2). Die Distanz kommt aus dem Tempo, damit ein
Routenwechsel die Strecke nicht verfälscht; ebenso zählen Höhensprünge durch Routenwechsel oder Rennaufstellung
nicht als Höhenmeter (98.3, nur in Runde und Session, der Höhenverlauf der Punkte behält den Sprung). Ohne
Trittfrequenz-Sensor steht die Kadenz als „kein Wert“ (0xFF) im FIT, nicht als die 80 U/min der Animation. Fahrten von vor 58.2 behalten ihre alte `.fit` (gewöhnliche Fahrt mit
Landkarte); hochgeladen wird immer die Datei, die neben der Fahrt liegt. Dieselbe Datei landet zusätzlich unter `Saved/Export`:
diesen Ordner kann TrainingPeaks oder intervals.icu direkt beobachten, ohne dass die App Zugriff auf `Saved/Rides`
braucht. Während der Fahrt sichert das Spiel die Aufzeichnung alle 15 s in dieselbe Datei mit Endung `.part`;
stürzt es ab, übernimmt der nächste Start diesen Stand als normale Fahrt samt Historienzeile — es fehlen höchstens
die letzten 15 s. Der Text wird dabei nur um den neuen Abschnitt ergänzt; die Datei selbst wird weiterhin
komplett geschrieben — bei 90 Minuten kostet das 1 ms statt 7 ms (54.8). Fahrt, `.part`, FIT und Exportkopie entstehen
als `.tmp` daneben und werden erst fertig über die Zieldatei verschoben (`WLSaveFile.h`, 98.5); übrig gebliebene
`.tmp` in `Saved/Rides` löscht der nächste Start. Messläufe mit Dev-Flags schreiben
nichts.

Zu jeder Fahrt kommt eine Zeile in `Saved/Rides/history.tsv` (Startzeit, Welt, Dauer, Strecke, Schnittleistung). Das
Hauptmenü zeigt sie unter **Fahrten**: Umfang der letzten 7 Tage, der letzten 30 Tage und insgesamt (Fahrten,
Strecke, Zeit), darunter die letzten elf Fahrten mit Datum, Welt, Dauer, Strecke und Schnittleistung. Woche und
Monat sind gerollte Fenster, keine Kalenderwoche — damit gibt es keinen Sonderfall am Monatswechsel. `-wlhistory`
öffnet die Seite direkt (Screenshots).

**Strava und TrainingPeaks — im Release abgeschaltet.** Der Strava-Upload und der TrainingPeaks-Download sprechen
die Dienste mit eigener API-App und mit den Browser-Cookies des Spielers an. Das verstößt wahrscheinlich gegen die
Nutzungsbedingungen beider Dienste; **die Funktionen dürfen deshalb nicht genutzt werden.** Der Code bleibt als
Beispiel im Projekt, ist aber aus: Strava-Zeile im Profil, Upload in „Fahrten“ und der Abruf beim Start laufen nur,
wenn die Datei `Saved/private_services` existiert (`WLSettings::PrivateServices`). Sie ist nicht im Git und nicht
im Paket. Die FIT-Datei selbst kann jeder von Hand hochladen.

Enter auf einer Fahrt lädt ihre FIT-Datei zu **Strava** hoch (`Source/Wattlands/WLStrava.h`): Das Spiel tauscht
den im Schlüsselbund liegenden Refresh-Token gegen einen Access-Token und schickt die Datei an die
Upload-Schnittstelle v3; das Ergebnis steht als Meldung im HUD. Angemeldet wird einmalig im Spiel unter
**Einstellungen → Profil → Strava** (58.3): Jeder Spieler legt dafür unter strava.com/settings/api eine eigene
API-Anwendung an (Callback-Domain `localhost`), trägt Client-ID und Secret ein und drückt „Anmelden“. Das Spiel
öffnet die Freigabeseite im Browser, nimmt Stravas Antwort auf `localhost:8721` entgegen (nur dieser Login, mit
Zufalls-`state`, höchstens fünf Minuten) und legt Client-ID, Secret, Refresh-Token und den Namen des Athleten
unter dem Service `Wattlands-Strava` im macOS-Schlüsselbund ab — nirgends im Klartext. Die Zeile zeigt danach
„verbunden als …“, „Abmelden“ löscht die Einträge wieder. Ein Terminal-Gegenstück für den Notausgang liegt nur im
privaten Repo. Ohne Anmeldung meldet der Upload, wo man sich anmeldet.
Strava verarbeitet einen Upload im Hintergrund; das Spiel fragt deshalb den Status nach (58.1: nach 1, 2, 4 und dann
alle 8 s, rund eine Minute lang) und meldet erst dann „ist online“ mit der Aktivitätsnummer, „war schon bei Strava“
(Doppel) oder Stravas eigenen Fehlertext (z. B. eine kaputte Datei). Upload- und Aktivitätsnummer stehen neben der
FIT-Datei in `<Fahrt>.strava`: Ein zweiter Enter meldet „schon hochgeladen“ statt die Fahrt noch einmal zu
schicken, eine noch offene Verarbeitung fragt er weiter nach, und die Zeile in „Fahrten“ trägt „auf Strava“.
Wer die Aktivität bei Strava löscht und die Fahrt neu hochladen will, löscht die `.strava`-Datei neben der FIT.
Lehnt Strava die Datei ab oder kennt den Upload nicht mehr, wird der Merker gelöscht, und Enter schickt sie neu.

**Strava-Abo und der Weg über die Webseite (58.4).** Seit dem 30.6.2026 verlangt Strava für eine eigene
API-Anwendung ein Strava-Abo ihres Besitzers. Ohne Abo klappt die Anmeldung, aber jeder Upload endet mit 403
„Application Inactive“; das Spiel sagt dann „deine API-App ist inaktiv“. Für diesen Fall gibt es einen zweiten
Weg über die Upload-Seite; er ist im Release abgeschaltet und nicht zur Nutzung freigegeben (Grund und
Schalter: siehe „Strava und TrainingPeaks“ oben).

**Fahrer in der Nähe** steht rechts unter der Karte: die fünf nächsten Bots mit Name, Abstand in Metern (negativ =
hinter dir) und ihrer gefahrenen Leistung in W/kg (3-s-Mittel, also auch bei Attacken und beim Warten des Leiters live), nach Abstand sortiert. Die Liste erscheint nur bei eingeschaltetem HUD (Hauptschalter an).

### 6. Release für macOS

```sh
./Scripts/package_mac.sh
```

Baut das Spiel, kocht die Startkarte und die elf Welten samt Materialien und Figuren und legt das Ergebnis nach
`Dist`: das Paket `Dist/Mac` mit der `Wattlands.app` (die Inhalte stecken im Bundle, die Workout-Bibliothek als
lose `.zwo` unter `Contents/UE/Wattlands/Workouts`), daneben
`Wattlands-start.command` (Doppelklick) und `trainer_bridge.py`, und dasselbe Paket als eine Datei zum Weitergeben,
`Dist/wattlands-<Version>-mac.zip` (Version aus `ProjectVersion` in `Config/DefaultGame.ini`, derzeit 1.2; Release-Notizen in `Docs/release-<Version>.md`).
Jedes Paket ist zugleich die Basis-Release dieser Version (`-createreleaseversion`, Daten in
`Releases/<Version>/Mac`, gegen die Welt-Paks gekocht werden, `Docs/konzept-welt-download.md`). Gibt es
`Releases/<Version>` schon, bricht das Skript ab: entweder `ProjectVersion` hochzählen oder
`./Scripts/package_mac.sh --rebuild-base` (legt die alten Daten als `Releases/<Version>.old-<Zeit>` beiseite;
Welt-Paks gegen die alte Basis müssen dann neu gebaut werden). Nach dem Cook prüft es die Staging-Manifeste
(`Scripts/world_package.py check-base`, 69.3; ersetzt die 1-GB-Untergrenze aus 98.1): jede Map aus `MapsToCook`
muss als `Wattlands/Content/Maps/<Map>.umap` drinstehen und jeder Ordner aus `DirectoriesToAlwaysCook` mit
mindestens einer Datei — ein Cook gegen liegengebliebene Release-Daten packt sonst nur die Differenz, und die App
startet ohne Welten oder geteilte Assets — und keine Datei unter `Plugins/Worlds/`, denn Download-Welten gehören
nicht in die Basis.

**Download-Welt packen** (69.3, `Docs/konzept-welt-download.md`):

```sh
./Scripts/package_world.sh <Id> [<Release>]   # Release: Basis aus Releases/<Release>, sonst ProjectVersion
./Scripts/package_world.sh --cook-only <Id>   # vorhandene Map im Plugin nur neu kochen
```

Die eingebauten Welten bleiben in der Basis; ladbar wird nur eine Welt mit Plugin unter `Plugins/Worlds/<Id>/`.
Fehlt es, legt das Skript es aus `Scripts/templates/world_plugin/` an (Anzeigename, Akzent und Freischaltstufe
danach in `world.json` eintragen, `version` bei jedem Neubau hochzählen). Dann trägt es das Plugin für den Lauf in
`Wattlands.uproject` ein und setzt `ExplicitlyLoaded` auf `false` (`world_package.py cook-mode on`, gezielte
Textersetzung; eine Falle nimmt beides auch nach einem Fehler oder Strg-C/`SIGTERM`/`SIGHUP` zurück), baut die Map mit `build_maps.py` (Builder
mit dem Namen der Id; `map_path()` legt sie als `/<Id>/Maps/<Id>` ins Plugin, sobald `Plugins/Worlds/<Id>/<Id>.uplugin`
existiert; Log `Saved/Logs/package_world-<Id>-map.log`), kocht sie als DLC gegen `Releases/<Release>/Mac`
(`-DLCName=<Id> -BasedOnReleaseVersion=<Release>`, Staging in `Plugins/Worlds/<Id>/Saved/StagedBuilds`) und
legt den Pak-Satz `<Id>Wattlands-Mac.{pak,ucas,utoc}` nach `Dist/Worlds/<Id>/<version>/`. Daneben schreibt
`world_package.py dist` die `world.json`: das Manifest des Plugins, `baseRelease` = die Basis des Cooks, dazu
`files` mit `name`, `size` und `sha256` je Datei; liegt dort schon dieselbe Version gegen eine andere Basis, bricht
es ab (`version` hochzählen). Voraussetzungen: `Content/`, ein aktueller Editor-Build (`check.sh --fast`) und
`Releases/<Release>/Mac/AssetRegistry.bin` aus `package_mac.sh` (`WL_RELEASES=<Ordner>` liest sie aus
`<Ordner>/<Release>/Mac`). Die Basis muss jedes Asset haben, auf das die Welt verweist: ist `Content/` seither
gewachsen, scheitert der Cook mit „Uncooked … content … is being referenced by DLC“ — dann erst eine neue Basis
packen. Ein voller Lauf von `build_maps.py` (`build_all.sh`) überspringt Welten mit Plugin
(`WL maps: <Id> skipped, download world`). Eine Id wie eine eingebaute Welt taugt nur zum Test, das Spiel
ignoriert den Download; reservierte Mount-Punkte (`Game`, `Engine` …) lehnt das Skript ab. Das Weltbild
(`/<Id>/WorldShot`) macht das Skript noch nicht.

**Download-Welten im Spiel** (69.4, `UWLWorldStore` in `WLWorldStore.h`): Der Relay bietet die Pak-Sätze an,
die in seinem Weltordner liegen (`--worlds=<Ordner>`, Aufbau wie `Dist/Worlds`: `<Id>/<version>/` mit Pak-Satz und
`world.json`; ohne die Option `Server/data/worlds`). `GET /worlds` liefert `{"worlds": [<world.json>, …]}` mit jeder
Version, deren Dateien in der genannten Größe vorhanden sind; `GET /worlds/<Id>/<version>/<Datei>` liefert
`world.json` oder eine darin genannte Datei, in 256-kB-Stücken (nie ganz im Speicher), sonst 404 — Pfadteile
nur nach Muster (kein `/`, kein `..`, kein `%`), kein Symlink aus dem Ordner hinaus. Das Spiel holt den Index über
die HTTP-Adresse des Relays (`-wlserver`/`-wlhttp`) und nur über TLS oder Loopback, denn er trägt die `sha256`,
gegen die jede Datei geprüft wird; die Dateien selbst dürfen dann unverschlüsselt kommen. Je Welt nimmt der Store
die neueste Version, deren `baseRelease` gleich `ProjectVersion` des laufenden Spiels ist; gibt es nur andere,
ist der Zustand `NeedsUpdate` (69.5 zeigt „Update nötig“). Der Download schreibt je Datei nach
`Saved/Worlds/<Id>/<version>/<Datei>.tmp` (auf dem HTTP-Thread direkt in Datei und Hash), prüft Größe und
`sha256` und benennt erst dann um; `world.json` kommt zuletzt, ein halber Satz ist also nie installiert, ein
Fehler löscht den Versionsordner. Danach hängt der Store den Pak-Satz ein (`FCoreDelegates::MountPak`, Reihenfolge
0 unter der Basis; der Pak behält seinen gekochten Mount-Punkt `../../../`, der IoStore-Container kommt mit) und
registriert `/<Id>/` auf `Plugins/Worlds/<Id>/Content/` — die Basis kennt das Plugin nicht. Ältere Versionen
derselben Welt löscht er, außer die Welt ist gerade geladen. Beim Start hängt er alle installierten Welten der
laufenden Basis ein. Die Weltliste (`WLWorldList()`) enthält nur eingehängte Welten und wird erst zwischen zwei
Levels neu gebaut (`FWorldDelegates::OnPreWorldInitialization`), weil HUD und Fotocache Indizes in sie halten.
Ein Editor-Build hat das Pak-Dateisystem nur mit `-UsePaks`; ohne bleibt eine installierte Welt uneingehängt
(`WL store: … not mounted`), und auch mit lädt der Editor keine gekochte Map — fahrbar wird eine Download-Welt nur
im Paket (69.6). Entfernen hängt aus und löscht `Saved/Worlds/<Id>`, nicht während die Welt geladen ist. Log:
`WL store: …`; `-wlworldtest=<Id>` prüft den Weg einmal (Index, Download, Einhängen, Entfernen) und beendet das
Spiel.

Die Weltseite (69.5) zeigt unter Bühne und Streifen die Angebote des Index: je Welt eine Zeile mit Größe und
„Enter: laden“, bei einer neueren Version „Enter: Update laden“, bei fremder `baseRelease` „Update nötig · Basis …“
(gesperrt), während des Downloads „Lädt … N %“ mit einem Fortschrittsbalken im Zeilenfeld und nach einem Fehler
„fehlgeschlagen · Enter: erneut laden“. Eine in derselben Sitzung installierte Welt steht als
„installiert · Enter: laden“ da und lädt sofort; die Weltliste folgt erst mit dem Levelwechsel. Entf (auf der
Mac-Tastatur Backspace) entfernt eine installierte Download-Welt – auf der Bühne oder in einer Zeile, die der
Index als installiert führt (auch „nicht eingehängt“) –, außer sie ist gerade geladen; sie verschwindet von der
Bühne und steht sofort wieder als Angebot da, solange der Index geladen ist; die Weltliste folgt mit dem nächsten
Level. Der Store holt den
Index beim Spielstart und noch einmal beim Öffnen der Seite (nach einem Fehlstart).

Die Protokollversion 8 (86.4: Lenkwinkel zur Straße in `State` und `Snapshot`; 7 seit 98.6: Platzschlüssel statt
Konto-Token im `Hello`, Cookie in `State` und `Ping`, siehe die private Planung) sperrt ältere Clients aus — die
Fassung 1.0.2 spricht Version 4, 1.1 Version 6, 1.2 Version 7, die Fassung nach 1.2 Version 8.
Ein Relay mit Version 8 nennt abgewiesene ältere Spiele auf seiner Statusseite. Ab Version 8 nennt `POST /seat`
die Protokollversion des Relays; weicht sie ab oder fehlt sie (Relay 7), zeigt das Spiel „Server ist älter als das
Spiel“ bzw. „Spiel ist älter als der Server“ und fragt erst nach 30 s wieder (86.5), ein Relay vor 98.6 (ohne `/seat`) zeigt ebenso das erste. Spiel und Server werden zusammen umgestellt.
Die App baut in der Konfiguration *Development*: Dev-Flags wie `-wlshot=` und `-wldetail=` gelten also auch im Paket.
Zum Starten genügt ein Doppelklick auf `Wattlands.app`; wer die Brücke will, nimmt `Wattlands-start.command`.
Das Zip enthält den Ordner `Mac` mit App, Startskript und Brücke. Die App ist ad hoc signiert und nicht bei
Apple notarisiert: wer das Zip herunterlädt, bekommt beim ersten Doppelklick „… kann nicht geöffnet werden,
da der Entwickler nicht verifiziert werden kann“. Dann Rechtsklick auf die App → „Öffnen“ → „Öffnen“ (oder
einmal `xattr -dr com.apple.quarantine Wattlands.app`).
Die Version steht im Finder unter „Informationen“; die Bündel-ID ist seit 77.1 `de.wattlands.Wattlands`
(`BundleIdentifier` und `CodeSigningPrefix` in `Config/DefaultEngine.ini`, vorher der Vorgabewert
`com.YourCompany.Wattlands`). Eine neue ID ändert den Container — das Profil eines älteren Pakets bleibt im alten liegen.

Das Startskript nimmt das erste Python, das `bleak` importieren kann (System-`python3`,
sonst `Scripts/.venv/bin/python` des Repos), startet damit die Brücke und dann das Spiel; findet es keins,
startet es das Spiel mit `-wlble`, das den Trainer selbst über Bluetooth verbindet.
Das Paket läuft in Apples Sandbox; Profil, Fahrten und Logs liegen deshalb im Container
`~/Library/Containers/de.wattlands.Wattlands/Data/Library/`: Profil und Fahrten unter
`Application Support/Epic/Wattlands/Saved`, Logs unter `Logs/Wattlands`. Der Editor im Repo schreibt
dagegen in `<Repo>/Saved` — es sind zwei getrennte Profile.
Bluetooth erreicht das Paket nur mit dem Recht `com.apple.security.device.bluetooth` und einem
Nutzungstext in der `Info.plist`; beides setzt `Scripts/package_mac.sh` beim Signieren
(`Config/Mac/Wattlands.entitlements`). Fehlt es, meldet das Log `WL BLE state Bluetooth nicht verfügbar`
und das Spiel findet keinen Trainer.

Jeder Start legt die vorige Logdatei als `Wattlands-backup-<Datum>.log` ab. `Config/DefaultEngine.ini`
(`[LogFiles]`) behält höchstens 20 Sicherungen und löscht ältere als 7 Tage beim Start. Der Editor schreibt
seine Logs nach `~/Library/Logs/Unreal Engine/WattlandsEditor/`. Bei einem Absturz schreibt macOS
`~/Library/Logs/DiagnosticReports/Wattlands-<Datum>.ips`; eine Fehlermeldung sollte diese Datei und
`Wattlands.log` enthalten. Eine halb gefahrene Fahrt holt das Spiel beim nächsten Start nach
(9.5: Absturz-Stand alle 15 s).

Per Pfad geladene Assets (Materialien, Figuren) und die Welten stehen in `Config/DefaultGame.ini`, sonst kocht der
Cooker nur die Standardkarte bzw. lässt Dateien weg, die kein Asset direkt referenziert.

**Windows.** `Scripts/windows.ps1 check` (Build ohne Warnungen, Selbsttests, Automation-Tests) und
`Scripts/windows.ps1 package` (Spiel, Cook, Staging, `Dist/Windows` samt
`Dist/wattlands-<Version>-win64.zip`) sind das Gegenstück zu `check.sh` und `package_mac.sh`. Die
Anleitung mit Archiv, Engine- und Visual-Studio-Voraussetzungen, Inhaltsaufbau und den Grenzen (Bluetooth
steckt noch im Mac-Zweig, Trainer über `trainer_bridge.py`) steht in `Docs/aufbau-windows.md`; sie ist
gegen den Code geprüft, aber auf einem Windows-Rechner noch nicht durchgespielt.

## Fehlerbehebung

### Trainer

Das HUD oben links zeigt die aktive Quelle: „Trainer“, sobald Daten ankommen, sonst „Tastatur“. Beim Wechsel
der Leistungsquelle nennt auch das Spiellog sie (`WL Leistungsquelle: UDP-Brücke` oder
`Bluetooth (Gerätewahl)`); die Pfade der Logs stehen unter „Mac-Paket ohne Editor“.

| Symptom | Ursache | Abhilfe |
|---|---|---|
| HUD zeigt „Tastatur“, obwohl getreten wird | Es kommen keine Daten an: Brücke läuft nicht, Trainer schläft oder hängt an einer anderen App; nach 3 s ohne Trainerdaten übernimmt die Tastatur | Brücke starten und „Verbunden. Daten gehen an das Spiel.“ abwarten; Trainer kurz treten und in anderen Trainings-Apps oder der Hersteller-App abmelden; unter Geräte die Leistung auf „Automatisch“ oder „Aus“ lassen (ein gewähltes Leistungsgerät schaltet auf Bluetooth um), mit `-wlble` stattdessen dort suchen |
| Brücke: „Kein FTMS-Trainer gefunden“ nach 20 s | Trainer schlief, war mit einer anderen App verbunden, oder `--name` passte nicht | kurz treten, andere App trennen, einmal ohne `--name` suchen |
| Brücke bricht mit einem Bluetooth-Fehler ab | macOS hat dem Terminal den Bluetooth-Zugriff verweigert | Systemeinstellungen → Datenschutz & Sicherheit → Bluetooth → Terminal erlauben, dann Brücke neu starten |
| Brücke: `ModuleNotFoundError: No module named 'bleak'` | Es läuft ein Python ohne `bleak` | `Scripts/.venv/bin/python Scripts/trainer_bridge.py` verwenden (Einrichtung siehe oben) |
| Brücke: „Verbindung verloren.“ | Der Trainer ist eingeschlafen oder außer Reichweite; die Brücke beendet sich | Trainer wecken, Brücke neu starten; oder das Spiel mit `-wlble` selbst suchen lassen |
| Watt und Kadenz kommen an, der Widerstand ändert sich nicht | Ein reines Powermeter hat keinen Control Point; manche Trainer werten nur die Steigung aus; in ERG hält der Trainer die Zielwatt statt der Steigung | im Workout mit E auf SIM schalten; Gang (Bild auf/ab) und Trainer-Schwierigkeit prüfen; nur eine App darf den Trainer halten |
| Brücke: „Trainer lehnt Befehl 0x.. ab“ | Die Firmware kennt diesen FTMS-Befehl nicht | im Workout ERG probieren; bleibt es dabei, lässt sich der Trainer nicht steuern |
| „Address already in use“ beim Brückenstart | Es läuft schon eine Brücke auf Port 47811 | nur eine Brücke gleichzeitig: `trainer_bridge.py` und `ant_bridge.py` nicht parallel, und mit `-wlble` gar keine |

### Start, Build und Bildrate

| Symptom | Ursache | Abhilfe |
|---|---|---|
| Das Spiel startet nicht, das Log nennt Metal | Die Metal Toolchain fehlt | `xcodebuild -downloadComponent MetalToolchain` |
| `Build.sh` bricht ab oder es entsteht `libUnrealEditor-Wattlands-0001.dylib` | Der Editor läuft und hält das Modul | Editor schließen und neu bauen |
| Der erste Start dauert mehrere Minuten | Shader werden kompiliert | einmal abwarten; danach kommt der Shader-Cache |
| Log: „WL Budget verfehlt“ (nur in Messläufen mit `-wlshot`) | Die Detailstufe ist für die Szene zu hoch | im Pausenmenü (M) unter Grafik eine Stufe tiefer; Zielwerte und Messungen stehen in Abschnitt 3 |
| Im Paket fehlen Profil, Fahrten oder Logs an der erwarteten Stelle | Das Paket läuft in der Sandbox | im Container `~/Library/Containers/de.wattlands.Wattlands/Data/Library/` nachsehen |

## Inhalte bauen (headless)

Modelle und Maps entstehen per Skript, nicht per Hand im Editor:

```sh
./Scripts/build_all.sh                # alles
./Scripts/build_all.sh shots          # zusätzlich je ein Screenshot pro Strecke
WL_MAPS=City ./Scripts/build_all.sh   # nur die Stadt neu bauen (Komma-Liste möglich)
```

### Requisiten im Gelände: Runtime Virtual Textures (94.3)

Zwei Runtime Virtual Textures nehmen auf, was der Boden zeigt: `/Game/Materials/RVT_Ground` (Grundfarbe) und
`RVT_Height` (Welthöhe), angelegt in `setup_materials.py`. Hinein schreiben `M_Ground`, `M_Road`, `M_Trail*`,
`M_Shoulder_*` und `M_Stone_Slabs`; Mauerwerk und Holzbohlen bleiben draußen, sonst stünde ihre Oberkante
statt des Bodens darunter in der Textur. Jede Landschaftskarte bekommt beim Bau zwei
`RuntimeVirtualTextureVolume`-Aktoren über den Landscape-Grenzen (`build_maps.py`, `ground_rvt()`).

In die Seite hineinwachsen die Requisiten: `M_Gltf` (alle importierten Modelle, Bäume, Häuser), `M_Foliage`
(Gras, Blätter, Sträucher) und die drei Materialien für Mauerwerk und Planken lesen beide Texturen und
mischen ihre Grundfarbe im unteren Band in den Untergrund, in dem das Stück steht: `RVTBlendCm` = 25 cm,
`RVTBlendStrength` = 0,6, ab `RVTFadeM` = 250 m läuft die Mischung aus (dort sind die Seiten nicht mehr
resident). Die Maske ist die Höhendifferenz zwischen Pixel und Gelände unter ihm, deshalb wirkt sie je
Instanz eines instanzierten Meshes, ohne die Objekt-Bounds zu kennen. `RVTBlendStrength` = 0 schaltet die
Mischung ab; für Karten ohne Landscape (Station) setzt C++ `MPC_RVT.Blend` auf 0, sonst läge der Deck bei
Z ≈ 0 im Band und die Felsen würden gegen die schwarze Fallback-Farbe der Textur gemischt.

Was die Textur **nicht** leistet: ein flacher Übergang von Fahrbahn zu Bankett — dort liegen beide auf
derselben Höhe, und die Maske misst nur Höhe. Gemischt wird die Grundfarbe, nicht die Normale.

Regel für den Seiten-Graph: nichts darf von der Kamera abhängen — die Seiten werden aus einer synthetischen
Kamera je Seite gerendert, ein Kameraabstand würde jeder Seite eine andere Farbe geben und Nähte hinterlassen.
Der Ferneffekt von `M_Ground` (`FarStartM`) bleibt deshalb draußen; im Hauptdurchgang läuft er unverändert.
`RVT_Ground` folgt Jahreszeit und Wetter (`continuous_update`), `RVT_Height` wird einmal aufgenommen.
Kosten in den Alpen (1600×900, Detailgrad 4, `-wlperf=5`, Median aus acht Proben): 38,6 statt 37,9 fps,
GPU 25,0 statt 25,7 ms — innerhalb des Rauschens.

### Megascans über Fab (94.2)

Die Straßendecals (Flicken, Risse, Ölflecken, Graffiti, Laub, Schnee) kommen von Fab, sind dort derzeit
gratis und stehen unter der **Fab Standard License**: Nutzung und Auslieferung im Spiel erlaubt, Weitergabe
der Rohdateien nicht. Sie lassen sich nicht herunterladen wie die CC0-Pakete — der Weg ist Handarbeit:

1. Auf <https://www.fab.com/category/decal> ein Decal auswählen (Kategorien „Concrete Damage“, „Asphalt
   Damage“, „Graffiti“, „Road Lines“, „Manhole Covers“, „Stains“, „Snow“ passen zu den Welten).
2. **Auflösung 2K** wählen, Dateityp **PNG** (TGA geht auch). 4K lohnt nur für ein, zwei Decals, die im Bild
   groß sind — 20 Decals in 4K kosten sonst über ein GB Grafikspeicher.
3. Herunterladen. Fab liefert ein ZIP, darin je Kanal eine Bilddatei:
   `…_BaseColor.png` (oder `…_Albedo.png`), `…_Normal.png`, `…_Roughness.png`, meist `…_Opacity.png`.
   `_AO`, `_Displacement`, `_Metalness`, `_Cavity` werden ignoriert.
   Der heutige Fab-Download (Format glTF, Dateiname `…_2k_ue_mid.zip`, 94.4) packt die Kanäle stattdessen:
   `T_<id>_2K_B-O.png` (Grundfarbe, Opazität im Alphakanal), `T_<id>_2K_N.png` (Normal, OpenGL wie jedes
   glTF) und `T_<id>_2K_ORM.png`, aus dessen Grünkanal das Skript `<Name>_Roughness.png` schreibt. glTF,
   `.bin` und `.json` daneben bleiben ungenutzt.
4. Das ZIP **unverändert** nach `RawAssets/Fab/` legen — oder dort entpacken; beides geht. Der Name des ZIPs
   bzw. des Ordners ist die Asset-Id im Spiel, also sprechend lassen (`AsphaltDamage01`). Ein ZIP wird nur
   einmal entpackt; wer es durch eine neuere Fassung ersetzt, löscht vorher den gleichnamigen Ordner.
5. `./Scripts/build_all.sh` ruft `Scripts/prepare_fab_assets.py` von selbst auf; einzeln geht es auch
   (`python3 Scripts/prepare_fab_assets.py`). Es entpackt die ZIPs in eigene Ordner, ordnet die Kanäle über
   die Dateinamen zu und schreibt `RawAssets/Fab/fab.json`. Fehlt eine Opazität, nimmt es den Alphakanal der
   Grundfarbe; fehlt beides, meldet es das Decal als übersprungen. **Pflicht sind nur Grundfarbe und
   Opazität**, Normal und Rauheit dürfen fehlen. Liegt ein bereits entpackter Ordner mit Unterordner je
   Auflösung vor (`Foo/2K/…`), wird eine Ebene tiefer gesucht. Zum Schluss steht dort
   `WL fab: N decal(s) in …`.
6. Weiter im selben Lauf (oder nur die Welten: `WL_MAPS=City ./Scripts/build_all.sh`). `import_assets.py`
   legt die Texturen nach `/Game/Fab/Decals/<Id>`, `setup_materials.py` baut `M_Decal` und je Download eine
   Instanz `MI_Decal_<Id>`.
   Normalen werden wie die Poly-Haven-Scans als OpenGL (Y+) behandelt und beim Import geflippt; sollte ein
   Decal nach dem ersten Download ein umgekehrtes Relief zeigen, ist es eine DirectX-Normal — dann in
   `fix_textures` das `flip_green_channel` für `_Normal`-Dateien abschalten.
7. Im Spiel setzt `AWLRoad::AddDecals` alle 35 m ein zufälliges der vorhandenen Decals auf Fahrbahn und Rand
   (Log `WL road decals: N from M material(s)`), in allen Straßenwelten außer der Station. Ohne Downloads
   passiert nichts, die Welten bleiben, wie sie sind; ein Decal, das aus dem Ordner verschwindet, verliert
   beim nächsten Materiallauf seine Instanz.

**Alpenwiese aus Megascans-Pflanzen (94.5).** Die Pflanzen-ZIPs (Fab, Format glTF, `…_ue_mid.zip`) liegen in
`RawAssets/FabPlants/`, nicht in `RawAssets/Fab/` — dort hielte das Decal-Skript jede Pflanze für ein Decal.
`prepare_fab_assets.py` entpackt sie mit ihren Unterordnern nach `<Name ohne _ue_mid>/`; ein ZIP ohne
`standard/*_nonUE.gltf` ist keine Megascans-Pflanze und wird übersprungen (`WL fab plants: …`).
`import_assets.py` importiert das glTF ohne Unreals eigene Materialvorgabe (maskiert, Grundfarbe mit Alpha)
nach `/Game/Fab/Plants/<Name>`, `setup_materials.py` hängt die Materialien an `M_Foliage` mit
`MaskFromAlpha` und schaltet Nanite ein. `build_maps.py` nimmt in Alpen, Stelvio und Sella über `fab_plant()`
ausgewählte Varianten (die Pakete mischen Büschel mit ein paar tausend Dreiecken und Büsche mit 800 000):
hohe Büschel von Tundra-, Wiesen- und Knäuelgras in der Grasschicht, Knäuelgras und Krötenbinse, Kriechweide und
Pfaffenhütchen, Klatschmohn. Die Abstände entlang der Straße bleiben, also auch die Instanzzahl; die Gras- und
Kräuterschicht rückt aber in einen 6- bzw. 8-m-Streifen an der Straße statt 20 bzw. 15 m — mit einem Büschel je
16 m² las sich der Rand als kahler Rasen, das alte Gras genauso wie das neue. Niedriges Gras (Tundra- und
Wildgras unter 0,5 m) wurde gerendert, hatte aber den Farbton des Grasfotos am Boden und war im Bild nicht zu
unterscheiden; deshalb nur die hohen Büschel. Grasschicht und Wiese fallen je für sich auf Poly Haven zurück,
wenn eine ihrer Pflanzen fehlt. Die Pflanzen-Materialien mischen sich nicht in den Untergrund
(`RVTBlendStrength` 0), und ihre Grundfarbe hält die Alpha-Deckung über die Mip-Stufen, sonst verschwinden die
schmalen Halme wenige Meter vor der Kamera.
Messung (1600×900, Detailgrad 4, Sommer, `-wlperf=5`, Mittel aus vier Proben nach dem Start), vorher → nachher:
Alpen 40,1 → 38,8 fps, Stelvio 28,5 → 30,3 fps, Sella 48,0 → 45,8 fps. Ein Büschel je 0,35 m statt 0,8 m
kostete in den Alpen 5,5 % und las sich noch immer dünn; eine dichte Wiese braucht Gras, das nur um die Kamera
gestreut wird.
Verwendet werden die Pakete „Tundra Grass“, „Rough Meadow Grass“, „Cocksfoot Grass“, „Toad Rush“, „Downy Willow“,
„European Spindle“ und „Field Poppy“; „Wild Grass“ liegt mit im Ordner, wird importiert, aber nicht gestreut.

Einzelschritte in `Scripts/`: `fetch_assets.py` → `make_ads.py` → `make_placards.py` → `make_rider_textures.py` → `make_bike_textures.py` →
`make_sketchfab_models.py` (87.8, nur wenn `RawAssets/Sketchfab/` das von Hand geladene Sketchfab-Paket enthält) →
`make_sketchfab_cars.py` (87.9, nur die dort von Hand geladenen Auto-Zips) →
`make_sketchfab_people.py` (87.10, nur die dort von Hand geladenen Leute) →
`import_assets.py` → `setup_materials.py` → `build_maps.py` → `worldshots.sh` → `import_worldshots.py`.
Die Fotos der Welten im Streckenmenü (55.1) brauchen die fertigen Maps: `Scripts/worldshots.sh` nimmt je Welt
ein 4K-Bild ohne Fahrer und ohne HUD auf (`-wlpostcard`, `RawAssets/WorldShots/<Welt>.png`), Ort und Blick je
Welt stehen in der Tabelle am Anfang des Skripts; `import_worldshots.py` verkleinert sie auf 1024 × 576 und legt
sie nach `/Game/WorldShots`. `build_all.sh` nimmt nur die Bilder auf, die fehlen und deren Map gebaut ist — neue
Bilder nach einer Änderung an einer Welt: `WL_WORLDS="Coast" ./Scripts/worldshots.sh`, dann der Import.
Fahrradmodelle baut `Scripts/make_bike_models.py` in Blender (headless, siehe `Docs/modelle-erzeugen.md`);
die `.glb` landen in `RawAssets/Models/Bikes/`, die Fahrerfigur aus `Scripts/make_rider_model.py` in
`RawAssets/Models/Rider/` (`rider_{male,female}_{low,mid,high}.glb`, ohne sie fährt das Rad leer); der Fahrer braucht Blender und das
CC0-Bündel „Human Base Meshes“ (49 MB, `RawAssets/HumanBaseMeshes/`, das Skript lädt es beim ersten Lauf).
Das Skript baut alle sieben Typen (`--type bmx` nur einen, `--render Saved/BikePreviews` schreibt die Vorschauen);
`import_assets.py` importiert jedes vorhandene `bike_*_{frame,steered,rear_wheel,front_wheel,crank}.glb` und hängt
`..._lod1.glb` (mid) und `..._lod2.glb` (low) als LODs an (41.1: high bis 5 m, mid bis 15 m, low dahinter).
Die Straßenfiguren (Phase 42) baut `Scripts/make_people_models.py` aus demselben CC0-Bündel wie den Fahrer:
männlich und weiblich in sechs Posen (stehen, winken, jubeln, gehen, ein Schild halten, seit 96.3 das Schild über
dem Kopf), Straßenkleidung als
Materialzonen, je zwei Detailstufen nach `RawAssets/Models/People/people_<figur>_<pose>_<stufe>.glb` (nah
höchstens 6 400 Dreiecke, fern 1 600, `--render DIR` schreibt Vorschauen aller Posen). Jede Figur trägt drei
Kopfaufsätze im selben Mesh — Kappe mit Schirm, Mütze mit Umschlag, lange Haare —, die das Spiel je Instanz
zulost; der Materialplatz `Person_Cap` blendet die beiden nicht gewählten aus (Vertexfarbe `Wear` gegen
Instanzwert). `--anim` baut dazu je Figur dieselbe Gestalt mit Skelett und zwölf Schleifen (winken, jubeln,
klatschen, reden, gehen, ein Schild halten, zeigen, Fauststoß, federn, seit 96.2 warten und Ausschau halten, seit
96.3 das Schild hochreißen) nach
`RawAssets/Models/People/people_<figur>_anim.glb`, die das Spiel den Zuschauern nahe am Fahrer vorspielt. Seit 96.2
ist jede Schleife eine Phrase von 4 s: Die Stehschleifen heben die Geste aus der Stehpose, spielen sie und lassen sie
wieder sinken; ihr erstes Bild ist genau die Stehpose und von 0,84 bis zum Ende ruhen sie ganz. Darunter läuft in
allen dieselbe Körperschicht — Gewicht erst auf das eine, dann auf das andere Bein, mit Hüfte und lockerem Knie, zwei
Atemzüge, die Schultern heben sich mit —, je Figur über `crc32` des Namens unterschiedlich stark; sie steht bei
0,42–0,5 und ab 0,84 still. Das Spiel startet eine Figur dort, wo die Schleife ihre gebackene Pose zeigt
(`WLCrowd::StartPhase`, im Skript `REST`, `ARMS_UP`, `LISTEN`): stehend gebackene in der Ruhe (0,86–0,99), winkend
oder jubelnd gebackene bei einem Nulldurchgang ihres 2-Hz-Schwungs (0,375 + n/16), Gehende auf dem gebackenen Schritt
(linkes Bein vorn), Schildhalter beim Nulldurchgang ihres Wiegens; ein redendes Paar spricht abwechselnd — reden
spricht in der ersten Hälfte und hört dann zu, der zweite Partner startet bei 0,43–0,49. Welche Schleife ein
stehender Zuschauer spielt, lost `WLCrowd::StandLoop` aus dem Hash seines Platzes (warten 30 %, klatschen 20 %, Ausschau 15 %, winken und zeigen je 10 %, Fauststoß 8 %,
federn 7 %), ohne den Zufallsstrom und damit das Layout anzufassen. Gehen sind vier Schritte je Schleife.
Seit 96.4 reagieren die stehenden Figuren im Pool auf den Fahrer (`WLCrowd::ReactLoop`, Abstand längs seiner
Fahrtrichtung): von 25 m vor bis 6 m hinter ihm wechseln drei von vier in eine laute Geste (Rundkurs: jubeln,
Fauststoß, federn, winken; Anstieg: jubeln, winken, klatschen, Fauststoß) und ein Schild vor der Brust geht hoch,
bis 20 m dahinter klatscht die Hälfte, weiter als 25 m voraus hält ein Drittel Ausschau. Gewechselt wird nur an
der Naht, wenn die Schleife durch ihr gemeinsames Ruhebild läuft (mit derselben Abspielrate), eine Reaktion kommt
also bis zu einer Schleife spät. Dazu drehen sie sich dem Fahrer bis ±35° zu (höchstens 120°/s), ausgeblendet mit
derselben Rampe wie der Gang (`CrowdWalkFade`), damit am Rand des Pools nichts springt; wie ein Gehender gibt der
Pool eine gedrehte Figur erst zurück, wenn sie wieder in ihrer gebackenen Richtung steht. Die Karte dreht mit.
Redende Paare und Gehende (auch die quer über die Straße) bleiben, wie sie sind. Die 5-s-Zeile zählt die Wechsel mit:
`WL crowd: n taken, n re-taken, n switched in 5 s`.
`Scripts/people_lods_check.py` prüft Dreiecksbudget, Materialplätze, UVs, Standfläche, die drei Kopfcodes und
dass sich Jubel- und Gehpose von der Stehpose unterscheiden — bei jeder Skelettfigur (`people_*_anim.glb`, auch die
Sketchfab-Leute), dass jede Schleife 4 s dauert, ihren Anfang wieder trifft, sich wirklich bewegt, elf
unterscheidbare Bewegungen entstehen, die Stehschleifen mit demselben Bild beginnen und die Griffpunkte `ik_grip_l/r`
exportiert sind. Beim Bauen selbst prüft `make_people_models.py` je Schleife den Abstand der Hände zur Rumpfachse
(> 10 cm), bei den Stehschleifen Bild 0, die Ruhe ab 0,86 und bei reden 0,43–0,49 gegen die Stehpose je Knochen,
bei winken und jubeln Hände und Kopf an den `ARMS_UP`-Startpunkten gegen die gebackene Pose (< 8 cm), außer beim
Gehen die Füße (höchstens 3 cm Abheben, 1,5 cm Einsinken, 1,5 cm Höhenunterschied, 2 cm Rutschen) und die Gesten
mitten in der Phrase (Klatschen öffnet 0,22–0,4 m, Handflächen, Hand an der Stirn bei „peer“ mit dem Unterarm über
den Augen — die Öffnung des Klatschens und die Winkel von „peer“ sucht das Skript je Figur, weil die
Sketchfab-Skelette kürzere Arme haben); Schleifen keyen nur Rotationen, ein
echter Sprung wäre eine Becken-Translation. `import_assets.py` legt die nahe Datei nach `/Game/People`, die ferne
als zweite Stufe hinein und die Skelettfigur mit ihren elf Animationen daneben.
Seit 87.10 stehen statt der beiden eigenen Figuren neun Low-Poly-Leute von Sketchfab (CC BY 4.0, Zips und ein GLB
von Hand nach `RawAssets/Sketchfab/`, Liste `PEOPLE` in `Scripts/make_sketchfab_people.py`). Jedes Paket hat ein
anderes Skelett; das Skript setzt jede Figur auf das Skelett der eigenen Straßenfiguren um: Es richtet sie nach
Kopf und Füßen auf (die Dateien liegen auf dem Rücken oder auf dem Kopf), dreht Arme und Beine in die Ruhehaltung
des Grundkörpers, baut das Skelett auf den Gelenken der Figur (`make_rider_model.build_rig`) und benennt die
Gewichte des Pakets auf dessen Knochen um (Finger, Gesicht und Hilfsknochen gehen an den nächsten übernommenen
Vorfahren, die Hand trägt also die Finger). Danach laufen Posen, Schleifen, ihre Prüfungen und der Export von
`make_people_models.py` unverändert; die eigenen Animationen der Pakete fallen weg. Nah ist das Original
(2 000–3 500 Dreiecke), fern auf 1 100 ausgedünnt. Die Materialplätze behalten das Aussehen des Pakets:
`Atlas_<Textur>` (Textur in `/Game/People/Textures`, Paletten bis 64 px ungefiltert und ohne Mipmaps) oder
`Color_RRGGBB`; das Spiel legt `M_PersonAtlas` mit Textur bzw. Farbe darauf, mit demselben Hüpfen und derselben
Helligkeitsstreuung. Fehlt eine der neun Figuren, stehen die eigenen beiden (Log
`WL spectators: Sketchfab figures incomplete (...), own figures`); `import_assets.py` löscht dazu Figuren, deren
Datei weg ist. Die Kopfaufsätze gibt es bei den Sketchfab-Leuten nicht.
Die Lianen des Dschungels und das Blatt des Partikels aus 43.6 (seit 82.4 nicht mehr im Spiel) zeichnet
`Scripts/make_jungle_models.py` in Blender (`blender -b --python Scripts/make_jungle_models.py -- --out
RawAssets/Models/Jungle`, `-- --selftest` prüft Dreiecke, Höhe und Determinismus, fürs Blatt Länge, Breite
und Determinismus) nach `RawAssets/Models/Jungle/liana.glb` und `leaf.glb`; `import_assets.py` legt beide
nach `/Game/Jungle`.
Die Autos lädt `fetch_assets.py` als FBX nach `RawAssets/Vehicles/`; `Scripts/make_car_models.py` macht in Blender
daraus je Fahrzeug ein `.glb` in `RawAssets/Models/Vehicles/` (Karosserie und Räder in einem Mesh, Front nach +X,
Maßstab 0,85, Materialplätze mit festen Namen; jedes Fahrzeug wird auf Maße und Plätze geprüft), `build_all.sh` ruft es auf,
wenn `blender` im Pfad liegt; `import_assets.py` legt sie nach `/Game/Vehicles`. Ohne sie fahren und parken keine Autos.
Seit 87.9 macht `Scripts/make_sketchfab_cars.py` ebenso je Fahrzeug ein GLB (unskaliert, schon in Metern mit Front nach +X) aus neun Low-Poly-Fahrzeugen von Daniel Zhabotinsky (Sketchfab,
CC BY 4.0, als Zip von Hand nach `RawAssets/Sketchfab/` zu laden; fehlende Zips überspringt es): `vehicle_sf_<name>.glb`
ohne Innenraum, Kennzeichen und Embleme, Plätze `Paint`, `Window` und `Atlas_<Textur>`; die Atlanten liegen inhaltsgleich
nur einmal in `RawAssets/Models/Vehicles/Textures` und kommen nach `/Game/Vehicles/Textures`. `import_assets.py` importiert
die Sketchfab-Autos bei jedem Lauf neu.
`make_ads.py` zeichnet die Werbetextur mit Pillow, `make_placards.py` (96.3) den Schilderatlas der Zuschauer,
`make_rider_textures.py` die Stoff-, Trikotdruck- und Hauttexturen
des Fahrers, `make_bike_textures.py` die Lack-, Carbon-, Felgen-, Reifen- und Satteltexturen des Rades (47.1)
(Homebrew-Python hat Pillow und numpy; sonst `python3 -m pip install pillow numpy` in denselben
Interpreter), `build_all.sh` ruft die drei vor dem Import auf.
Jeder Editor-Schritt läuft in einem eigenen Prozess (der glTF-Import ist asynchron).
Der erste Import dauert lange: Die Bäume haben Millionen Polygone und werden zu Nanite-Meshes.
Die Strecken (Seed, Länge, Hügel, Fluss, Deko pro Abschnitt) stehen in `Scripts/build_maps.py`.
Dschungel: 8,4 km Runde mit Fluss, Tempelruine, Bachbrücke und Tunnel; drei Nebenwege als Waldwege (0,6–0,8, dazu
0,44–0,54 vor der Brücke und 0,84–0,96 hinter dem Tunnel) ergeben ihre Routen samt Zielen und Touren. Die Flussstrecke 0,08–0,42 bleibt frei.
Alpen (`pass_road`): Statt der Hügelrunde führt eine Passstraße in 23 Kehren 960 Hm mit 8 % auf einen Berg in der Mitte
und auf der Spiegelseite wieder hinunter, ein kurzer Talweg schließt die Runde (25,9 km; bei anderer Höhe/Steigung kann er hinter dem Berg herum führen, das Log warnt). Das Gelände bekommt dasselbe
Radius-Höhen-Profil wie die Straße, so liegen die Schenkel am Hang. Schnee ab `SnowStartM` (M_Ground), Nadelwald aus Poly Haven. Am Talweg (Anteil 0,94–1,0) läuft seit 87.5 eine Holzmasten-Leitung rechts der Straße (`power_line()` in `build_maps.py`: Masten aus `modular_electricity_poles` alle 40 m, 8,4 m hoch, Scatter-Flag `one_side`; Verteilerkästen `utility_box_01/02` am Rand). Seit 87.7 weiden fünf Herden (Kühe, Bullen, Hirsche) auf den sonnigen Wiesen neben der Straße bei km 0,2, 1,3 und 2,6 am Anstieg und bei km 24,5 und 25,1 im Tal (Anteile 0,006–0,97 der Runde, 24–34 m neben der Straße): `place_pastures()` setzt vor dem Streuen `Clearings` um jede Herde, stellt die Tiere dann auf einer Sonnenblumen-Spirale auf den Boden und lässt sie aus der `Eating`- bzw. `Idle`-Schleife des Quaternius-Packs kauen (`Scripts/import_animals.py`; das GLB bringt eine 100-fache Armature-Skalierung und einen großen Wurzel-Transform in der Animation mit, deshalb 2,0e-5 bis 3,5e-5 und je Tier eine gemessene Hubhöhe von 1,1–1,6 m, die die Hufe auf den Boden bringt).
Küste (`sea_clearance_m`): Meer in +X mit Wasserspiegel bei Z = 0, die Strecke wird angehoben, bis ihr tiefster Punkt
`sea_clearance_m` darüber liegt. Die Wasserlinie folgt der Außenkante der Runde (mindestens `coast_offset_m`, dazu Landzungen)
und umfließt ihre Enden als Kap; `loop_aspect` 0,45 staucht die Runde, damit eine lange Seite an der Küste liegt.
Abschnittsweise Strand (Sand per `SnowSign` −1 unterhalb von 1,5 m) oder Klippe; Leitplanken entstehen dort automatisch.
Zwei Dörfer aus verputzten Würfeln mit Fensterläden (`WindowAmount` in `M_Facade`), kleine Laubbäume, Jacarandas und
Macchia; vor der Küste liegen Fahrwasser-Tonnen (`lateral_sea_marker`, `sea_mark`, 87.4) paarweise 40 m vor dem Ufer, je ein Paar an den Abschnitten der Segelschiffe. Runde 11,3 km/31 Hm; zwei Nebenwege biegen nach innen ins Hinterland (negative Auslenkung, damit sie nicht
ins Meer laufen) und ergeben die Routen „Nebenweg 1“ (10,8 km) und „Nebenweg 2“ (11,4 km); ein dritter Weg führt
als „Hinterland-Runde“ (12,7 km/120 Hm) zu einer Runde hinter der Küstenstraße, die er einmal ganz umfährt, und
zurück. Der Ring bleibt dicht an der Küste, weil die Berge 250 m landeinwärts beginnen und ein größerer Ring sonst
zu einer Steigung von über 20 % würde. Die Touren „Nebenweg 1 und Hinterland-Runde“ (12,2 km/218 Hm) und
„Hinterland-Runde und Nebenweg 2“ (12,3 km/304 Hm) fahren beide Orte nacheinander an.
Wüste (`mountain_start_m` 350): Dünenzüge aus 14 m hohen Rippen im Abstand von 140 m, dazwischen die Karoo-Scans von
Poly Haven (87.3): Sandsteinbrocken, einzeln stehende Köcherbäume, trockener Rooibos und niedrige
Sukkulenten, dazu ein Feld großer Brocken am Horizont; das Gelände hebt erst ab 350 m Abstand Berge an (näher wären es
runde Hügel statt Tafelberge), große `mountainside`-Felsen stehen ab 600 m als Kulisse dahinter. Drei Oasen liegen
50–62 m neben der Strecke: ein flaches Becken 2,5 m unter der Straße, darin ein Teich und ein Ring breitkroniger
Bäume. Hohe Sonne, heller Sand und staubiger Dunst am Horizont, eigene Streuung mit Gestrüpp und Geiern;
`MI_Ground_Desert` mischt hellen Sand, orangefarbene Sandsteinplatten und roten Fels. Runde 11,4 km/46 Hm mit den
Segmenten „Wüsten-Sprint“ und „Mesa-KOM“; zwei Nebenwege durchs Hinterland ergeben „Nebenweg 1“ (11,5 km) und
„Nebenweg 2“ (11,6 km).
Eis: Schnee und Nadelwald, gefrorene Seen statt Meer (`water_material` `M_Ice`, Wasserspiegel 3 m unter der Straße, Küste
60 m abgerückt), `MI_Ground_Ice` als Grundmaterial. Runde 16 km mit „Eis-Sprint“ und „Gletscher-KOM“; zwei Nebenwege.
Neon (`neon_world`): Stadt bei Nacht, die Uhr startet um 22 Uhr (Morgen/Mittag/Nacht aus dem Menü gewinnen weiterhin),
`M_Neon` leuchtet unlit in vier Farben an Fassaden, Bodenstreifen und Bögen über der Straße.
Auch Rahmen, Felgen, Trikot und Helm des Fahrers sowie gestrichelte Streifen an beiden Straßenrändern leuchten:
`M_Color` und `M_Jersey` tragen dafür die Parameter `Glow` und `GlowTint`, die außerhalb der Neon-Welt auf 0 bleiben,
damit die fast schwarzen Teile in einer Neonfarbe statt in Schwarz glühen. Runde 18 km, zwei Nebenwege.
Spielbrett (`board_loop`, `board_fields`): Die Runde ist ein abgerundetes Quadrat (Superellipse), auf dem 40 Felder in
Farbbändern liegen; Eckfelder tragen goldene Markierungen, Häuser und Hotels stehen hinter dem Bürgersteig, in der Mitte
würfeln zwei Würfel und vier Spielfiguren. Eigenes Design ohne Hasbro-Marken, weil Monopoly eine geschützte Marke ist.
Runde 8,9 km (eine Runde, ohne Nebenwege).
Dörfer (`build_villages`): Die Runde führt durch offenes Ackerland, an drei Stellen zweigt ein Ring in ein Dorf ab
(Dorfrunde, Mühlenrunde, Bergrunde); der Ring wird einmal ganz umfahren, dann geht es zurück auf die Runde. Anders
als in den übrigen Welten streut `scatter_branches` Häuser und Bäume auch entlang der Nebenwege, damit die Dörfer
nicht kahl sind. Zwischen den Dörfern (0,14–0,36 und 0,64–0,78) steht dieselbe Strommast-Leitung wie im Alpental (87.5). Seit 87.7 weiden drei Herden (Kühe, Pferde, Esel, Alpakas) in den Feldern bei 0,05, 0,32 und 0,70 der Runde (`place_pastures()` wie in den Alpen). Runde 12,6 km/45 Hm; die Touren „Dorfrunde und Mühlenrunde“ (14,5 km/100 Hm) und „Mühlenrunde und
Bergrunde“ (14,9 km/105 Hm) fahren zwei Dörfer nacheinander an, „Erkunden“ (20,6 km/142 Hm) alle drei.
Enge Kurven (Stelvio und Sella): Die Aufzeichnungen schneiden ihre Kehren, deren Schenkel liegen dort nur 5–8 m
auseinander, und eine Kehre kann nicht enger sein als ihre Schenkel — das 6,5-m-Band knickte in 2 m engen Haken.
`gpx_route.py` und `gpx_loop.py` drücken deshalb die Schenkel jeder Kehre auf 13 m auseinander (`spread_legs`),
runden danach jede Ecke und brechen ab, wenn die fertige Linie irgendwo enger als 5 m biegt oder zwei ihrer
Abschnitte sich auf weniger als 8 m nähern oder kreuzen (`check_bends`, `MIN_BEND_M`, `LEG_GAP_M`, mit der Liste der
Kilometer). Der Stelvio-Anstieg wird dadurch 0,3 km kürzer (25,0 statt 25,3 km) und an der steilsten Stelle
etwas steiler (12,3 % auf 50 m bei km 9,2); die Sella-Runde verschiebt sich um höchstens 21 m, die Kilometer am
Pordoi in `build_maps.py` sind entsprechend um 20 m nachgezogen. `check_placement.py` misst den Radius noch einmal auf der gebauten
Spline und meldet unter 4 m einen Fehler; am Stelvio nur auf dem Weg hinauf, die Wende am Gipfel zählt nicht.
Sella Ronda (`build_sella`): Die Runde führt über die vier Pässe der echten Sella Ronda — Sella, Gardena
(Grödner Joch), Campolongo und Pordoi — und schließt sich wie die Vorlage. Die Aufzeichnung
(`Assets/Sella_Ronda/sella_ronda.gpx`, eigene Strava-Fahrt, 75,71 km, nicht im öffentlichen Release) fährt den Stiel Mazzin–Canazei–Gabelung (12,41 km) hin
und wieder zurück; eine geschlossene Spline kann eine Straße nicht zweimal tragen, deshalb ist er nicht gebaut,
und die Welt ist der Rundkurs ab der Gabelung: 51,64 km auf der Spur, 1 627 Hm roh, 1 516–2 205 m, vier Anstiege
und vier Abfahrten. Die gebaute Punktliste (seit 74.5 aufgeräumt: keine Knoten, 4-m-Schritt, Kehren so weit
gerundet, wie ihre Schenkel es zulassen (Ziel 6,5 m), die Höhe aus den Kehren wieder in die Schenkel gelegt)
misst 49,80 km und 1 613 Hm; die Spline läuft mit 50,0 km 0,3 % länger, weil sie die Ecken rundet. Die Runde
beginnt an der Gabelung in 1 789 m, an der Pordoi-Abfahrt trifft sie die Rückfahrt der Aufzeichnung 8,8 m
neben dem Gabelpunkt. An jedem Pass liegt ein Platz mit Hotel oder Hütte, am Sella und am Pordoi dazu ein
Souvenirladen, am Sella und am Campolongo ein Parkplatz; die Fotografen auf dem Sella-Platz blicken zur
Sellagruppe, und an den Pässen Sella, Gardena und Pordoi
hängen Lifte den Hang hinauf. In den Orten an der Strecke — Plan de Gralba, Colfosco, Corvara, Arabba —
stehen Ortstafeln. Nadelwald aus dem Poly-Haven-Scan reicht bis zur Waldgrenze bei 1 900 m, darüber
Schutthalden, Dolomitenwände und Schneeflecken (73.2, 73.3); das Licht ist das der Alpen und des Stelvio. Den
Horizont bildet seit 76.4 das echte Relief um die Runde, 29 × 27 km am echten Ort und in echter Höhe: Sellagruppe,
Sassolungo, Pordoi und Marmolada aus den freien Terrarium-Kacheln (AWS Open Data „Terrain Tiles“, Zoom 13, rund 13 m
je Pixel; `Scripts/dem.py --fetch` lädt die 132 Kacheln, rund 17 MB, nach `RawAssets/DEM/`). `make_sella_models.py`
baut daraus `sella_backdrop_near` (25-m-Raster, Landschaft plus 1 km) und `sella_backdrop` (100-m-Raster, 8 km
rundum, unter dem nahen Teil 400 m abgesenkt), beide mit Nanite und am Ursprung der Karte. Die Höhe ist um den
Median-Abstand zur GPX-Höhe verschoben (26 m); nahe der Straße liegt das Relief 20 m unter ihr und darf erst ab
150 m Abstand mit 1,5 m je Meter steigen. Die Farbe (Wald, Alm, Geröll, heller und dunkler Fels, Schnee) steht
linear in den Vertexfarben nach Höhe, Neigung und Rauschen; `M_Backdrop` macht die sRGB-Kodierung des Mesh-Builds mit Potenz 2,2 rückgängig und legt eine
entsättigte Felstextur mit Normal-Map darüber. Grenze: Das 30-m-Raster der Daten rundet senkrechte Dolomitwände zu
steilen Rücken. Vier
Bergwertungen (Sella, Gardena, Campolongo, Pordoi) und die Runde sind Segmente, ab 25 km gibt es zusätzlich die
„Große Runde“ (zwei Runden). Details und die Kilometertabelle stehen in der privaten Planung.
`build_maps.py` ruft `AWLRoad::BakeLandscape` auf: Das Gelände wird als echte Landscape ins Level gespeichert
(Rasterweite `landscape_quad_m`, Standard 2 m, in der Stadt 5 m wegen der Größe).
Im Editor geht das auch per Knopf „Bake Landscape“ im Details-Panel des WLRoad-Actors, z. B. nach Änderungen an Seed oder Hügeln.
Beim Bauen entsteht zusätzlich ein Straßennetz (`WLRoadNetwork.h`): Knoten an den Splinepunkten, Kanten dazwischen,
die Standardroute als geschlossene Runde. `Validate` prüft Gültigkeit und Zusammenhang. Ein Nebenweg ist eine eigene
Spline zwischen zwei Knoten der Runde (Bézier, leicht nach außen gewölbt, folgt dem Gelände); im Netz liegt er als
Kette von Kanten mit einem Knoten je Splinepunkt. `branch_start_fractions`/`branch_end_fractions`/`branch_bulges_m`
legen mehrere Nebenwege auf einmal an (leer = die Einzelwerte `branch_start_fraction` usw. gelten für einen).
`branch_loop_radii_m` macht aus einem Nebenweg eine Runde an einem anderen Ort: Hinweg zum Ring, einmal ganz
herum, Rückweg von derselben Stelle auf die Runde; eine negative Auslenkung legt den Ring auf die andere Seite,
`branch_names` gibt der Route ihren Namen („Hinterland-Runde“ statt „Nebenweg 3“).
Ab 60 m davor zeigt das HUD den Hinweis, links/rechts nimmt die Abzweigung oder bleibt auf der Route. Aus dem Netz
entstehen benannte Routen: „Runde“ (die Standardrunde), bei Runden ab 25 km zusätzlich „Große Runde“ (dieselbe Runde
zweimal, in der Stadt über 60 km), je ein „Nebenweg N“ (Nebenweg plus der Rest der Runde, mit dem Stück bis zum
Abzweig als Zubringer; bei nur einem Nebenweg heißt die Route weiter „Nebenweg-Runde“), je Richtung eine „Schleife N+M“ an
jeder Kreuzung zweier Nebenwege (den einen bis zur Kreuzung, dort auf den anderen und über die Runde zurück), je
zwei benachbarten Nebenwegen eine Tour („Nebenweg 1 und Hinterland-Runde“: zum ersten Ort, dort die Runde, weiter zum
zweiten Ort und über den Rest der Runde zurück; überschneiden sich beide auf der Runde, entfällt die Tour mit einer
Warnung im Log, weil der Fahrer sonst im Kreis fahren würde), je Nebenweg eine Punkt-zu-Punkt-Strecke
„Ziel <Nebenweg>“ (Start wie dessen Route, Ziel in der Mitte des Wegs; das HUD meldet dort
„Ziel erreicht“ mit Zeit und schickt den Fahrer danach zurück auf die Runde, die Bestzeit gilt je Strecke und
nicht je Runde) sowie „Erkunden“. Die Touren setzt
`FWLRoadNetwork::ComposeWaypointRoute` aus Wegpunkten zusammen, den Weg dazwischen sucht
`FindPath` als kürzesten Weg in Fahrtrichtung (Dijkstra); ein Wegpunkt auf dem Nebenweg hält die Suche dort, sonst
nähme sie die kürzere Runde. Jede Route kennt
Länge und Höhenmeter; im Haupt- und Pausenmenü zeigt die
Zeile Route Name, Länge und Höhenmeter, links/rechts wählt sie und setzt den Fahrer an den Anfang ihres Zubringers.
Bei mehrrundigen Strecken meldet das HUD nach jeder Runde „Runde 1/2“; erst die letzte Runde zählt die Route als
gefahren und stellt eine Bestzeit über alle Runden.
„Erkunden“ (letzte Route, nur mit Nebenweg) hat keinen Zubringer und zählt alle Wege; an der Abzweigung fragt das HUD
„Geradeaus“ oder „Abzweigung“, ohne Wahl geht es geradeaus. Karte aller Wege (Norden oben, Schotter braun, aktive Route
kräftig, übrige Wege blass, Start grün und Ziel weiß, Fahrer orange): klein oben rechts im HUD, darüber der Name der
Welt, groß rechts neben Haupt- und Pausenmenü. Sie folgt dem Verlauf der gewählten Route samt Zubringer; das
Steigungsprofil der nächsten 1 km läuft ebenfalls über die Route statt nur über die aktuelle Spline.
Segmente (`segments` in `build_maps.py`, Anteile der Runde): Sprint, Bergwertung (KOM) und die ganze Runde. An Start und
Ziel steht ein Bogen in der Segmentfarbe (grün, rot, orange); das Starttor ist zugleich Start und Ziel der Runde.
Das HUD zeigt oben links unter der Leistung Name, laufende Zeit, Bestzeit und die Abweichung zum Bestzeittempo (grün
schneller, rot langsamer); auf der Karte sind Sprint und Berg farbig. Gemessen wird auf der Runde und auf der
„Großen Runde“ (dieselben Marken, Zeit je Runde), nicht auf den Nebenweg- und Schleifen-Runden (ihre Runde beginnt am
Abzweig) und nicht beim Erkunden; wer die Runde
verlässt, verliert die laufende Sprint- oder Bergzeit. Bestzeiten
je Karte und Segment liegen mit den Routen und der Leistungskurve in `Saved/SaveGames/WLBestTimes.sav` (siehe unten).
Trikots: Wer in der Session eine Segmentbestzeit fährt, trägt danach das passende Trikot – grün nach dem Sprint,
weiß mit roten Punkten nach der Bergwertung (Bergtrikot), orange nach der Runde. Das Trikot wechselt am Anzug
(eigenes Material `M_Jersey`, die Punkte kommen aus den UVs des Meshes) und am Helm; jede Welt
beginnt mit der eigenen Session.
Power-ups: Vier farbige Bögen je Runde (bei 20, 40, 60 und 80 %), einer für jede Art. Durchfahren sammelt das Power-up
in den einen Vorrat (ein voller Vorrat lässt weitere Bögen aus), Leertaste aktiviert es; ein laufendes wird nicht
überschrieben. Feder macht 20 s lang 20 % leichter, Aero-Helm senkt 20 s den Luftwiderstand um ein Viertel,
Windschatten-Boost 30 s um 40 %, Unsichtbarkeit blendet den Fahrer 10 s aus (ohne andere Fahrer nur optisch).
Das HUD zeigt links unter den Watt-Punkten das laufende Power-up mit Restzeit bzw. den Vorrat (`-wlpw=` startet damit).
Abzeichen: Fünf Erfolge landen im Profil (`Badges`): 100 und 1000 km insgesamt (`TotalKm`), eine und zehn beendete
Bergwertungen (`Koms`) sowie alle Routen einer Welt (`RidesDone`, Eintrag `Karte/Route`; eine ganze Runde auf der
Route zählt sie, „Erkunden“ nicht, weil es dieselbe Runde fährt). Dazu kommt ein Routen-Abzeichen je gefahrener Route
(`route:Karte/Route`). Beim Freischalten erscheint eine Meldung, das HUD zählt unter den Watt-Punkten `n Abzeichen`. Das
Hauptmenü zeigt in der Zeile „Welt & Strecke“ den Routen-Fortschritt der geladenen Welt, etwa `Dschungel · 1/4 Routen`.
Bestzeiten und Leistungskurve: `UWLRecords` speichert lokal in `Saved/SaveGames/WLBestTimes.sav` die Bestzeiten der
Segmente und Routen sowie die beste Durchschnittsleistung über 5 s, 1 min, 5 min und 20 min; alles bleibt über den
Neustart erhalten. Alte Segmentbestzeiten aus der Profil-ini übernimmt der erste Start und leert die alte Liste.
Die Datei wird über eine `.tmp` geschrieben; eine unlesbare Datei ersetzt das Spiel nicht mehr still, sondern legt sie
als `WLBestTimes.sav.<Datum>.broken` beiseite (Log `WL best times: … unreadable`, 98.5).
Eine ganze Runde auf einer Route wird ab dem Starttor gestoppt, eine neue Bestzeit meldet sich im HUD-Panel mit der
Zeit. Die Leistungskurve rechnet einen Wert je Sekunde und prüft nach jeder vollen Sekunde die Allzeit-Bestwerte;
eine neue Bestleistung meldet sich einmal je Fensterlänge im Panel. Läufe mit `-wlshot`, `-wlwatts` oder `-wlstartkm` (Prüflauf,
Screenshots) schreiben weder Bestzeiten noch Kilometer, Bergwertungen, Fahrten oder Abzeichen ins Profil, damit
Messfahrten die echten Werte nicht verfälschen.
Straßenaufbau (`BuildRoadFurniture`): Schotterbankett beidseits, hellere Fahrspuren und Flicken im Asphalt (ab Detailgrad Hoch), in der Stadt
Bürgersteige mit Bordstein und Gullys (`sidewalks`; in Stadt und Neon seit 87.4 gusseiserne Kanaldeckel `water_manhole_cover` alle 60 m in der rechten Spur, Parameter `drain_mesh`).
Der Asphalt selbst (`M_Road`, 91.1) mischt in ~50 m großen Flecken einen frischen, dunkleren Belag (Poly Haven
`asphalt_track`, Parameter `BlendTileM`, `BlendGain`, `BlendAmount`) in das graue `asphalt_02` und schwankt über
einige hundert Meter in der Helligkeit, damit die 4-m-Kachel nicht sichtbar wiederkehrt; Fahrspuren und Flicken
sind Instanzen desselben Materials und erben das.
Ab Detailgrad Hoch liegen dazu vergossene Risse auf dem Asphalt (91.2): schwarze, leicht glänzende Bitumenstreifen,
5–10 cm breit, als Ketten aus drei bis fünf Gliedern mit wanderndem Winkel, alle 12–40 m, meist quer oder schräg,
jeder fünfte längs am Rand; Instanzen eines einzigen Bauteils, nicht auf Weichboden, Brücke und in der Station
(`WL road wear: … sealed crack link(s)` im Log).
Ebenfalls ab Hoch eine dunklere Fertigernaht 45 cm neben der Mittellinie (91.3, nicht in der Station). Die
Kanaldeckel (`drain_mesh`) liegen ohne Bürgersteige nur in den Abschnitten `manhole_sections` (Villages: die drei
Dörfer), alle 60–120 m, nur auf blankem Asphalt, nicht auf Brücken und nicht 15 m um die Einmündung einer Abzweigung
(`WL road furniture: … manhole cover(s)` im Log).
Markierungen auf dem Belag (91.4, `AddRoadMarkings`, nicht in der Station): Haifischzähne quer über die Spur, die aus
einem asphaltierten Seitenweg auf die Runde führt, an der ersten Stelle, an der er Fahrbahnbreite plus 1 m neben
der Runde liegt; Fahrrad-Piktogramme in der Mitte der rechten Spur in der Stadt, alle 150–300 m, nicht an Querstraßen,
Kanaldeckeln und Einmündungen; Kreide-Schriftzüge
an jedem KOM-Anstieg („1 KM“, „500 M“ vor dem Gipfel, dazwischen „ALLEZ“, „HOP HOP“, „VAI“ …, in Fahrtrichtung
gestreckt). Zähne und Piktogramme sind dünne Würfel mit `M_RoadPaint` (maskiert, Parameter `Shape`: 0 Dreieck,
1 Fahrrad, gezeichnet in den UV der Oberseite), die Schrift `UTextRenderComponent` (`WL road markings: …` im Log).
Seit 87.8 stehen alle 220 m echte Verkehrsschilder am Rand (Verbot der Einfahrt, Vorfahrt gewähren, links halten, Kreisverkehr, immer im Wechsel; `AWLRoad::AddTrafficSigns`, Log `WL traffic signs: …`): Modelle aus dem Sketchfab-Paket, die Platte trägt `M_Sign` mit ihrer Atlastextur, der Mast ein graues `M_Color`. Sie weichen Brücken, Tunneln, Kreuzungen, Schutzplanken und dem Keep-out der übrigen Straßenmöbel aus.
Leitplanken entstehen automatisch am Fluss und wo das Gelände 40 m neben der Straße mehr als 2 m tiefer liegt. Optional pro Strecke: Brücke über einen Bach quer zur Straße (`river_crossing`)
und ein beleuchteter Tunnel im Einschnitt (`tunnel`): Fahrbahn zwischen Betonwänden unter einer Decke, Portale an
beiden Enden, alle 20 m eine Lampe an der Decke; Laternen und Hydranten bleiben darin weg. Position und Länge in `build_maps.py`.
Dschungel: Am Ende des Flusses fällt ein Wasserfall (`M_Waterfall`, durchscheinende Schlieren) über eine Felswand
(Poly Haven `mountainside`, Parameter `waterfall_rock`). Bei `ruins_fraction` steht rechts eine Tempelruine (`ruins`):
Stufenpyramide mit Treppe, Säulenstümpfe, Mauerreste und verstreute Blöcke; liegt dort der Fluss, steht sie am anderen
Ufer und eine alte Steinbrücke führt hinüber.
Seit 43.2 spannt eine zweite, gleich gebaute Steinbrücke den Fluss 7 m vor der Felswand, und eine Lichtung hält Bäume
und hohe Sträucher auf einem offenen Uferstreifen von rund 15 m Breite und 45 m Länge um Brücke und Wasserfall frei —
Gras und niedrige Farne wachsen dort weiter, damit das Ufer nicht wie gemähter Rasen wirkt; hohe Wedel und Blattschirme
bleiben draußen, sonst verdecken sie die Brücke. Von der Straße aus liegen Brücke und Wasserfall im Blick.
Alles aus Würfeln mit bemoostem Sandstein (`SM_Stone_Temple`, `M_Facade` mit `RoofAmount` 0); dort wächst keine Deko.
Dschungel als Regenwald (23.1): Am Straßenrand steht ein geschlossenes Kronendach aus vier Baumarten in drei
Größenstaffeln (4–60 m, 60–250 m und 250–700 m seitlich der Straße, Maßstab 2–5×), dazwischen blühende Jacaranden. Seit
43.2 steht eine erste Baumreihe alle 5 m bis an die Asphaltkante (die Krone hängt über die Straße, der Stamm bleibt
daneben; nur das Starttor bleibt auf den letzten gut 100 Metern frei) und eine zweite alle 2,5 m direkt dahinter, sodass sich
die Kronen über der Fahrbahn treffen und der Himmel nur noch als Streifen darüber stehen bleibt.
Darunter wächst eine zweite Etage aus großen Blattschirmen (Calathea, Anthurium), Farnen, Blüten, Sträuchern, Moosfelsen und
Wurzeln; die Bodendecker folgen dem Detailgrad in Dichte und Sichtweite. Seit 43.2 ist das Unterholz in drei Etagen
gestaffelt — Bodendecker aus Blattschirmen, Farnen und Gras, davor niedrige und mittelhohe Sträucher und Farnwedel auf
Augenhöhe —, damit der Rand Tiefe bekommt statt Rasen zu sein. Lianen fehlen bei Poly Haven, deshalb
zeichnet `Scripts/make_jungle_models.py` vier Ranken von 3,2–4,8 m Länge (gezogen 3,3–4,2 m) mit Blättern
(776 Dreiecke, ein Material) in Blender; `build_maps.py` streut sie seit 43.2 alle 6 m zwischen den Stämmen als Vorhang
statt als Bodendecker, damit sie im Dunst stehen bleiben.
Das Licht ist dunkler (Sonne 4,2 statt 7,0), der Dunst dichter und grün (Dichte 0,02), und die Farbkorrektur zieht
Rot und Blau herunter (Sättigung 1,12, Gewinn 0,68/0,86/0,58, Belichtung −0,35) — ohne sie hellt die Auto-Belichtung
die dunklere Sonne wieder auf. Der Waldboden ist satter grün (`ATint` 0,34/0,78/0,24, `BTint` 0,60/0,74/0,44), die
Ferne läuft in dunkles Grün statt in Grau aus (`FarColor`). Auch die übrigen Landschaften bekamen in 43.3 etwas mehr
Sättigung (Stadt 1,05, Alpen, Küste und Dörfer 1,10, Wüste 0,98, Eis 0,88) und einen leichten Stich ins Grüne bzw.
Warme (das Eis bleibt kühl); die Blätter im Herbst sind kräftiger orange, im Winter heller grau.
Name, Freischaltstufe und Akzentfarbe der elf Karten stehen in `WLWorlds.h`; Charakter, Strecke, Licht und
Farbwerte setzt `Scripts/build_maps.py` (`environment`, `grading`). Stelvio und die Sella Ronda haben eigene
Konzepte in der privaten Planung.
Preis (Netzteil, 1600×900, Start bei 2,5 km, nach 30 s Fahrt; Rohlogs `Saved/Perf/jungle-d3-43.2.log` und
`Saved/Perf/jungle-d4-43.5.log`): Stufe 3 läuft mit 28,4 fps (GPU 32,3 ms), Stufe 4 mit 25,2 fps (GPU 36,8 ms) —
beide über ihrer Zielbildrate (24 bzw. 15 fps); der Game-Thread bleibt bei 2,6–2,8 ms, die dichtere Pflanzung kostet ihn
also nichts. Das gebaute Paket (`Dist/Mac/Wattlands.app`, Development, dieselbe Stelle, Stufe 4, drei Läufe vom
3.11.2026, Rohlogs `Saved/Perf/packaged-jungle-43.5*.out`) kommt auf einen Median von 25,0 fps (GPU 40,8 ms);
der erste (kalte) Lauf hatte einen Hänger von 99,7 ms, die beiden warmen Läufe keinen (p99 42,6 und 45,4 ms).
Die Tabelle oben misst dieselben Stufen auf dem MacBook bei 1280×720 und im Akkubetrieb, daher niedrigere
Werte.
Stadt: Die Runde ist 30 km lang (fünfmal die frühere Stadt) und hat sechs zusätzliche Strecken über
`branch_start_fractions`/`branch_end_fractions`/`branch_bulges_m`; die längste Route ist die „Große Runde“ mit
zwei Runden (über 60 km). Die Stadt ist eine Rennstrecke (`race_course`): Am ganzen Rundkurs stehen Zuschauer
auf dem Bürgersteig und an beiden Rändern ein Werbeband, Start und Ziel markiert der Starttor-Bogen bei Kilometer 0.
Zwei der Nebenwege sind Querverbindungen durch die Stadtmitte (negative Auslenkung biegt nach innen); sie kreuzen
sich in der Mitte. Der Schnittpunkt steckt in beiden Splines und ist im Straßennetz ein gemeinsamer Knoten, an dem
man auf den Nebenweg-Routen mit der Abzweig-Taste auf die andere Straße abbiegt; eine Asphaltfläche deckt die Naht ab.
Die beiden Routen „Schleife 5+6“ und „Schleife 6+5“ fahren genau diesen Wechsel und kehren über die Runde zurück.
Die Fläche reicht so weit, wie sich die beiden Straßen überlappen (Länge aus dem Kreuzungswinkel), die Mittellinie
setzt davor und dahinter aus, auf allen vier Zufahrten liegt ein Zebrastreifen, an den Kanten ein Bordstein, an den
vier Ecken je eine Ampel (ohne Schaltung).
Beim Erkunden bleibt man an der Kreuzung auf seiner Straße (die Abzweig-Taste greift dort nicht).
In der Innenstadt kreuzen `cross_streets` Querstraßen mit Zebrastreifen, Ampeln an allen vier Ecken und Lücken im
Bürgersteig; an beiden Rändern jeder Querstraße liegt ein 2 m breiter Gehweg. Sie sind nur Kulisse, man kann nicht abbiegen,
und die Ampeln schalten nicht. Links liegt bei `plaza_fraction` ein
Platz mit Brunnen und Bänken (`plaza_props`); auf dem Sockel im Brunnen steht seit 87.4 die Statue `gothic_statue` (`plaza_statue`, 1,5-fach). Rechts liegt bei `harbor_fraction` ein Hafenbecken mit Kaimauern, Pollern und
zwei Segelschiffen (Poly Haven `dutch_ship_medium`, Parameter `harbor_boats`). Zwischen `rail_start_fraction` und `rail_end_fraction`
fährt eine Hochbahn über der linken Fahrbahnhälfte, auf Stützen am Bürgersteig, mit einem stehenden Zug.
Häuser (87.1): An der Straße der Innenstadt und im Wohnviertel stehen echte Stadthäuser aus den Poly-Haven-Fassadenkits
(vier Wohnhäuser mit 4 bis 8 Geschossen, in der zweiten Reihe des Wohnviertels auch zwei Backsteinbauten), dahinter
in der Innenstadt weiter die Glastürme als Würfel mit ambientCG-Fassade.
Bei `tunnel_fraction` (0,55) verschwindet die Straße 120 m lang in einem Tunnel im Einschnitt zwischen Innenstadt und Wohnviertel.
Lebendige Welt (`WLRoadLife.cpp`):
- Zuschauer stehen in Gruppen auf dem Bankett, wo es auf 50 m mindestens `spectator_grade_pct` bergauf geht (Dschungel 2,5 %,
  Alpen 6 %). Sie stehen nur auf der Seite ohne Leitplanke. Figuren sind seit 42.2 die Straßenfiguren aus
  Phase 42.1 (`/Game/People`, `Scripts/make_people_models.py`): männlich und weiblich in sechs Posen — stehen,
  winken, jubeln, gehen, ein Schild vor der Brust oder (96.3) über dem Kopf halten —, ein HISM je Figur und Pose. Die Pose folgt dem Anlass: im Rennen
  (`race_course`) jubeln zwei Drittel, am Anstieg winkt ein Drittel, sonst stehen sie; gegangen wird auf den
  Bürgersteigen. Die nahe Datei trägt die ferne als erste Detailstufe, die Engine wählt sie nach Bildgröße.
  Jeder Slot (Haut, Shirt, Hose, Schuhe, Haare, Auge, Iris, Kappe) wird eingefärbt; die Iris behält ihre
  Grundfarbe, sonst sähen die Gesichter aus wie Masken. Der Kappen-Slot trägt die drei Kopfaufsätze, je
  Instanz wird einer zugelost — an den Köpfen sind die Zuschauer auch ohne Nahaufnahme zu unterscheiden.
  Haut und Stoff tragen die Texturen des Fahrers (Poren bzw. Gewebe, `M_PersonSkin` und `M_PersonCloth`),
  darüber streut eine Zufallshelligkeit je Instanz 0,85–1,15 gegen Klone.
  Fehlt eine Figur (Import nicht gelaufen), stehen stattdessen die acht eingefrorenen Posen von Quaternius
  („Posed Background Characters“, CC0, `Scripts/fetch_assets.py` und `import_assets.py`) mit flachen Farben
  aus `M_Spectator`; das Log nennt die fehlende Datei.
  Viele hüpfen (`M_Spectator`, `M_PersonSkin` und `M_PersonCloth`, World Position Offset bis 60 m), die übrigen
  stehen still. Jede sechste Gruppe schwenkt eine Fahne. In etwa der Hälfte der Steh-Gruppen drehen sich zwei
  Nachbarn zueinander und reden (Redeschleife); wer ein Schild hält, bleibt dabei außen vor. Seit 46.4 halten
  diese Figuren ihre Karte mit der Aufschrift in beiden Händen vor der Brust (Haltepose, ohne
  Pfosten); nur die eingefrorenen Ersatzfiguren stellen sie weiter auf einen Pfosten. Seit 96.3 sind es mehr
  und bunte Schilder: Neben den alten, ausgelosten Schildern (ein Gruppenplatz je 500 m) hält in jeder Gruppe mit
  der Wahrscheinlichkeit 6 % je Lebendigkeitsstufe am Anstieg, 2,5 % am Rundkurs ein Mitglied ein Schild, ab drei
  Leuten mit halber Chance zwei (`WLCrowd::SignMembers` aus dem Hash der Gruppe, ohne Zug aus dem Zufallsstrom —
  Layout, Fahnen und alle übrigen Zahlen im Log bleiben gleich). Die Hälfte hält ihr Schild vor der Brust, die
  andere über den Kopf (`WLCrowd::SignKind`, Pose und Schleife `signup`: hochreißen in 0,6 s, rund dreimal
  pumpen, wieder senken; ihr erstes Bild ist die Haltepose, wie bei `hold`). Die Karte ist 62 × 44 cm groß und
  zeigt eine Kachel aus `RawAssets/Ads/placards.png` (`Scripts/make_placards.py`, 4 × 4 Kacheln: ALLEZ!, HOPP
  HOPP!, FORZA!, VAMOS!, GIB GAS!, WEITER SO!, KETTE RECHTS!, ATTACKE!, WATT! mit Blitz, BERG! mit Pfeil,
  SPRINT! mit Zielflagge, Herz, Stern, Smiley, Bergtrikot-Punkte, !!!) über `M_Placard` mit den Parametern
  `TileX`/`TileY` (16 Instanzen). Die Sprüche sind Teil der Welt wie die Ortsnamen und bleiben deutsch.
  `M_Placard` liest die Kachel aus der lokalen Position statt aus den Würfel-UVs, so steht der Druck auf beiden
  großen Seiten aufrecht und ungespiegelt. Fehlt das Material, bleibt die helle Karte mit Textzeile (Log
  `WL spectators: M_Placard missing…`). Steht ein Schildhalter in der animierten Nähe des Fahrers, folgt seine
  Karte jedes Bild den Griffpunkten `ik_grip_l/r` (`WLCrowd::CardPose`), sonst hängt sie an den gemessenen
  Griffpunkten der gebackenen Pose (Skriptausgabe `WL people grip …` der nahen Stufe, je Figur in `CardGrips` in
  `WLRoadLife.cpp`; nach einem Umbau mit anderen Armen dort und in `HOLD_GRIP` in `build_maps.py` nachtragen). Die
  hochgehaltene Karte fassen die Hände an ihrem unteren Teil: über 1,48 m Griffhöhe steigt ihre Mitte sanft bis
  14 cm über die Hände (`WLCrowd::CardLift`), so steht sie über dem Kopf statt vor dem Gesicht.
  Die Karten werfen keinen Schatten und verschwinden ab 120 m. Das Log nennt `… placards (n raised, n chest)` und
  `WL placards: first at … km` (die ersten acht, zum Zielen mit `-wlstartkm`). Am Stadtrundkurs
  stehen die Gruppen ebenfalls, dort sind sie die einzigen Zuschauer, und auch sie bekommen Paare.
  Im gebauten Paket (`Dist/Mac/Wattlands.app`, Detail 4, 250 W, 200 Fahrer, je sechs Läufe vom
  3.11.2026, Rohlogs `Saved/Perf/packaged-{city,alps}-{field,free}-42.3*.out`) braucht die Stadt 25,8 ms GPU,
  die Alpen 30,9 ms; der Messlauf ist auf 30 fps begrenzt, darunter zählt die GPU-Zeit. Den Unterschied
  der Figuren selbst misst Szenario A im Editor: 22,00 ms Game vor 42.2, 21,80 ms danach.
- Mit `race_course` gilt kein Anstieg: Alle 12 m steht eine Gruppe aus drei bis sechs Personen, jede zwanzigste mit Fahne.
  Dazu hängt alle 24 m auf beiden Seiten ein 5 m langes Werbeband (Tafel auf zwei Pfosten, drei Farben im Wechsel).
- Wattlands-Werbetafeln stehen in jeder Welt alle 320 m beidseitig (5 × 2,5 m auf zwei Pfosten, 25° zur Straße
  gedreht): Logo, Schriftzug und Spruch kommen aus einer gemeinsamen Textur (`RawAssets/Ads/wattlands_ad.png`,
  gezeichnet von `Scripts/make_ads.py`), damit nicht jede Tafel Text rendert. Ein HISM je Material, kein Schatten.
- Auf dem Bürgersteig der Stadt stehen Passanten: Raster 25 m, je Seite jeder zweite Platz besetzt (Ø 50 m), jeweils
  eine bis drei Personen im äußeren Drittel des Gehwegs — dieselben Figuren, aber in den beiden Gehposen und ohne
  Hüpfen. Seit 46.3 gehen sie wirklich: die animierte Figur nahe am Fahrer geht in Fahrtrichtung (54.2) eine
  Strecke von 7,2 m in acht Sekunden mit leichtem Schlenker quer (0,3 m, `WLCrowd::WalkPose`) und schrumpft den
  Weg dort auf einen Punkt, wo die Figurenpumpe den Platz zurückgibt, damit die gebackene Pose an derselben Stelle
  und in derselben Blickrichtung übernimmt. Seit 87.10 beginnt der Weg erst, wenn die Pumpe den Platz übernimmt,
  und zwar in seiner Mitte, wo die gebackene Pose steht; vorher lief eine gemeinsame Uhr, und ganze Gruppen
  schrumpften am Ende ihrer Strecke weg und wuchsen am Anfang aus dem Gehweg. Jetzt geht eine Gruppe 3 m
  (rund 3,4 s) bis kurz vor das Ende ihrer Strecke, bleibt dort stehen und unterhält sich (Schleife „talk“), bis
  die Pumpe den Platz zurückgibt; ausgeblendet wird keine Figur mehr.
  Die stehenden Zuschauer der Stadt stehen dafür dicht an der Bordsteinkante, damit die Gehenden nicht durch sie
  hindurchlaufen. Auf den Gehwegen der Querstraßen stehen je Seite drei Passanten, an den Ecken warten einige am
  Zebrastreifen über die Hauptstraße (dort ohne Laufweg, sie kämen sonst in den Kreuzungsmund). Am Fahrbahnrand der
  Stadt (ab 12 m Straßenbreite) ist alle 11 m ein Parkplatz, gut drei Fünftel davon belegt (rund 3 500 Fahrzeuge, `sidewalks`),
  rechts in Fahrtrichtung, links entgegen, jedes fünfte ein Lieferwagen; ein HISM je Modell und Lackfarbe. Die Fahrzeuge
  sind echte Modelle aus rgsdevs „Free Low Poly Vehicles Pack“ (CC0, je 1 380–1 750 Dreiecke): Limousine, Kompakt-
  wagen, SUV, Sportwagen, Pickup, Muscle-Car, Taxi und Streifenwagen, dazu Lieferwagen (5,0 m) und Bus (11,6 m).
  Der Lack wechselt zwischen elf Farben (meist Weiß, Schwarz, Silber, Grau), Taxi und Polizei behalten ihre Farben.
  Alle Flächen bekommen nach dem Namen ihres Materialplatzes (`Paint`, `Window`, `Headlight`, …) ein `M_Color`, weil
  die importierten glTF-Materialien auf Nanite- und Instanz-Meshes nicht laufen.
  Seit 87.9 fährt stattdessen der Sketchfab-Satz (Log `WL vehicles: Sketchfab set, 9 atlas textures`), wenn alle Meshes
  und Atlanten importiert sind: Ace '11, Asti Stradale '89, Compact '07, Fairheaven SW '84, Kiri '10, Shvan '92, Urban '10
  und das Taxi Illinois '90 (11 000–18 000 Dreiecke, Nanite), der Transporter LCT 3000 '07 (5,9 m) als Lieferwagen, der Bus
  bleibt von rgsdev. Plätze `Atlas_<Textur>` bekommen ein weißes `M_Color` mit `/Game/Vehicles/Textures/<Textur>`, das Taxi
  behält so seine Lackierung. Fehlt ein Teil, fährt der ganze rgsdev-Satz (`WL vehicles: Sketchfab cars incomplete …`).
- `bird_flocks` Vogelschwärme kreisen 35–60 m hoch, an der Küste weiße Möwen (`bird_color`).
- `animal_set` setzt Tiere auf feste Pfade (`WLAnimals.h`, aus Quadern): im Dschungel (1) Affentrupps,
  die am Rand im Kreis laufen, Ara-Paare 7–10 m über der Straße, Schlangen und einzelne Affen, die die Straße queren;
  in der Wüste (2) Karawanen aus drei bis fünf Kamelen auf einer 60 × 30 m großen Runde abseits der Straße und
  Warane, die die Straße queren. Wer quert, bleibt neben dem Asphalt, solange der Fahrer näher als 60 m ist, und
  eilt von der Fahrbahn zum näheren Rand, wenn er gerade darauf ist; Herden halten auf ihrer Runde festen Abstand.
  Bäume und Büsche halten Abstand zu den Pfaden.
- Auf den Querstraßen der Stadt fahren je Fahrtrichtung vier Fahrzeuge, gleichmäßig über den 120-m-Umlauf verteilt: meist
  Autos, jedes fünfte ein Lieferwagen, jedes zehnte ein Bus. Ist der Fahrer näher als 50 m, warten sie vor der Hauptstraße
  (Stoßstange 2,3 m vor ihrem Rand), die hinteren stellen sich mit 2 m Abstand an (`WLTraffic.h`); so fährt kein Fahrzeug
  in ein anderes. Fußgänger stehen nur auf Gehwegen, parkende Fahrzeuge am Rand der Hauptstraße.
Wasser (`M_Water`) nutzt Single Layer Water: Spiegelung (mit Lumen auch der Bäume), Brechung und Trübung nach Tiefe.
16 gerechnete Wellen ohne Textur, in der Ferne ausgeblendet. An flachen Stellen am Ufer entsteht Schaum.
Parameter für See und Meer: `WaveScale` (Wellenlänge), `WaveStrength`, `Flow` (Drift in fester Weltrichtung, m/s; Flüsse 0), `FoamDepthM`, `Scattering`/`Absorption`
(Farbe und Trübung je Meter); `RiverColor` und `RiverAbsorption` setzen sie pro Strecke.
Waldweg (`branch_trail`): Der Nebenweg wird zum 4 m breiten Erdweg (`M_Trail`), ohne Markierung und bündig im Gelände.
Jede Kante des Netzes hat Breite und Belag; das Rad nutzt den Rollwiderstand des Belags (Schotter) und die Spurbreite der Kante.
Seitenstreifen: Das 4 m breite Band neben dem Asphalt (auf jeder Seite 2 m, 8 cm tiefer) trägt in den sechs
Landschaftswelten die Textur ihres Vorlands — Sand in der Wüste (`M_Shoulder_Sand`), Schnee im Eis
(`M_Shoulder_Snow`), Wiese in den Dörfern (`M_Shoulder_Grass`), trockenes Gras und Stein an der Küste
(`M_Shoulder_Coast`), Geröll in den Alpen (`M_Shoulder_Alps`) und Waldboden mit Laubstreu im Dschungel
(`M_Shoulder_Jungle`). `WLRoad.cpp` wählt die Kachel über den Kartennamen; wo der Gehweg den Rand deckt
(Stadt, Neon) oder die Deckplatte liegt (Raumstation), bleibt es beim einfarbigen Schottergrau. Im Winter
legt `MPC_Season` wie auf dem Gelände Schnee darüber; an der Küste nicht, dort wird das Gelände im Winter
sandig und der Rand bleibt beim trockenen Gras.
Der Außenrand des Streifens ist keine gerade Linie (98.9): das Streifenmaterial ist maskiert und blendet seinen
Rand über Welt-Rauschen aus: die äußeren 0 bis 0,6 m fehlen (`EdgeWobbleM`), voll deckend ist er nach weiteren 0,8 m
(`EdgeFadeM`), Ausbuchtungen alle rund 4 m; die Seitenflächen der 7-cm-Stufe fallen weg, und der Streifen wirft keinen
Schatten mehr. `ShoulderWidthM` setzt `AWLRoad::ShoulderMaterial` aus der Fahrbahnbreite; in `RVT_Ground` schreibt der
Streifen nur, wo er sichtbar ist (`RVT_Height` kennt keine Deckkraft und behält seine Oberkante, 7 cm über dem Gelände).
Weicher Abschnitt: Sand (`M_Trail_Sand`), Schnee (`M_Trail_Snow`), Wiese (`M_Trail_Grass`) und im Eis die
Eisdecke selbst (`M_Trail_Ice`) liegen als 7 m breites
Band 1,5 cm über der Fahrbahn und decken Markierung und Belag ab. Reifenspuren (`M_Track`) sind unlit und durchscheinend;
ihre Deckkraft kommt als Instanz-Datenwert (0–1) aus dem Verblassen.

Screenshot ohne Klicken: `UnrealEditor Wattlands.uproject /Game/Maps/City -game -DisablePython -wlwatts=250 -wlstartkm=2 -wlshot=15 -wldetail=4`
(landet in `Saved/Screenshots/MacEditor`).

| Entwickler-Option | Wirkung |
|---|---|
| `-wlwatts=250` | feste Leistung |
| `-wlstartkm=2` | Sprung auf km N der gewählten Route (ohne `-wlroute` also auf die Runde); nicht mit dem gewählten Startpunkt der Streckenseite zu verwechseln |
| `-wlspeed=3.5` | Geschwindigkeit in m/s direkt nach dem Startsprung — der Sprung allein beginnt bei gesetzter Leistung mit 9 m/s, zu schnell für einen Clip, der eine Wende zeigen soll (Umkehren braucht rund 13 km/h oder weniger); Logzeile `WL Dev: start speed …` |
| `-wlsteer` | Selbst lenken wie die Menüzeile „Lenken: Selbst“, ohne das Profil zu ändern (Phase 86; Modell, Rand, Umkehren, Abzweige und was der Fahrtrichtung folgt im Abschnitt „Selbst lenken“ unter der Tastaturbelegung). Logzeilen `WL steer: kerb right at 55.1 km/h (the edge takes 84 km/h)`, `WL steer: riding backwards, back onto edge N`, `WL steer: dead end`. Das Profil-„Selbst“ gilt nicht in `-wlshot`-Läufen, damit `check.sh` gleich bleibt |
| `-wlturn=8,110` | Nur mit Selbstlenken: ein Autopilot hält die rechte Spur und wendet zu den angegebenen Sekunden (holt vorher zum Rand aus), für Läufe ohne Hand am Lenker (86.3) |
| `-wlnocars` | leere Straße: Querverkehr und parkende Wagen fallen weg, Fußgänger, Vögel und Tiere bleiben. Der Wende-Clip des Demo-Videos dreht damit auf freier Fahrbahn statt durch die Autos (breit genug für die Wende sind nur City 14 m, Neon 12 m und Raumstation 10 m) |
| `-wlshot=15` | Screenshot nach 15 s, 2 s später beenden. Ins Log kommt `WL fps …` mit Bildrate und Game-/Render-/RHI-/GPU-Zeit der letzten 5 s |
| `-wlshots=0.5` | Routenvideo: fährt die gewählte Route einmal ab und speichert alle 0,5 s Fahrzeit ein Bild mit HUD; endet mit der Runde, der Ladebildschirm entfällt. `Scripts/make_route_video.sh` setzt die Bilder zum Film zusammen. Eine `-wlroute`, die es in der Welt nicht gibt, bricht den Lauf ab |
| `-wlshotsm=5` | wie `-wlshots`, aber ein Bild alle 5 m gefahrene Strecke; gewinnt, wenn beide gesetzt sind |
| `-wlmoviedir=<Ordner>` | Zielordner der Bilder von `-wlshots`/`-wlshotsm` (Standard `Saved/Video`, wird angelegt) |
| `-wlframes` | jedes Bild mit HUD als Screenshot, auch im Menü und bei pausierter Welt — für das Demo-Video (`Scripts/make_demo_video.sh`) |
| `-wlprofile` | zusätzlich `ProfileGPU` beim Screenshot: GPU-Zeit pro Render-Pass ins Log |
| `-wldetail=0..4` | Detailgrad erzwingen |
| `-wlriders=N` | N Fahrer (bis 200) reihen sich 10 m auseinander vor dem Spieler auf der Runde auf, für die Messung vieler Fahrer; nicht zusammen mit `-wlrace`, `-wlgroup` oder `-wlstartkm`. Mit `-wlshot` kommt zusätzlich `WL scene: … rider draw calls, … rider triangles` ins Log |
| `-wloncoming=8` | Zahl der Gegenfahrer auf der anderen Spur (Standard 8, bis 200), zuerst auf die Abfahrten verteilt; `0` schaltet sie ab, z. B. für saubere Messungen. Rennen, Gruppenfahrt und `-wlriders` bringen ihr eigenes Feld und haben keine |
| `-wlrace` | Rennen direkt starten (für Screenshots) |
| `-wlracebots=N` | Zahl der Renn-Bots statt der aus dem Profil (für Screenshots eines vollen Felds) |
| `-wlracedist=km` | Rennlänge in km statt einer Runde (für Screenshots) |
| `-wlgroup` | Gruppenfahrt direkt starten (für Screenshots) |
| `-wlarm=3000` | Kamera weit hinten und steil, für Übersichtsbilder |
| `-wlarmyaw=90` | Kamera um den Fahrer drehen, z. B. von der Seite (mit `-wlarm=300`) |
| `-wlarmpitch=-8` | Kamera neigen, 0 ist waagerecht (mit `-wlarmyaw=90` für Nahaufnahmen der Räder) |
| `-wlaim=58` | Drehpunkt des Kameraarms nach vorn verschieben, in cm ab dem Tretlager (58 = Vorderradachse) |
| `-wlaimz=34` | Kamerahöhe in cm statt der 120 der Fahransicht, z. B. auf Achshöhe für die Laufräder |
| `-wlview=4` | Kameraansicht 1–8 wie im Spiel, sofort ohne Übergang (Screenshots) |
| `-wlviewarm=480` | Kamera der eingestellten Ansicht weiter weg, Feldwinkel und Versatz bleiben wie sie sind: der Workout-Clip zeigt die Seitenansicht so weit hinten, dass das Workout-Panel den Kopf frei lässt |
| `-wlviewsteps=1,2,3` | nur für das Demo-Video: springt der Reihe nach in diese Ansichten, statt zu schwenken — der Stelvio-Clip wechselt so zwischen hinten, nah und Kopf, weil der Schwenk durch die Fahrer Artefakte hinterließ (`WL Dev: view step …` im Log); braucht `-wlshot` |
| `-wlviewshow=8` | Sekunden, über die `-wlviewsteps` läuft (Standard 8, höchstens bis zum Screenshot); die Ansichten teilen sich die Zeit gleichmäßig auf, jede steht genauso lang im Clip |
| `-wllane=1.2,-0.6` | Spurziel in Metern einstellen: ein Wert fährt eine Sekunde vor dem Screenshot (`-wlshot`) in diese Spur, zwei Werte fahren erst in die eine und ab `-wllaneat` in die andere; das Rad dreht dabei, wie es die Pfeiltasten tun (Screenshots) |
| `-wllaneat=14.5` | Zeitpunkt in Spielsekunden für `-wllane` statt eine Sekunde vor dem Screenshot: der Online-Clip startet rechts der Mitte, weicht mitten im Clip nach links aus und überholt auf dieser Seite Jonas |
| `-wlracelanes=2.5` | nur für das Demo-Video: alle 2,5 s rückt jeder Renn-Bot seine Spur 1,6 m zur Seite, abwechselnd und am Fahrbahnrand zurück — das Feld zeigt so die Lenkung aus 54.11 |
| `-wlmenusteps=devices,mode,worlds,routes` | nur für das Demo-Video: geht die Seiten des Startablaufs nacheinander durch, jede so geöffnet, wie der Spieler sie erreicht („Zurück“ führt zur vorigen Seite des Ablaufs); statt der vier Seiten auch die Einstellungs-Reiter `settings0` … `settings4` (Profil, Garage, Trainer, Anzeige, Welt & Grafik); `seite:n` markiert dazu Zeile n (`mode:2` = FTP-Test, die Modus-Seite zeigt dann nur ihre Karten); `gear:bike_aero` markiert auf dem Garage-Reiter Rahmen oder Trikot und fährt es, ohne das Profil zu speichern; braucht `-wlshot` |
| `-wlmenushow=12` | Sekunden, über die `-wlmenusteps` läuft (Standard 8, höchstens bis zum Screenshot); die Seiten teilen sich die Zeit gleichmäßig auf, die letzte steht beim Screenshot |
| `-wlnoaccount` | Profilseite ohne Kontonamen („nicht angemeldet“): das Demo-Video zeigt die echte E-Mail-Adresse nicht |
| `-wlcampan=7,1,8` | Kamerafahrt von Ansicht 7 (Drohne) zu Ansicht 1 (hinten) über 8 s, endet genau beim Screenshot-Zeitpunkt; weitere Paare hängen Schritte an, z. B. `7,1,5,4,3`: erst Drohne → hinten in 5 s, dann hinten → seitlich in 3 s (Küsten-Clip); im Demo-Video schwenken so die Clips auf den Fahrer zu |
| `-wlorbit=8` | Kamera kreist in 8 s einmal um den Fahrer und endet beim Screenshot hinter ihm (Demo-Video); wird ignoriert, wenn `-wlcampan` oder `-wlgarage` gesetzt ist, und auf die Zeit bis zum Screenshot gekürzt |
| `-wlhour=22` | feste Stunde für die Tageszeit, unabhängig vom Modus im Profil |
| `-wlweather=2` | Wetter 0–3 erzwingen (Sonne, Bewölkt, Regen, Nebel), unabhängig vom Profil |
| `-wlseason=3` | Jahreszeit 0–3 erzwingen (Automatisch, Sommer, Herbst, Winter), unabhängig vom Profil |
| `-wlcycle=3` | nur für das Demo-Video: alle 3 s ein Schritt durch Tageszeit (6, 12, 18, 0 Uhr), Jahreszeit (Sommer, Herbst, Winter) und Wetter (Sonne, Bewölkt, Regen, Nebel), elf Zustände im Kreis; sticht `-wlhour`, `-wlweather` und `-wlseason`, und jede Stufe schreibt „WL Dev: cycle …“ ins Log |
| `-wllife=2` | Lebendigkeit 0–2 erzwingen (Wenig, Normal, Viel), ohne sie im Profil zu speichern |
| `-wlbranch` | an jeder Abzweigung den Nebenweg nehmen (für Screenshots) |
| `-wlroute=2` | Route Nr. 2 starten (Start am Zubringer, Nummer wie im Menü; mit `-wlstartkm` an dieser Stelle der Route) |
| `-wlmenu` | Mit offenem Pausenmenü starten (für Screenshots, zusammen mit `-wlshot`/`-wlstartkm`, sonst kommt zuerst das Hauptmenü) |
| `-wlmainmenu` | Hauptmenü auch mit Entwickler-Optionen öffnen (für Screenshots) |
| `-wlgarage` | Einstellungen auf dem Garage-Reiter öffnen (für Screenshots); der Cursor steht auf „Figur“, die Kamera also halbnah (100.5), für das ganze Rad `-wlmenusteps=settings1:5` |
| `-wlgaragesteps=id,id,…` | nur für das Demo-Video: legt dem Fahrer nacheinander diese Ausrüstungsteile an, verteilt über das Clip-Fenster |
| `-wlgarageshow=8` | Sekunden, über die `-wlgaragesteps` läuft (höchstens bis zum Screenshot) |
| `-wlphoto` | Fotomodus nach einer Sekunde öffnen (für Screenshots: freie Kamera, Tiefenschärfe, kein HUD) |
| `-wlgesture=N` | Geste 1–5 (Daumen hoch, Winken, Ellbogen, Siegerpose, Zeigen) dauerhaft zeigen, für Screenshots |
| `-wlactivity=N` | Tätigkeit 1 (Trinken) oder 2 (Ausschütteln) immer wieder laufen lassen, für Screenshots und Clips |
| `-wlpose=N` | Handposition dauerhaft halten, für Screenshots: 1 Bremsgriffe bzw. Basislenker, 2 Oberlenker bzw. Aero, 3 Unterlenker (auf dem Zeitfahrrad wird 3 auf Aero geklemmt, auf Flachlenkern bleibt es bei der Standardhaltung) |
| `-wlsteerdeg=8` | Lenker um diesen Winkel in Grad einschlagen und dort halten, negativ nach links (Phase 97.3, für Nahaufnahmen der Griffe bei vollem Einschlag; 0 = frei) |
| `-wlposedump` | beim Screenshot die Gelenkpositionen des Fahrers (Becken, Wirbelsäule, Kopf, Arme, Hände, Beine, Füße) in cm im Radraum ins Log, dazu `WL stop: …` — um eine geänderte Pose in Zahlen zu vergleichen |
| `-wlcrank=135` | Kurbel bei diesem Winkel in Grad festhalten (z. B. um die Schräglage zu fotografieren) |
| `-wlbody=female` | andere Fahrerfigur für diesen Lauf: `0`/`male` oder `1`/`female` (für Screenshots) |
| `-wlhair=1` | Frisur des Spielers für diesen Lauf: 0 Kurzhaar (Profilstandard), 1 Pferdeschwanz (für Screenshots) |
| `-wllook=<Name>` | zeigt am Spieler, was ein Bot mit diesem Namen trägt, samt Hautton und Figur |
| `-wlsummary` | Zusammenfassung direkt öffnen; `-wlsummary=70` erst nach 70 s Fahrt (für Screenshots, die Welt läuft dafür weiter) |
| `-wlsettings` | Einstellungen direkt öffnen (für Screenshots) |
| `-wltab=N` | Reiter der Einstellungen, zusammen mit `-wlsettings` oder `-wlgarage` (0 Profil, 1 Garage, 2 Trainer, 3 Anzeige, 4 Welt & Grafik) |
| `-wlhudpage` | HUD-Seite direkt öffnen (Einstellungen → Anzeige → HUD, für Screenshots); `-wlhudmode=N` zeigt den Fahrmodus 0–4 (Freie Fahrt, Workout, FTP-Test, Rennen, Gruppenfahrt) |
| `-wlworlds` `-wlworkouts` `-wlprofilseite` | Unterseite Welt & Strecke, Workout oder Profil direkt öffnen (für Screenshots) |
| `-wlracepage` `-wlgrouppage` `-wlftppage` | Seite Rennen, Gruppenfahrt oder FTP-Test direkt öffnen (für Screenshots) |
| `-wlmode` | Modusseite des Startablaufs direkt öffnen (für Screenshots) |
| `-wlroutes` | Streckenseite der offenen Welt direkt öffnen, erste Routenkarte gewählt (für Screenshots) |
| `-wlhistory` | Fahrthistorie direkt öffnen, neueste Fahrt gewählt (für Screenshots) |
| `-wlaccount` | Kontoseite mit Beispieldaten (`kunde@example.com`) öffnen und das Konto prüfen (für Screenshots) |
| `-wllogin` | meldet mit den Daten der Kontoseite gleich an, ohne Tippen (mit `-wlaccount`, für Nachweisläufe ohne Hände) |
| `-wlstartpoint=N` | Startpunkt der Streckenseite vorwählen (Index in `WLStartPoints`), zusammen mit `-wlroutes` und `-wlshot` für Screenshots |
| `-wlsearch=text` | Workout-Seite mit getippter Suche öffnen (für Screenshots); wirkt nur zusammen mit `-wlworkouts` |
| `-wlworkoutcat=N` | Workout-Seite auf der Kategorie-Kachel N öffnen (0 = erste, für Screenshots); wirkt nur zusammen mit `-wlworkouts` |
| `-wlunits=1` | Meilen, Fuß und mph statt km, Hm und km/h (wird wie im Menü im Profil gespeichert) |
| `-wllang=1` | Englische Oberfläche (wird im Profil gespeichert) |
| `-wlhud=0..2` | HUD-Abkürzung: alles, Standard je Modus, aus (wird im Profil gespeichert) |
| `-wlhudmask=<bits>` | Anzeigen-Maske für alle fünf Fahrmodi setzen (Bit 0 Leistung … Bit 13 Meldung), nur für diesen Lauf |
| `-wlhudstyle=0..3` | HUD-Stil: Comic, Klassik, Panorama, Arcade (wird im Profil gespeichert) |
| `-wlloading` | Ladebildschirm bleibt stehen (für Screenshots) |
| `-wlkeys` | Tastenübersicht offen (für Screenshots) |
| `-wlpointer` | Zeiger bleibt auch beim Fahren sichtbar, loggt `WL pointer on/off` (sonst nach 3 s ohne Bewegung aus) |
| `-wltip=N` | Erklärung über dem Knopf N der Fahrleiste einblenden (für Screenshots): 0 Kamera, 1 Gang runter, 2 Gang hoch, 3 ERG, 4 Foto, 5 Gesten, 6 Griff, 7 Tasten, 8 Pause |
| `-wlble` | Smart Trainer direkt über Bluetooth LE: sucht/verbindet (FTMS 0x1826, sonst nach 5 s Leistungsmesser 0x1818) plus Pulsgurt (0x180D) oder Trittfrequenzsensor (0x1816), steuert Steigung/ERG; Logzeilen `WL BLE …` |
| `-wlant` | ANT+-USB-Stick direkt ansprechen, ohne `Scripts/ant_bridge.py` (Phase 83, bisher nur Mac): sucht den Stick (ANTUSB2 `0x1008`, ANTUSB-m `0x1009`), setzt ihn zurück und fragt seine Fähigkeiten ab; Logzeile `WL ANT: stick found 0x1009, 8 channels, scan yes`, `WL ANT: no stick` oder `WL ANT: stick busy` (die Brücke hält ihn). Leistung, Puls und Steuerung folgen mit 83.3/83.4. Das Paket braucht dafür das Entitlement `com.apple.security.device.usb` |
| `-wlnoble` | Keine Sensor-Funkverbindung (auch kein ANT+-Stick mit `-wlant`), kein Bluetooth, auch wenn das Profil BLE-Geräte gewählt hat (Screenshots in `check.sh`, Demo-Video; ein Prozess ohne Bluetooth-Recht wird von macOS sonst beim Suchstart beendet). Ohne den Schalter hängt sich ein Lauf an den echten Trainer: `-wlwatts` ersetzt nur die Leistung, die Trittfrequenz kommt vom Trainer — niemand tritt, also steht der Fahrer still und das HUD zeigt 0 U/min |
| `-wlbuttons` | Bluetooth ohne `-wlble` starten für eine Click-Fernbedienung (v1): Plus = rechts, Minus = links für Spur und Abzweigung (2.8) |
| `-wlpairing` | Gerätewahl direkt öffnen (für Screenshots) |
| `-wldevices[=power\|cadence\|pulse]` | Geräteliste eines Kanals direkt öffnen (für Screenshots, auf der Geräteseite) |
| `-wlstrava` | Strava-Seite (Einstellungen → Profil → Strava) mit Beispiel-Client-ID öffnen, für Screenshots |
| `-wlfakedevices` | Fünf Beispielgeräte in die Geräteliste legen (nur für Screenshots, sie verbinden nicht, außer mit `-wlfakeconnectat`) |
| `-wlfakeconnectat=12` | nur für das Demo-Video: die Beispielgeräte von `-wlfakedevices` gelten ab dieser Spielzeit als verbunden (KICKR CORE als Leistung mit Steuerung, HRM-Dual als Puls), die Gerätekarten werden grün; loggt `WL Dev: fake devices connected at …` |
| `-wlpw=1..4` | mit aktivem Power-up starten: 1 Feder, 2 Aero-Helm, 3 Windschatten-Boost, 4 Unsichtbarkeit (für Screenshots) |
| `-wlpowerup=1..4` | ein Power-up im Gepäck, nicht ausgelöst — zeigt den Power-up-Knopf im HUD (für Screenshots) |
| `-wlhr=140` | simulierter Puls in Schlägen/min (0–250), schwankt leicht (Demo-Video, Screenshots) |
| `-wlweight=75` `-wlheight=178` `-wlftp=200` `-wlmaxhr=190` | Fahrerprofil setzen (wird gespeichert); das Radgewicht kommt aus der Garage |
| `-wlbike=bike_tt` | Rahmen für diesen Lauf ausrüsten (für Screenshots, kein Kauf; ein späteres Speichern des Profils übernimmt ihn) |
| `-wlkit=kit_tupfen` | Trikot für diesen Lauf ausrüsten (für Screenshots, kein Kauf; ein späteres Speichern des Profils übernimmt es) |
| `-wlglasses` | dem Fahrer für diesen Lauf eine Brille aufsetzen (für Screenshots, ohne das gespeicherte Profil zu ändern); loggt `WL Dev: glasses on` |
| `-wldifficulty=50` | Trainer-Schwierigkeit in % setzen (wird gespeichert) |
| `-wlxp=1200` | Erfahrung setzen (wird gespeichert) |
| `-wlworkout=sweet_spot_3x10.zwo` | Workout fahren, `.zwo` oder `.fit` (Pfad relativ zu `Workouts/` oder absolut) |
| `-wlworkoutskip=620` | Workout bei Sekunde 620 beginnen (für Screenshots) |
| `-wlbias=104` | Workout mit nachgeregelter Basis starten: ±10 % um die FTP, wie die Pfeiltasten im Spiel (für Screenshots) |
| `-wlperf=60` | Messzeile jede 60 s ins Log: `WL perf … fps`, Game-/Render-/RHI-/GPU-Zeit, längstes Bild des Intervalls (`peak`, echte Zeit zwischen zwei Bildern), Zahl der Bilder über 100 ms (`hitches`), belegter Speicher des Spiels (Speicherabbild des Prozesses, Grafikspeicher eingeschlossen) und Zahl der lebenden Objekte — für lange Fahrten. Jedes Bild über 100 ms steht zusätzlich als `WL hitch … ms at … min` mit den Thread-Zeiten des Bildes im Log |
| `-wlftptest=1` / `=2` | Rampentest bzw. 20-min-Test direkt starten (für Screenshots) |
| `-wlserver=host[:port]` | mit diesem Relay verbinden (Standardport 47800); `https://host` schaltet TLS für die HTTP-Seite ein |
| `-wltls` | HTTPS statt HTTP für die HTTP-Seite des Relays (Anmeldung, Chat); UDP bleibt ohne TLS |
| `-wlhttp=https://host` | HTTP-Adresse des Relays ersetzen, z. B. hinter einem TLS-Proxy |
| `-wlworldtest=<Id>` | Download-Welt einmal durchprüfen (69.4): Index vom Relay, Download mit `sha256`, Einhängen, Entfernen, dann Spielende; Ergebnis als `WL store: test of <Id>: …` im Log (im Editor mit `-UsePaks`, sonst wird nicht eingehängt) |
| `-wltoken=<Token>` | Anmeldetoken für diesen Lauf (kopflose Tests); holt damit den Platzschlüssel für den Hello (98.6), nicht ins Profil |
| `-wlrider=<Name>` | Fahrername im Online-Betrieb, für zwei Clients auf einem Rechner (sonst der Teil der Konto-E-Mail vor dem `@`, ohne Konto „Gast“) |
| `-wlraceonline` | Rennen über den Relay ohne Hände: startet, sobald der Relay eine Sitzung hat |
| `-wlchat=<Text>` | schickt nach dem Start eine Chatzeile (Nachweis des Chats ohne Tippen) |
| `-wlreport` | meldet nach dem Start die neueste fremde Chatzeile (Nachweis der Meldefunktion) |
| `-wlexportroute=<Ordner>` | schreibt die Kantentabelle der Welt für den Relay in den Ordner und beendet sofort (benutzt von einem Skript im privaten Repo) |
| `-wlpostcard` | Landschaft allein für die Fotos im Streckenmenü: keine Fahrer, kein HUD, Screenshot in 4K |
| `-wlnohud` | Nur ohne HUD, der Fahrer bleibt: 4K-Screenshot für die Website (99.3) |

## Prüflauf und Tests

Vor jedem Commit muss der Prüflauf grün sein (Ablauf im Entwicklungs-Checkout):

```sh
./Scripts/check.sh              # Build ohne Warnungen, Automation-Tests, Python, Screenshots + Log-Scan, Platzierungsprüfung
./Scripts/check.sh Sella        # nur die Welt, an der gearbeitet wurde (Build, Tests, Python laufen immer)
./Scripts/check.sh --fast       # ohne Screenshots und Platzierungsprüfung, rund 1 min (alt: SKIP_SHOTS=1)
./Scripts/check.sh --py         # nur Python: Syntax aller Skripte, Selbsttests, Übersetzungen (Sekunden)
./Scripts/check.sh --fast --tests Wattlands.Hud   # nur eine Gruppe von Automation-Tests
./Scripts/check.sh --help       # alle Optionen, dazu --no-build
```

Die Berichte liegen in `Saved/Check/`. Automation-Tests stehen in `Source/Wattlands/Tests/`.
Die Platzierungsprüfung (`Scripts/check_placement.py`, `placement.log`) misst neben schwebenden Objekten und der
Runde auch die Mittellinie jedes Nebenwegs alle 5 m gegen die Landschaft: liegt das Gelände mehr als 25 cm über
dem Asphalt, schlägt sie fehl (Soll: 15 cm darunter); der größte Abstand nach oben steht als Zahl im Log (98.8).
Der FIT-Export wird zusätzlich mit dem Referenzparser fitparse geprüft (`Scripts/fit_check.py`, Bibliothek unter
`Scripts/vendor/fitparse`, MIT-Lizenz): Der Automation-Test schreibt eine kleine Fahrt nach
`Saved/Check/fit-selftest.fit`, danach liest der Prüflauf sie mit fitparse und vergleicht Werte, Zeitstempel und
Prüfsummen.
Strava-Formulare und der Schlüsselbund werden im Automation-Test `Wattlands.Strava.Body` geprüft, die
Statusantworten (in Arbeit, fertig, Doppel mit und ohne Link, abgelehnt) und der Merker je Fahrt in
`Wattlands.Strava.Status` (dort auch Fehlertexte, Cookie-Auswahl, Formular-Token und die Antworten der
Upload-Seite), die Anmelde-URL
im Selbsttest des Terminal-Gegenstücks (privates Repo) — ohne Netz und ohne echte Zugangsdaten. Der Upload gegen
Strava selbst ist nur von Hand prüfbar.
Die Screenshots laufen mit `-RenderOffScreen` und funktionieren daher auch bei gesperrtem Bildschirm (z. B. SSH).

## Workouts

`FWLWorkout` (`Source/Wattlands/WLWorkout`) beschreibt eine Einheit aus Abschnitten: Steady, Warmup/Ramp/Cooldown
(linear interpoliert), IntervalsT (On/Off-Wiederholungen) und Freeride, optional mit Kadenzziel. Leistung ist ein FTP-Anteil
(0.75 = 75 %). `TargetAt(Sekunden, FTP)` liefert Zielwatt, Kadenz, aktuellen und nächsten Abschnitt, Restzeit bis zum nächsten
Wechsel und ob das Ende erreicht ist. `FromZwo`/`ToZwo` lesen und schreiben Workout-XML (`.zwo`).
SolidState zählt als Steady, MaxEffort als Freeride; zeitlose oder unbekannte Elemente (z. B. textevent) werden übersprungen.
Fehlende oder unsinnige Werte werden abgelehnt (Abschnitt bis 24 h, bis 1000 Wiederholungen, Datei bis 256 KB).
Leerraum und Zeilenumbrüche in Name und Beschreibung werden beim Einlesen zu einem Leerzeichen zusammengefasst.
Eigene Beispiel-Einheiten liegen in `Workouts/`; eine eigene Datei braucht `<name>` und mindestens einen
Abschnitt, `<description>` und `<tag name="…">` sind freiwillig (ohne Tag steht sie in der Auswahl unter
„Weitere“). `Scripts/make_workouts.py` erzeugt zusätzlich zu den drei vorhandenen 108 Einheiten in neun Kategorien
(FTP Build, Sweet Spot, Threshold, VO2max, Sprint, Endurance, Recovery, Climbs, Race Prep), je zwölf, mit Aufwärmen,
Hauptteil und Ausfahren; die Kategorie steht als `<tags>` in der Datei. Der Generator schreibt daneben
`Workouts/catalog.txt` mit den Namen seiner Einheiten und der drei handgeschriebenen. `--selftest` prüft Anzahl, Kategorien, eindeutige Dateinamen,
gültiges XML und dass der Katalog auf der Platte zum Generator passt; eigene `.zwo`-Dateien daneben stören ihn
nicht. `Wattlands.Workout.Library` lädt jede Datei und verlangt Name; Beschreibung, Tag, Aufwärmen/Hauptteil/Ausfahren
und Dauer nur von den Dateien aus `catalog.txt`.

Ein Workout startet im Hauptmenü unter „Workout“: die Zeile „Workout“ (links/rechts wählt, „Frei“ fährt ohne Workout)
öffnet mit Enter die Auswahl. Sie beginnt mit „Freie Fahrt“, listet die Bibliothek nach Kategorie gruppiert (das
erste `<tag name="…">` der `.zwo`, in Katalogreihenfolge, ohne Tag unter „Weitere“) als Zeilen mit Name, Dauer und
mittlerem FTP-Anteil (`Clock`, `Intensity`) und darunter die nächste Trainingsplan-Einheit; Enter
startet die markierte Zeile, die Hilfezeile zeigt Beschreibung und Blöcke (`Blocks`, z. B. `10:00 Z2 · 3× 10:00 Z4`).
Tippen filtert die Liste: Buchstaben und Ziffern landen in der Suche, jedes Wort muss in Name, Kategorie, Dauer,
Beschreibung oder Blöcken vorkommen (Groß-/Kleinschreibung egal, `WLWorkout::Matches`); Backspace löscht, Esc leert erst
die Suche und geht dann zurück. `M` ist auf dieser Seite ein Suchbuchstabe, nicht Pause. Buchstaben und Ziffern
folgen dem Tastaturlayout; Umlaute, Satzzeichen und das Numpad lassen sich nicht tippen.
Alternativ per Startoption, z. B. `-wlworkout=vo2max_kurz.zwo` (relativ zu `Workouts/` oder absolut).

**Workouts aus `.fit` und Pulsziel (88.1)** — die Bibliothek nimmt neben `.zwo` auch Garmin-/TrainingPeaks-Workouts
als `.fit` aus `Workouts/` und `Saved/Workouts/` (`FWLWorkout::FromFit`, Nachrichten `workout` und `workout_step`).
Gelesen werden Schritte mit Zeitdauer, Wiederholungsblöcke („repeat until steps complete“), Ziel Leistung (% FTP,
Watt oder Zone 1–7), Puls (% vom Maximalpuls des Profils, bpm oder Zone 1–5 als 10-%-Band ab 50 %), Kadenz oder
offen, dazu ein Kadenz-Zweitziel; Aufwärmen/Ausfahren aus `intensity`. Schritte mit offener Dauer (TrainingPeaks
hängt ein offenes Ausfahren an) fallen weg, andere Dauern (Distanz, Kalorien …) lehnt der Import ab. Kein CRC-Check. Watt-Ziele werden beim Laden mit der
FTP des Profils in FTP-Anteile umgerechnet und wandern danach mit einer geänderten FTP mit.
Ein Pulsabschnitt zeigt das bpm-Band groß und den Istpuls daneben (grün im Band und bis 5 % daneben, gelb bis 15 %, sonst rot). Im ERG
startet er bei einer Schätzung aus der Bandmitte (`HeartToFtp`: 60 % Maximalpuls ≈ 55 % FTP, 90 % ≈ 100 %) und
`HeartErg` verschiebt die Watt nach den ersten 150 s des Abschnitts (so lange läuft der Puls noch hinterher) langsam (0,05 W/s je bpm Abstand zur Mitte, höchstens 0,5 W/s, ±30 % FTP), solange
der Puls außerhalb des Bands liegt; die Korrektur gilt für die ganze Einheit, die Kopfzeile zeigt die gehaltenen
Watt („ERG 145 W“). Ohne Pulsgurt bleibt es bei der Schätzung, im SIM-Modus fährt man selbst nach der Anzeige.

**Herkunft, Format und Zieltyp in der Auswahl (93.1)** — damit zwei gleich lange Sessions nicht verwechselt
werden, nennt jede Zeile der Workout-Bibliothek ihre Herkunft (`Workouts` = Projekt, `Downloads` = Ordner
`Saved/Workouts` samt TrainingPeaks), ihr Dateiformat (`ZWO`/`FIT`) und ihren Zieltyp (`♥ Puls` oder `Watt`). Ein
Pulsabschnitt heißt im HUD „Pulsziel“ und zeigt sein Band als „109–127 bpm“; der Start loggt
`WL workout <Datei>: "<Name>", N segments, M min, heart rate/power targets` (bei gemischten Workouts
„heart rate and power targets“). Die Suche der Bibliothek findet diese Angaben mit, also auch `fit`, `zwo`,
`puls`, `watt` und `downloads`; ein Sprachwechsel lädt die Bibliothek neu, damit die Marker mitübersetzt werden.

**Heutiges Workout aus TrainingPeaks (57.1)** — im Release abgeschaltet und nicht zur Nutzung freigegeben, siehe
„Strava und TrainingPeaks“ oben. Mit hinterlegtem Zugang lädt das Spiel beim Start einmal das heutige Rad-Workout,
speichert es als `.zwo` in `Saved/Workouts` und zeigt es in der Auswahl unter der Kachel „TrainingPeaks“; der
Ordner gehört dieser Funktion, der nächste erfolgreiche Abruf löscht die alten `.zwo` darin. Die Einzelheiten
(Cookie, Erneuerung, Kommandozeile) stehen im privaten Repo.
Die Workout-Zeit läuft mit der Fahrzeit. Das Workout-HUD oben in der Mitte zeigt:
- den aktuellen Abschnitt (bei Intervallen „Intervall 2/5“ bzw. „Erholung 2/5“), davor die Kategorie aus den
  `<tags>` der Datei („Climbs · Abschnitt 3/6“)
- die Zielwatt aus der FTP des Profils in Zonenfarbe, dazu das Kadenzziel
- die Ist-Leistung: grün bis 5 % Abweichung, gelb bis 15 %, sonst rot
- die Restzeit bis zum nächsten Sollwertwechsel und den nächsten Sollwert
- einen Balken der ganzen Einheit: Höhe und Farbe nach FTP-Anteil, Zonen Z1 grau, Z2 blau, Z3 grün, Z4 gelb, Z5 orange, Z6 rot,
  Freeride dunkelgrau; Gefahrenes ist abgedunkelt, eine weiße Marke zeigt die Position

3, 2 und 1 s vor jedem Wechsel piept es, beim Wechsel selbst höher (1-kHz-Ping aus dem Engine-Content, kein eigenes Asset).
In der Bildmitte zählt ab 5 s vor einem Abschnitts- oder Intervallwechsel eine große Zahl 5, 4, 3, 2, 1 herunter
(am Workout-Ende nicht); beim Wechsel steht dort 2 s lang „Go“, wenn der Sollwert steigt, und „Rest“, wenn er
fällt; bleibt er gleich und die neue Sektion ändert ihn auch nicht, gibt es keinen Text
(`WLWorkout::CountdownSeconds`/`ChangeDirection`, `AWLHud::WorkoutCallUntil`).
Am Ende steht kurz „Workout beendet“ mit den gutgeschriebenen XP (10 je Minute), danach geht es als Freie Fahrt weiter.
In der Zusammenfassung dieser Fahrt steht die abgeschlossene Einheit als Zeile „Workout“ mit Name, Kategorie und Dauer.
Lässt sich die Datei nicht laden,
steht der Grund im Log und 10 s im HUD, das Spiel läuft als Freie Fahrt.
Mit Trainer hält ERG die Zielwatt des Abschnitts; E wechselt auf SIM, dann wirken wieder Steigung und Gang
(das HUD zeigt `ERG` bzw. `SIM`).

FTP-Test: Die Profilzeile „FTP-Test“ öffnet mit Enter die Testseite mit Rampentest (20 min, 100 W bis 500 W,
20 W mehr je Minute) und 20-min-Test (20 min freie Fahrt, so gleichmäßig wie möglich), je mit Beschreibung in der
Hilfezeile; Enter startet den gewählten Test, links/rechts in der Profilzeile setzt die Vorauswahl. ERG ist dabei
aus, sonst hielte der Trainer die Stufen von selbst. Der Rampentest rechnet 75 % der besten Minute, der
20-min-Test 95 % des Schnitts seit dem Start; das Ergebnis wird gerundet, auf 50–600 W begrenzt und als FTP ins
Profil übernommen, die Meldung nennt alten und neuen Wert. `-wlftptest=1|2` startet den Test direkt (Screenshots);
Messläufe übernehmen keine FTP. Ein Weltwechsel mitten im Test verliert den Teststatus; das Workout läuft dann
ohne Übernahme zu Ende.

Trainingsplan: Die Zeile „Trainingsplan“ zeigt die nächste Einheit als `Woche n, m/3: <Datei>` (vier Wochen zu je
Sweet Spot, VO2max, Erholung; danach beginnt der Plan von vorn) und startet sie mit Enter. Gezählt werden beendete
Workouts in `Profile.PlanDone`, nicht Kalendertage; ein FTP-Test zählt nicht mit, Messläufe (`-wlshot` usw.) auch nicht.

## Webseite

`Website/` ist die statische Seite für wattlands.fun (99.2, Entwurf „Telemetrie“). Kein Build-Schritt zum
Ausliefern, alle Links relativ (läuft auch per `file://`), beim Laden keine Anfrage an Dritte: Schriften
(Archivo, IBM Plex Mono, OFL-Lizenzen daneben) liegen in `Website/assets/fonts/`.

| Pfad | Inhalt |
|---|---|
| `index.html`, `en/index.html` | Startseite deutsch und englisch |
| `handbuch/index.html`, `en/manual/index.html` | Benutzerhandbuch, **erzeugt** — nicht von Hand ändern |
| `impressum.html`, `datenschutz.html` | Rechtliches (nur deutsch, die englischen Seiten verlinken dorthin), Entwurf mit Platzhaltern `[NAME]`, `[ANSCHRIFT]`, `[E-MAIL]`, `[HOSTER, ANSCHRIFT]` |
| `assets/` | `style.css`, Schriften, die SVG-Grafiken, `img/` (nur benutzte Bilder), `img/handbuch/` (vom Skript kopiert) |

Das Handbuch hat eine Quelle, `Docs/handbuch/benutzer.html`. `python3 -I Scripts/build_website.py` teilt sie in
die deutsche und englische Hälfte, baut die Kapitelliste aus den nummerierten `h2`, kopiert die Bilder nach
`assets/img/handbuch/` und übernimmt Kopf und Fuß der jeweiligen Startseite. Nach jeder Änderung am Handbuch
oder an Kopf/Fuß der Startseiten neu erzeugen; `--check` meldet veraltete Seiten, und `check.sh --py` schlägt
dann fehl (Selbsttest „Website manual“). Das Fahrtbild des Handbuchs (`fahrt.jpg`, viel Sand und der grüngelbe
HUD-Streifen) ersetzt die Seite durch die Seitenkamera (`SWAP` im Skript).

Platzhalter bis 99.3 tragen alle `<!-- TODO 99.3 -->` (`grep -rn "TODO 99.3" Website`): `VIDEO_ID_EN`
(`data-en` am Video; bis das englische Video da ist, steht dort die ID des deutschen `hVLxxPHg-nc` und der
Sprachschalter `.vswitch` ist `hidden`), die GitHub-Adresse (`href="#github"`) und die Downloads
(`href="#download-mac"`, `href="#download-win"`). Auf den Rechtsseiten zusätzlich `[NAME]`, `[ANSCHRIFT]`,
`[E-MAIL]` (`impressum.html`) sowie `[HOSTER, ANSCHRIFT]`, `[ANZAHL]` (Aufbewahrung der Server-Logs) und
`[DOWNLOAD-HOST]` (`datenschutz.html`). GitHub-Release-Dateien dürfen höchstens 2 GiB groß sein; das Mac-Archiv
hat 1,92 GiB (2,06 GB, auf der Seite „2,1 GB“) und passt noch. Vor dem Veröffentlichen außerdem in
`menu-devices.jpg` und im Handbuchbild `geraete.jpg` prüfen, dass keine echten Gerätekennungen lesbar sind. Das
Video lädt erst nach dem Klick, über `youtube-nocookie.com`. Windows ist als „folgt“ markiert, solange es kein
Paket gibt.

Was im Handbuch in den als privat markierten Blöcken steht (Strava-Upload und TrainingPeaks, im Release
abgeschaltet), schneidet `build_website.py` heraus, ebenso das Export-Skript für die öffentliche Kopie. `credits.txt` ist eine Kopie von `CREDITS.md` (ebenfalls von `build_website.py`): die CC-BY-Modelle
aus der Stadt sind auf den Bildern zu sehen, der Fuß jeder Seite verlinkt deshalb die Autoren.

Veröffentlichen: den Inhalt von `Website/` auf einen beliebigen statischen Webspace laden (Wurzel = Domain).
Vorher Impressum und Datenschutz ausfüllen und prüfen lassen.

## Aufbau

| Datei | Inhalt |
|---|---|
| `Source/Wattlands/WLPhysics.h` | Geschwindigkeit aus Watt, Steigung, Masse, Rollwiderstand und Grip je Untergrund, CdA nach Körpergröße, Kurvenlimit, Windschatten, Leistungsmittel und -kurve über die ganze Fahrt (5 s bis 20 min) |
| `Source/Wattlands/WLProfile` | Fahrerprofil (Gewicht, Größe, FTP, maximaler Puls, Radgewicht und Aero aus der Garage), Trainer-Schwierigkeit, Erfahrung (Level 1–100), Watt-Punkte, Garage (gekaufte und ausgerüstete Ausrüstung), Abzeichen samt Fortschritt (Kilometer, Bergwertungen, gefahrene Routen), gespeichert in GameUserSettings.ini |
| `Source/Wattlands/WLGear` | Katalog der Garage: Rahmen und Laufräder (Preis, Gewicht, Aero) sowie Trikots (Preis, Farbe, Punktmuster), Helme, Brillen und Schuhe (Preis, Farbe) |
| `Source/Wattlands/WLBadges.h` | Katalog der Abzeichen (100/1000 km, eine/zehn Bergwertungen, alle Routen einer Welt) samt Bedingung und den Routen-Abzeichen je gefahrener Route |
| `Source/Wattlands/WLRecords` | Lokale Bestzeiten (Segmente, Routen) und Leistungskurve (5 s, 1 min, 5 min, 20 min) als SaveGame in `Saved/SaveGames/WLBestTimes.sav` |
| `Source/Wattlands/WLPowerUp.h` | Power-ups: Arten, Dauer, Farbe, Bögen je Runde und Wirkung auf Masse und Luftwiderstand |
| `Source/Wattlands/WLPowerSource` | Leistungsquellen: Tastatur und Trainer (UDP von der Brücke), Steigung am Trainer nach Schwierigkeit |
| `Source/Wattlands/WLRide.h` | Fahrtaufzeichnung: ein Punkt je Sekunde (Leistung, Puls, Kadenz, Tempo, Höhe, Position), beim Fahrtende als JSON in `Saved/Rides` |
| `Source/Wattlands/WLFit.h` | FIT-Export derselben Fahrt: virtuelle Garmin-Aktivität ohne Position, mit Gerät, Punkten, Runde, Session und Activity, vom Referenzparser fitparse geprüft |
| `Source/Wattlands/WLHistory.h` | Fahrthistorie: eine Zeile je Fahrt in `Saved/Rides/history.tsv`, Summen für Woche und Monat, gelesen vom Menü „Fahrten“ |
| `Source/Wattlands/WLStrava.h` | Strava-Upload: Refresh-Token gegen Access-Token tauschen, FIT als multipart an die Upload-Schnittstelle v3, danach Statusabruf bis zur Aktivität; ein Upload je Fahrt (`<Fahrt>.strava`); Zugangsdaten aus dem Schlüsselbund; der zweite Weg über die Upload-Seite ist im Release abgeschaltet |
| `Source/Wattlands/Mac/WLKeychain.mm` | Schlüsselbund-Zugriff (Security.framework) für die Strava-Zugangsdaten, kein ARC wie beim Bluetooth-Teil |
| `Source/Wattlands/WLRace.h` | Rennzustand: Countdown, Startschuss, Ergebnisliste nach Zeit (gleiche Zeit in Einlaufreihenfolge), Platz des Spielers |
| `Source/Wattlands/WLRoad` | Rundstrecke aus Seed oder Passstraße mit Kehren: Spline mit Höhenprofil, Landscape mit Hügeln und Bergen, Straße, Nebenweg, Fluss, Meer mit Strand und Klippen, Deko-Layer, Starttore der Segmente und die Power-up-Bögen |
| `Source/Wattlands/WLRoadLife.cpp` | Lebendige Welt: Zuschauer mit Fahnen an Anstiegen oder am ganzen Rundkurs (`race_course`) samt Werbebändern, Passanten auf den Bürgersteigen, Vogelschwärme, Tiere in Dschungel und Wüste, fahrende Autos, Lieferwagen und Busse auf den Querstraßen (Tick) und parkende am Fahrbahnrand |
| `Source/Wattlands/WLTraffic.h` | Querverkehr als Umlauf je Spur: Abstand zum Vordermann, Warten an der Haltelinie |
| `Source/Wattlands/WLAnimals.h` | Tierpfade: Runde neben der Straße, Querung mit Warten und Ausweichen vor dem Fahrer |
| `Source/Wattlands/WLRoadNetwork.h` | Straßennetz: Knoten, Kanten, Standardroute, Längen und Gültigkeitsprüfung |
| `Source/Wattlands/WLBike` | Fahrer folgt dem Straßennetz, wählt vor Abzweigungen den Weg, Fahrer per IK (`WLPose`) in Sitz-, Tuck- und Wiegetritthaltung, tritt mit der echten Kadenz; Rennrad aus Grundformen mit drehenden Rädern und Kurvenlage; acht Kameraansichten (eine davon dynamisch), Garagenvorschau, Fotomodus (freie Kamera mit Tiefenschärfe), Gesten (Daumen hoch, Winken, Ellbogen, Siegerpose, Zeigen), Trinken aus der Flasche und Ausschütteln der Arme sowie Handpositionen (Bremsgriffe, Oberlenker, Unterlenker, Aero); misst Segmentzeiten, vergleicht sie mit der Bestzeit, wechselt das Trikot des Session-Bestzeithalters, sammelt Power-ups an den Bögen auf, zählt Kilometer, Bergwertungen und gefahrene Routen für die Abzeichen, stoppt Rundenzeiten sowie die Leistungskurve und sammelt die Zeit je Leistungszone |
| `Source/Wattlands/WLHud` | Eingaben (Spur, Abzweigung), Haupt- und Pausenmenü, Einstellungen mit fünf Reitern samt Garage (Zeilen und Aktionen), Weltwechsel mit Level-Freigabe und Routen-Fortschritt der Welt, Workout-Ablauf mit Ton |
| `Source/Wattlands/WLHudWidget` | HUD als UMG, in C++ aufgebaut (kein Widget-Blueprint): Watt und W/kg als 3-s-Mittel, Kadenz, Puls, Level und XP, Trainer-Schwierigkeit, Radcomputer (Tempo, Strecke, Höhenmeter, Steigung, Zeit), Höhenprofil der ganzen Runde mit Position, Steigungsprofil der nächsten 1 km entlang der Route, Segment-Timer mit Bestzeit, Watt-Punkte- und Abzeichen-Zeile, Power-up-Anzeige, Haupt- und Pausenmenü sowie Einstellungen mit Reiterleiste (im Garage-Reiter links die Liste, rechts die Fahrervorschau), Karte aller Wege (Minimap, groß neben dem Menü, darüber der Weltname; Start als grüner Pfeil in Startrichtung, Ziel als karierte Flagge, auf einer Runde der Pfeil direkt vor der Flagge, die eigene Position als Pfeil in Fahrtrichtung, 98.10) mit farbigen Segmenten, Workout-Panel, Fahrerliste der nächsten Bots. Layout im 1080p-Raster, die DPI-Kurve skaliert es nach der kürzeren Bildseite |
| `Source/Wattlands/WLWorlds.h` | Eine Liste aller Welten: Kartenname, deutscher Name (übersetzt), Sperrlevel; gemeinsam für Menü, Karte und HUD. Seit 69.2 eingebaute plus installierte Welten (`WLWorlds.cpp`): jede installierte Welt liegt als `Saved/Worlds/<Id>/<version>/world.json`, das Spiel prüft das Manifest (Id nur ASCII-Buchstaben/Ziffern/`_` und kein vorhandener Mount-Punkt wie `Game`, `Engine` oder ein Plugin, Map genau `/<Id>/Maps/<Id>`, Version ab 1, Akzent 0–1, jedes Feld mit seinem JSON-Typ) und nimmt je Id die neueste Version; eine Id, die eine eingebaute Welt schon trägt, wird ignoriert. Fehler stehen als `WL worlds: … skipped: …` im Log. Geladen wird über den vollen Pfad (`MapPath`), das Weltbild einer heruntergeladenen Welt kommt aus `/<Id>/WorldShot`. Seit 69.4 stehen nur Welten in der Liste, die `UWLWorldStore` für die laufende Basis eingehängt hat |
| `Source/Wattlands/WLWorldStore.h` | Download-Welten (69.4): Index des Relays (`GET /worlds`), Download mit `sha256` je Datei (OpenSSL der Engine) nach `Saved/Worlds/<Id>/<version>/`, Einhängen des Pak-Satzes unter `/<Id>/`, Entfernen; Zustand je Welt (`Download`, `Installed`, `Update`, `NeedsUpdate` bei fremder `baseRelease` …). Reine Logik im Namensraum `WLWorldStore`, Tests `Wattlands.WorldStore.*` |
| `Source/Wattlands/WLDetail` | Detailgrad: Scalability, Bewuchsdichte, automatische Erkennung |
| `Source/Wattlands/WLLife.h` | Lebendigkeit (Wenig/Normal/Viel): Faktor für Streuebenen, Zuschauer, Vögel, Tiere und Autos beim Weltaufbau |
| `Source/Wattlands/WLWorkout` | Workout-Engine: Abschnitte, Zielwerte zum Zeitpunkt, `.zwo`-Import und -Export, `.fit`-Import, Pulsregelung, Bibliothek (`Files`), Leistungs- und Pulszonen, Wechselton-Erkennung, Kurzfassung für die Auswahl (Dauer, mittlerer FTP-Anteil, Blöcke) |
| `Source/Wattlands/WLFtpTest.h` | FTP-Test: Rampen- und 20-min-Programm als Workout, Auswertung (75 %/95 %) und Profil-FTP |
| `Source/Wattlands/WLPlan.h` | Trainingsplan über vier Wochen (drei Einheiten je Woche) aus den Workouts in `Workouts/` |
| `Workouts/` | Beispiel-Workouts (`.zwo`), auch für die Tests |
| `Source/Wattlands/WLGameMode` | Fahrer und HUD als Standard, wählt den Detailgrad vor dem Levelstart, setzt drei Pacer-Gruppen auf die Runde, stellt für ein Rennen fünf Bots und für eine Gruppenfahrt Leiter samt Mitfahrern an die Startlinie |
| `Scripts/trainer_bridge.py` | Bluetooth-FTMS-Brücke zum Smart Trainer |
| `Scripts/ant_bridge.py` | ANT+-Brücke über USB-Stick (FE-C, Powermeter, Pulsgurt, `openant`), gleiches UDP-Protokoll |
| `Scripts/setup_materials.py` | Landscape-Material (Gras/Waldboden/Fels nach Hangneigung, Schnee oder Sand nach Höhe; dieselbe Makro-Noise variiert seit 94.1 über `MacroRough` und `MacroNormal` auch Rauheit und Normalenstärke, 0 schaltet den jeweiligen Teil ab; seit 94.3 schreiben Boden und Straßen in zwei Runtime Virtual Textures, in die die Requisiten hineinwachsen), Asphalt, Waldweg, Fassaden und Putzhäuser, Wasser, Trikot (Grundfarbe, Punkte, Gewebe, Druck), Haut des Fahrers, Nanite-Einstellungen der Nadelbäume |
| `Scripts/fetch_assets.py` | Lädt die CC0-Modelle und -Texturen nach `RawAssets/`, siehe `CREDITS.md` |
| `Scripts/make_sketchfab_models.py` | Schneidet die 80 Verkehrsschilder aus dem Sketchfab-Paket „Road pack (not including the road)“ (CC BY 4.0, von Hand zu laden) als eigene GLBs nach `RawAssets/Models/Sketchfab/Signs` und die sechs Atlastexturen daneben; `M_Sign` trägt die Atlastextur als Parameter, `AWLRoad::AddTrafficSigns` setzt alle 220 m ein Schild |
| `Scripts/make_city_buildings.py` | Ganze Stadthäuser aus den Poly-Haven-Fassadenkits (87.1): läuft die vier Seiten eines Rechtecks im 3-m-Raster ab, Eckmodule, Sockel, Gesims, Krone und Flachdach, Türen im Erdgeschoss; schreibt `<kit>/city_*_merged.gltf` über `merge_gltf_parts.py`, `import_assets.py` importiert sie wie die anderen zusammengeführten Kits. Die Fenstergläser leuchten nachts (`M_BulbGlow`, `WINDOW_GLOW`) |
| `Scripts/make_street_clutter.py` | Blender: Straßenkleinzeug der Großstadt (95.4) — Fahrradständer mit vier U-Bügeln, zweirädriger Müllcontainer und eine Spielplatz-Ecke aus Sandkasten und Wippe; geometrisch aus den Baukästen der Sella-Häuser (`make_sella_models.py`), Palette um Sand, Plastik und Edelstahl ergänzt; `import_assets.py` legt sie nach `/Game/City/Clutter`, gestreut im Vorgartenstreifen der Wohnstraße (110 / 160 / 900 m) |
| `Scripts/make_car_models.py` | Blender: Fahrzeuge aus dem rgsdev-Paket als GLB für den Stadtverkehr |
| `Scripts/make_sketchfab_people.py` | Blender: die neun Sketchfab-Leute (87.10, CC BY 4.0, von Hand geladen) auf dem Skelett der Straßenfiguren, mit deren Posen und Schleifen, als `people_sf_*` und ihre Texturen; Vorrang vor den eigenen zwei Figuren |
| `Scripts/make_sketchfab_cars.py` | Blender: die neun Sketchfab-Fahrzeuge (87.9, CC BY 4.0, Zips von Hand) als GLB mit Atlas-Plätzen und die Atlastexturen daneben; Vorrang vor dem rgsdev-Satz |
| `Scripts/make_demo_video.sh` | Demo-Video nach `Saved/Demo/wattlands-demo.mp4` (27 Clips, rund vier Minuten, mit der Menü-Musik unterlegt): ein Intro mit Titel über der Küste, der Startablauf in fünf Clips (Geräte mit Autoconnect, die Modi „Freie Fahrt“ und Workout nacheinander, vier der elf Welten, vier Strecken der Großstadt und die Startpunkte an den Pässen als markierte Beispiele), die fünf Einstellungs-Reiter (in der Garage wechseln vier Rahmen bis zum Aero-Renner und das Trikot von Rot zu Schwarz), zehn der elf Welten (darunter Stelvio und die Sella Ronda, nicht das Eis), Regen, ein weicher Wechsel durch Tageszeit, Jahreszeiten und Wetter am Stelvio, ein Rundum-Flug, eine Fahrt von der Drohne zum Fahrer, eine Nahaufnahme von Gesicht und Händen, der Regie-Kamera-Lauf, eine selbst gelenkte Wende, die Kreide am Anstieg und der Passo Sella mit Motorrädern und Wohnmobil, ein Workout, ein Rennen gegen zehn Fahrer und eine Online-Fahrt, je Clip mit Untertitel, in einigen Clips mit HUD, alles im höchsten Detailgrad; in vielen Clips schwenkt die Kamera auf den Fahrer zu (Übersicht oder Drohne → hinten, nah oder vorn, die Bewegung endet im letzten Bild), ein Clip fliegt stattdessen im Kreis um den Fahrer, an der Küste zoomt die Kamera erst heran und dreht dann auf die Seite, am Stelvio springt sie ohne Schwenk zwischen drei Ansichten, und zwei Clips bleiben auf ihrer weiten Seitenkamera: die Wüste für die Karawane und das Rennen, das so sein ganzes Feld zeigt |
| `Makefile` | Kurznamen für die Skripte: `make run [MAP=Sella]`, `make editor`, `make test [TESTS=…]` (`check.sh --fast`), `make py`, `make check [MAPS="…"]`, `make content [MAPS=…]`, `make release` (auf dem Mac `package_mac.sh`, unter Windows `windows.ps1 package`; Win64 baut Unreal nur auf Windows), `make sourcearchive` (HEAD plus `Content/` als `Dist/wattlands-<Version>-src.zip` für den Windows-Bau, `Docs/aufbau-windows.md`), `make demovideo [CLIPS="…"]`, `make clean` (löscht nur Build-Ergebnisse: `Binaries`, `Intermediate`, `DerivedDataCache`, `Saved/StagedBuilds`, `Saved/Cooked`, die Pakete in `Dist`; `Content/`, `RawAssets/` und das Profil bleiben). `make` allein listet sie. Die Engine liegt unter `UE=…`, sonst `UE_ROOT`, sonst `/Users/Shared/Epic Games/UE_5.8` |
| `Scripts/package_mac.sh` | Mac-Release bauen: Spiel, Cook, Staging, `Dist/Mac` samt Startskript für die Brücke, dazu das Zip in `Dist` |
| `Scripts/package_world.sh`, `Scripts/world_package.py` | Download-Welt packen (69.3): Plugin aus der Vorlage, Map ins Plugin, DLC-Cook gegen eine Basis-Release, Pak-Satz und `world.json` mit `size`/`sha256` nach `Dist/Worlds/<Id>/<version>/`; `world_package.py check-base` prüft das Basis-Staging für `package_mac.sh` |
| `Scripts/windows.ps1` | Windows-Gegenstück zu `check.sh` und `package_mac.sh`: `check` baut ohne Warnungen, startet die Python-Selbsttests und die Automation-Tests, `package` kocht und staged die Win64-Fassung nach `Dist/Windows` samt Zip (Anleitung `Docs/aufbau-windows.md`) |
