# Wattlands

*English: [README.md](README.md)*

Indoor-Radsimulator in Unreal Engine 5.9 (C++, ohne Blueprints), zuerst für macOS. Gefahren wird auf elf
erzeugten Welten — Dschungel, Großstadt, Alpen, Mittelmeerküste, Wüste, Eis, Neon, Raumstation, Dörfer,
Stelvio und Sella Ronda (eine Welt zum Herunterladen) — mit echter Landscape, Lumen-Licht und CC0-Modellen und -Texturen von Poly Haven und
ambientCG. Die Leistung kommt von der Tastatur oder einem Smart Trainer (Bluetooth FTMS oder ANT+).

- Physik aus Watt, Steigung, Gewicht, Luft- und Rollwiderstand, Windschatten und Untergrund
- Smart Trainer mit Steigung, ERG und virtuellem Schalten; Pulsgurt, Trittfrequenzsensor, Click-Fernbedienung
- Workouts im `.zwo`-Format, Trainingsplan, FTP-Test (Rampe oder 20 min)
- Rennen und Gruppenfahrten gegen Bots, Segmente mit Bestzeiten, Level, Abzeichen und Garage
- Fahrthistorie mit FIT-Export für Garmin Connect, intervals.icu und andere
- Online fahren über einen eigenen Relay-Server (Konto nötig)
- Oberfläche auf Deutsch oder Englisch, km oder Meilen, Tageszeit, Wetter, Jahreszeit, Fotomodus

Die ausführliche technische Beschreibung — jede Welt, jedes Menü, jede Startoption, Messungen und die
Bau-Pipeline — steht in [Docs/technik.md](Docs/technik.md) (englisch). Für Spielerinnen und Spieler gibt es das
Handbuch [Docs/handbuch/benutzer.html](Docs/handbuch/benutzer.html) (deutsch und englisch). Die Webseite ist
[wattlands.fun](https://wattlands.fun).

## Voraussetzungen

- Unreal Engine 5.9 aus dem Epic Games Launcher unter `/Users/Shared/Epic Games/UE_5.9`
  (anderer Pfad: Umgebungsvariable `UE_ROOT`)
- Xcode mit Metal Toolchain: `xcodebuild -downloadComponent MetalToolchain`
- Blender (für Fahrer, Räder, Figuren und Fahrzeuge; ohne Blender fehlen Fahrer und Verkehr, die Räder bleiben einfache Formen)
- Python 3 (bei macOS dabei); ffmpeg für Musik-Import und Demo-Video (`brew install ffmpeg`)

## Bauen und starten

Modelle, Texturen, Materialien und Karten sind nicht im Git. Ein Skript lädt und erzeugt alles, samt C++-Build:

```sh
./Scripts/build_all.sh              # Downloads (~600 MB), Modelle, C++, Import, Materialien, alle Karten
WL_MAPS=City ./Scripts/build_all.sh # nur diese Karte neu (Komma-Liste möglich)
```

Der erste Lauf dauert Stunden: Die Bäume haben Millionen Polygone und werden zu Nanite-Meshes.

Die Grundkörper für Fahrer und Zuschauer („Human Base Meshes“ von Blender Studio, CC0) lehnt der Blender-Server
bei Skript-Downloads manchmal mit „HTTP 403“ ab. Dann baut `build_all.sh` ohne Fahrer und Zuschauerfiguren
weiter und nennt die Schritte: im Browser
<https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip> laden,
`human_base_meshes_bundle.blend` nach `RawAssets/HumanBaseMeshes/` legen und `build_all.sh` noch einmal starten.

Nach Änderungen nur am C++-Code reicht der Build (Editor vorher schließen):

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" \
  WattlandsEditor Mac Development -project="$PWD/Wattlands.uproject"
```

Spielen: `Wattlands.uproject` öffnen und im Editor auf **Play** klicken, oder ohne Editor:

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor" "$PWD/Wattlands.uproject" \
  /Game/Maps/City -game -DisablePython -windowed -ResX=1600 -ResY=900
```

Das `Makefile` hat Kurznamen für diese Schritte (`make` allein listet sie; den Engine-Pfad nimmt es aus `UE=…`
oder `UE_ROOT`):

```sh
make run MAP=Sella        # bauen, dann das Spiel ohne Editor (Standard: das Menü)
make editor               # bauen, dann der Editor
make test TESTS=Wattlands.Hud
make content MAPS=Sella   # build_all.sh für eine Karte
make release              # package_mac.sh auf dem Mac, Scripts/windows.ps1 unter Windows
```

Das Spiel startet im Hauptmenü. Dort wählt man Geräte, Modus (Freie Fahrt, Workout, FTP-Test, Rennen,
Gruppenfahrt), Welt und Strecke. Beim ersten Start misst es CPU und GPU und wählt den Detailgrad selbst.

## Bedienung

| Taste | Funktion |
|---|---|
| Pfeil hoch / runter | Leistung (Watt); im Workout mit Trainer: verschiebt die FTP-Basis um ±1 % (10–200 %) |
| Pfeil links / rechts | Spur wechseln; vor einer Abzweigung den Weg wählen; mit „Lenken: Selbst“ (Pausemenü) drehen sie den Lenker |
| Bild auf / ab | virtueller Gang 1–12 (mit Trainer) |
| Shift (halten) | bremsen |
| E | im Workout: ERG oder SIM |
| N | im Workout: Abschnitt überspringen |
| Leertaste | Power-up auslösen |
| 1 – 9 | Kameraansichten, 8 = dynamisch, 9 = automatisch wechselnd |
| M / O | Pausenmenü / Einstellungen |
| P | Fotomodus (Maus blickt, WASD fliegt, Enter speichert) |
| R G B V T X L | Gesten, Trinken, Arme ausschütteln, Griff wechseln |
| Enter / U | Chat (online) / Zeile melden |
| H | Tastenübersicht |

Gamepad: linker Stick lenkt, Steuerkreuz stellt die Leistung, L1/R1 schalten, L2 bremst, X löst das Power-up
aus, Y wechselt die Kamera, Start öffnet die Pause; in Menüs bestätigt A, B geht zurück. Maus: Zeilen anklicken,
rechte Taste zurück, Mausrad ändert den Wert; beim Fahren gibt es unten links eine Knopfleiste.

## Mit Smart Trainer fahren

Am einfachsten wählt man den Trainer im Spiel: Hauptmenü → Geräte. Die Wahl steht danach im Profil und wird
beim Start wieder verbunden. Alternativ verbindet eine Brücke im Terminal den Trainer:

```sh
python3 -m venv Scripts/.venv && Scripts/.venv/bin/pip install bleak   # einmalig
Scripts/.venv/bin/python Scripts/trainer_bridge.py                      # Bluetooth FTMS
Scripts/.venv/bin/python Scripts/trainer_bridge.py --simulate           # ohne Trainer testen
Scripts/.venv/bin/pip install openant && Scripts/.venv/bin/python Scripts/ant_bridge.py   # ANT+-Stick
```

- Nur eine Verbindungsart: die Gerätewahl im Spiel oder eine Brücke, nie `trainer_bridge.py` und `ant_bridge.py`
  zugleich (die zweite scheitert mit „Address already in use“).
- Ohne Brücke stehen auch die Geräte des ANT+-Sticks in der Geräteliste (Mac; der Netzwerkschlüssel liegt in
  `Saved/ant_network_key`).
- Trainer wecken (kurz treten) und von anderen Apps trennen; macOS fragt beim ersten Mal nach Bluetooth.
- Die Trainer-Schwierigkeit (Standard 50 %) skaliert nur die Steigung am Trainer, nicht die Physik im Spiel.
- Im Workout hält ERG die Zielwatt; E schaltet auf SIM (Steigung und Gang).
- Das HUD zeigt oben links die aktive Quelle; kommen 3 s keine Daten, übernimmt die Tastatur.

## Release für macOS

```sh
./Scripts/package_mac.sh              # kompletter Bau, Cook und Installer
./Scripts/package_mac.sh --dmg-only   # Installer aus dem vorhandenen Dist/Mac neu bauen
```

`<Version>` ist `ProjectVersion` in `Config/DefaultGame.ini`. Der Installer ist
`Dist/wattlands-<Version>-mac.dmg`: `Wattlands.app` auf `Programme` ziehen. Er enthält die App, den
`/Applications`-Link, `CREDITS.md` und `NOTICES.txt`; Startskript und Python-Brücke bleiben für die
Entwicklung in `Dist/Mac`. Jeder Lauf hängt das Image ein und prüft App, Link, Version und Signatur.

Seit 1.5 ist der Installer klein (~350 MB statt 2,3 GB; die installierte App belegt ~760 MB, weil Engine
und kompiliertes Spiel darin stecken) und bringt nur das Menü mit; die eingebauten Welten und die
gemeinsamen Assets reisen als 14 Content-Packs in `Dist/Content` (~2 GB). Der erste Start lädt die
Basisinstallation von `https://wattlands.fun/content/` mit Fortschrittsanzeige auf dem Ladebildschirm
(gemeinsame Assets sowie Dschungel und Großstadt, 6 Packs, ~1,7 GB) und braucht einmalig Internet; danach
funktionieren Starts offline, und ein kleineres App-Update lädt nur Packs, deren Inhalt sich geändert hat.
Die übrigen acht Welten (Alpen, Küste, Wüste, Eis, Neon, Raumstation, Dörfer, Stelvio, zusammen ~310 MB)
lädst du bei Bedarf auf der Weltenseite nach: Welt wählen, Enter drücken, das Spiel installiert das Paket
und hängt es ein. Die Packs liegen im Sandbox-Container (`Saved/Content` unter
`~/Library/Containers/de.wattlands.Wattlands/Data/Library/Application Support/Epic/Wattlands/`). Zum
Veröffentlichen `Dist/Content/` als `content/` neben `worlds/` auf die Webseite hochladen: zuerst die
Pak-Sätze, zuletzt `index.json`.

Die App ist ad hoc signiert und nicht notarisiert: beim ersten Start die Warnung schließen, dann Systemeinstellungen → „Datenschutz und Sicherheit“ → „Dennoch öffnen“. Sie läuft in der
Sandbox; Profil, Fahrten und Logs liegen unter
`~/Library/Containers/de.wattlands.Wattlands/Data/Library/`. Der Installer bringt keine Brücke mit, der
Trainer wird deshalb unter Geräte gewählt; das Spiel verbindet sich dann selbst über Bluetooth.
`CODESIGN_IDENTITY` und `NOTARY_PROFILE` schalten Developer-ID-Signatur und Notarisierung ein.

## Fehlerbehebung

| Symptom | Abhilfe |
|---|---|
| HUD zeigt „Tastatur“, obwohl getreten wird | Brücke starten oder unter Geräte wählen; Trainer wecken, andere Apps trennen |
| Brücke: `No module named 'bleak'` | `Scripts/.venv/bin/python` verwenden (siehe oben) |
| Brücke: Bluetooth-Fehler | Systemeinstellungen → Datenschutz & Sicherheit → Bluetooth → Terminal erlauben |
| Spiel startet nicht, Log nennt Metal | `xcodebuild -downloadComponent MetalToolchain` |
| `Build.sh` erzeugt `libUnrealEditor-Wattlands-0001.dylib` | Editor schließen und neu bauen |
| Erster Start dauert Minuten | Shader werden kompiliert, einmal abwarten |

Mehr Fälle stehen in [Docs/technik.md](Docs/technik.md), Abschnitt „Troubleshooting“.

## Entwicklung

```sh
./Scripts/check.sh --py                          # Sekunden: Python-Syntax, Selbsttests, Übersetzungen
./Scripts/check.sh --fast                        # 1–2 min: Build ohne Warnungen, Automation-Tests, Python
./Scripts/check.sh --fast --tests Wattlands.Hud  # nur eine Testgruppe
./Scripts/check.sh Sella                         # dazu Screenshot und Platzierungsprüfung einer Welt
./Scripts/check.sh                               # alles: die elf Welten und die Menükarte (vor einem Commit)
```

Berichte liegen in `Saved/Check/`, Automation-Tests in `Source/Wattlands/Tests/`. Code, Kommentare und Logs
sind englisch; Oberflächentexte stehen deutsch im Code und werden über die Tabelle in
`Source/Wattlands/WLSettings.cpp` übersetzt. Aufbau, Befehle und Arbeitsregeln für KI-Assistenten stehen in
`CLAUDE.md` (nur im Entwicklungs-Checkout), die Startoptionen (`-wl…`) und die Bau-Pipeline in [Docs/technik.md](Docs/technik.md).

| Bereich | Dateien |
|---|---|
| Spielablauf, Menüs, HUD | `WLGameMode`, `WLHud`, `WLHudWidget` |
| Welten | `WLRoad` (mit `WLRoadLife`, `WLRoadStation`), `Scripts/build_maps.py` |
| Fahrer und Physik | `WLBike`, `WLPhysics.h`, `WLPose`, `WLPowerSource`, `WLBle` |
| Workouts, Fahrten, Profil | `WLWorkout`, `WLRide.h`, `WLFit.h`, `WLHistory.h`, `WLProfile` |
| Online | `WLNet` (der Relay-Server ist nicht Teil des öffentlichen Projekts) |

## Strava

Der Strava-Upload ist im Release abgeschaltet. Er läuft über die offizielle Schnittstelle mit deiner eigenen
API-Anwendung (Strava verlangt dafür ein Abo ihres Besitzers) und nur, wenn `Saved/private_services` existiert. Die
FIT-Datei einer Fahrt kannst du immer von Hand hochladen.

## Lizenz und Marken

Der Code steht unter der MIT-Lizenz ([LICENSE](LICENSE)). Fremde Inhalte behalten ihre Lizenz, siehe
[CREDITS.md](CREDITS.md) (CC0, CC BY 4.0, MIT, Fab Standard License, Unreal-Engine-EULA).

Zwift und Zwift Click sind Marken der Zwift, Inc.; Strava ist eine Marke der Strava, Inc.; Garmin, Wahoo, Tacx und
Elite sind Marken ihrer Inhaber. Wattlands steht mit keinem dieser Unternehmen in Verbindung.
