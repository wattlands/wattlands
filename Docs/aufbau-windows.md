# Projekt auf einem Windows-Rechner bauen

Stand 12.11.2026 (Windows-Build, DirectX 12). Die Anleitung beschreibt den Weg
**Archiv packen → kopieren → bauen und paketieren**. Sie ist am 12.11.2026 gegen den Code geprüft
worden (alle Skripte auf Windows-Tauglichkeit durchgesehen), aber auf einem Windows-Rechner noch
nicht durchgespielt — es gibt bisher keinen. Wo das eine Rolle spielt, steht es dabei.

## 1. Was ins Archiv kommt

Alles, was zum Bauen und Öffnen des Projekts nötig ist, und nichts, was sich erzeugen lässt:

| Pfad | Größe | Nötig |
|---|---|---|
| `Wattlands.uproject` | klein | ja |
| `Config/` | 28 KB | ja |
| `Source/` | 2 MB | ja |
| `Content/` | 2,5 GB | **ja** — steht nicht im Git, entsteht sonst nur über die Import-Skripte |
| `Scripts/` | 54 MB | ja (Bauwerkzeuge, Streckendaten, Tests) |
| `Workouts/` | 448 KB | **ja** — die `.zwo`-Dateien stehen als `RuntimeDependencies` im Paket |
| `Assets/` | 4,5 MB | ja, wenn Strecken neu gerechnet werden (`Scripts/sella_route.json` und `stelvio_route.json` liegen schon in `Scripts/`) und für `Assets/Music/Wattlands_intro.m4a` aus Abschnitt 8 |
| `Server/` (privates Repo) | 2,3 MB | nein für den Bau; nur für die Selbsttests des Relays |
| `Docs/` | 30 MB | nein, nur zum Nachlesen |
| `RawAssets/` | 2,9 GB | nein für den Bau; nur um `Content/` neu zu erzeugen |
| `Saved/`, `Intermediate/`, `Binaries/`, `DerivedDataCache/`, `Build/Mac/`, `Dist/` | — | nein, alles erzeugt |
| `.git/` | 61 MB | nein |

## 2. Archiv auf dem Mac packen

```sh
cd <Projektordner>
V=$(awk -F= '/^ProjectVersion=/{print $2}' Config/DefaultGame.ini | tr -d ' \r')
zip -qr ~/Desktop/wattlands-project-$V.zip \
  Wattlands.uproject Config Source Content Scripts Assets Docs Workouts \
  README.md README_de.md CREDITS.md \
  -x 'Scripts/.venv/*'
```

(Die Plan-Dateien der privaten Arbeitskopie bleiben in dieser Liste bewusst weg; für das öffentliche
Repo ist der Stand schon der gesamte Inhalt.)

- `zip -r` folgt symbolischen Links (`-y` würde den Link speichern); im Projekt liegen welche nur
  unter `.claude/`, das nicht mitkommt. `Scripts/.venv` bleibt draußen: ein macOS-Venv (49 MB,
  darunter 155 macOS-`.so`), auf Windows entsteht ein eigenes (Abschnitt 9).
- Umgerechnet sind es 2,6 GB auf der Platte (ohne `RawAssets/`, `.git/` und `Scripts/.venv`);
  `zip` halbiert kartendominierte Binärdaten in etwa. Das Packen dauert ein paar Minuten.
- Wer nur den getrackten Stand plus Karten will:

  ```sh
  git archive --format=zip -o ~/Desktop/wattlands-src.zip HEAD
  zip -qr ~/Desktop/wattlands-src.zip Content
  ```

  `Content/` und `RawAssets/` sind in `.gitignore`; ohne den zweiten Befehl fehlen alle Karten und
  importierten Assets.
- Wer auf dem Windows-Rechner auch committen will, nimmt `.git/` mit (61 MB): `zip -qr` mit
  demselben Zielarchiv und `.git` als zusätzlichem Pfad, oder gleich das Verzeichnis samt `.git`
  kopieren. Git für Windows legt die Dateien dann je nach `core.autocrlf` mit CRLF an; für den Bau
  ist das gleichgültig, für Diffs nicht — `git config core.autocrlf false` (der Stand im Repo hat
  LF) hält den Baum sauber.

## 3. Kopieren

USB-Stick, Netzlaufwerk oder Cloud. Das Zip ist auf exFAT und NTFS unproblematisch (keine
Resource Forks, keine Pfade über 255 Zeichen). Unter Windows nach einem **kurzen Pfad** entpacken,
z. B. `C:\Wattlands` — Unreal erzeugt Pfade wie
`Intermediate\Build\Win64\x64\UnrealEditor\Development\Wattlands\Module.Wattlands.cpp.obj`, und
Bibliotheken unter `C:\Users\…` werden schnell lang. Lange Pfade in Windows aktivieren
(`HKLM\SYSTEM\CurrentControlSet\Control\FileSystem\LongPathsEnabled=1`) oder trotzdem kurz halten.

## 4. Windows-Rechner vorbereiten

- Windows 10 22H2 oder Windows 11, x64, DirectX-12-GPU, 32 GB RAM empfohlen (Editorstart kompiliert
  zuerst Shader), mindestens 40 GB frei.
- PowerShell-Skripte sind ab Werk gesperrt (`Restricted`), und ein heruntergeladenes Zip trägt die
  Mark-of-the-Web. Einmal erlauben, dann läuft `Scripts\windows.ps1`:

  ```powershell
  Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
  Unblock-File .\Scripts\windows.ps1
  ```

  Ohne Änderung der Policy geht auch `powershell -ExecutionPolicy Bypass -File .\Scripts\windows.ps1 check`.
- **Epic Games Launcher** mit **Unreal Engine 5.8** — genau diese Fassung, sie steht als
  `"EngineAssociation": "5.8"` in `Wattlands.uproject`. Liegt die Engine nicht unter
  `C:\Program Files\Epic Games\UE_5.8`, vor dem Aufruf der Skripte `UE_ROOT` setzen:
  `$env:UE_ROOT = "D:\Epic\UE_5.8"`.
- **Visual Studio 2022** (17.8 oder neuer) mit der Workload *Spieleentwicklung mit C++*: MSVC v143
  (x64) und ein Windows-SDK. Ein separates .NET-SDK braucht es nicht, UnrealBuildTool bringt seine
  eigene Laufzeit mit (`Engine\Binaries\ThirdParty\DotNet`).
- **Python 3.11 oder neuer** (python.org, *Add python.exe to PATH*) — Pflicht für
  `windows.ps1 check`; das Skript bevorzugt `py -3`.
- **Pillow und numpy** (`py -3 -m pip install pillow numpy`) — die drei Textur-Selbsttests
  (`make_rider_textures.py`, `make_bike_textures.py`, `make_space_textures.py`) importieren sie schon
  beim Start; ohne sie sind sie rot.
- Nur wenn `Content/` neu erzeugt werden soll: **Blender** im `PATH` und `ffmpeg`
  (`winget install ffmpeg`).

Die `.uproject` und die Target-Dateien kennen keine Plattformbeschränkung; Windows nutzt die
Vorgaben der Engine (DirectX 12, SM6). Mac-Abschnitte in `Config/DefaultEngine.ini`
(`[/Script/MacTargetPlatform.*]`) werden dort ignoriert.

## 5. Bauen

Drei Wege, alle dasselbe:

1. **Doppelklick** auf `Wattlands.uproject` → „Wattlands-Module fehlen. Jetzt neu bauen?"
   → *Ja*. Beim ersten Mal dauert das einige Minuten.
2. **Skript** (macht zusätzlich die Warnungsprüfung, siehe 6):

   ```powershell
   .\Scripts\windows.ps1 check
   ```

3. **Von Hand**:

   ```powershell
   & "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" `
     WattlandsEditor Win64 Development -project="C:\Wattlands\Wattlands.uproject" -WaitMutex
   ```

   Oder Rechtsklick auf `Wattlands.uproject` → *Generate Visual Studio project files*, dann
   `Wattlands.sln` öffnen, Konfiguration `Development Editor`, *Build*.

Danach `Wattlands.uproject` öffnen. Der erste Start kompiliert Shader (10–30 Minuten, je nach GPU);
der Derived Data Cache ist im Archiv nicht enthalten und wächst beim ersten Lauf um einige GB.

Auf Windows heißen die Modul-DLLs bei Builds von der Kommandozeile `UnrealEditor-Wattlands.dll`;
nummerierte Fassungen entstehen beim Bauen mit laufendem Editor (das Gegenstück zur
`libUnrealEditor-Wattlands-000N.dylib` auf dem Mac). `Binaries\Win64\UnrealEditor.modules` kann
danach noch auf eine ältere zeigen, und ein Testlauf würde alten Code prüfen: `windows.ps1 check`
richtet das Manifest wie `check.sh` vor den Tests auf die neueste DLL. Von Hand hilft
`Remove-Item Binaries\Win64\UnrealEditor.modules` und neu bauen.

## 6. Prüfen

`Scripts\windows.ps1 check` ist das Gegenstück zu `Scripts/check.sh` und macht drei Schritte: Build
ohne Warnungen, die Python-Selbsttests, die Automation-Tests. Berichte liegen in `Saved\Check\`
(wird beim Start geleert).

```powershell
.\Scripts\windows.ps1 check                     # Build, Python, alle Automation-Tests
.\Scripts\windows.ps1 check -Tests Wattlands.Hud   # nur eine Testgruppe
.\Scripts\windows.ps1 check -NoBuild            # ohne C++-Build
```

Von Hand sind es dieselben beiden Aufrufe:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" `
  WattlandsEditor Win64 Development -project="C:\Wattlands\Wattlands.uproject" -WaitMutex

& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  "C:\Wattlands\Wattlands.uproject" -ExecCmds="Automation RunTests Wattlands; Quit" `
  -unattended -nopause -nullrhi -nosound -nosplash -abslog="C:\Wattlands\Saved\Check\tests.log"
```

Im Log zählen, wie oft `Result={Success}` steht; am Mac sind es 116 Tests. Keine Zeile mit
`Result={Fail` oder `Result={Error`, und am Ende muss `TEST COMPLETE. EXIT CODE: 0` stehen — fehlt
sie in einem Lauf ohne Testfehler, ist der Editor mitten im Lauf abgestürzt (ein fehlgeschlagener
Test beendet ihn ebenfalls mit Code 1).

Nicht Teil von `windows.ps1 check` sind die Screenshot- und Platzierungsläufe aus `check.sh`: sie
brauchen eine GPU und zwanzig Minuten. Wer sie will, nimmt die Befehle aus `Scripts/check.sh`
(Abschnitt „Screenshot", `-RenderOffScreen` und `-wlshot` funktionieren auf Windows; die Bilder
landen in `Saved\Screenshots\WindowsEditor`).

## 7. Paket bauen

```powershell
.\Scripts\windows.ps1 package
```

Das Skript baut die Spiel-Fassung, kocht und staged die Inhalte mit `RunUAT.bat BuildCookRun`,
kopiert `Saved\StagedBuilds\Windows` nach `Dist\Windows` und legt daneben
`Dist\wattlands-<Version>-win64.zip`. Gestartet wird es über `Wattlands.exe`.

Von Hand sind es dieselben zwei Aufrufe wie im Skript: erst das Spiel bauen, dann kochen und staged
kopieren.

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" `
  Wattlands Win64 Development -project="C:\Wattlands\Wattlands.uproject" -NoUBTMakefiles -WaitMutex
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
  -project="C:\Wattlands\Wattlands.uproject" -noP4 -platform=Win64 -clientconfig=Development `
  -skipbuild -cook -stage -pak -unattended -utf8output
```

`-NoUBTMakefiles` gehört an den `Build.bat`-Aufruf (`RunUAT` kennt den Schalter nicht): UBT löst die
Platzhalter aus `RuntimeDependencies` in `Wattlands.Build.cs` nur beim Schreiben seines Makefiles auf,
sonst reist die alte Workout-Liste (`Workouts/*.zwo`) mit.

Die Mac-Schritte aus `Scripts/package_mac.sh` (PlistBuddy für die Version, Bluetooth-Text, ad-hoc
Signatur mit `Config/Mac/Wattlands.entitlements`, Startskript) entfallen auf Windows vollständig. Aus
`ProjectVersion` in `Config/DefaultGame.ini` kommen nur der Name des Zips und die Anzeige im Spiel;
die Windows-exe trägt wie auf dem Mac die Version der Engine. Das Zip entpackt direkt in den
Zielordner (der Mac-Zip legt dagegen einen Ordner `Mac` an).

Wie auf dem Mac liegt `trainer_bridge.py` neben der exe, damit die UDP-Brücke ohne den Quellbaum
startbar ist (Abschnitt 9). `ant_bridge.py` bleibt draußen — ANT+ braucht zusätzlich libusb.

## 8. Inhalte neu bauen (nur wenn `Content/` fehlt)

Reihenfolge wie in `Scripts/build_all.sh`, hier mit Windows-Pfaden. `Scripts\windows.ps1` deckt das
nicht ab — es braucht zusätzlich Blender, ffmpeg und Pillow, und die Karten entstehen im Editor:

```powershell
$P = "C:\Wattlands"
$UE = "C:\Program Files\Epic Games\UE_5.8"
$EDITOR = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
# wie in build_all.sh: erst der Editor-Build, sonst startet der erste -ExecutePythonScript ohne Module
& "$UE\Engine\Build\BatchFiles\Build.bat" WattlandsEditor Win64 Development -project="$P\Wattlands.uproject" -WaitMutex
py -3 -I "$P\Scripts\fetch_assets.py"
py -3 -I "$P\Scripts\make_ads.py"
py -3 -I "$P\Scripts\make_rider_textures.py"
py -3 -I "$P\Scripts\make_bike_textures.py"
# Blender-Modelle (Räder, Fahrer, Figuren, Häuser, Fahrzeuge), je mit --out wie in build_all.sh
blender -b --python-exit-code 1 --python "$P\Scripts\make_car_models.py" -- --src "$P\RawAssets\Vehicles\Free Low Poly Vehicles Pack by Rgsdev" --out "$P\RawAssets\Models\Vehicles"
# … make_rider_model.py, make_bike_models.py, people_mocap.py, make_people_models.py, make_rocketbox_people.py, make_jungle_models.py,
#    make_sella_models.py, make_village_models.py (Argumente stehen in Scripts/build_all.sh)
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_assets.py" -unattended -nopause -nullrhi -nosplash
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\setup_materials.py" -unattended -nopause -nullrhi -nosplash
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_music.py" -unattended -nopause -nullrhi -nosplash
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_space_kit.py" -unattended -nopause -nullrhi -nosplash
py -3 -I "$P\Scripts\make_space_textures.py"
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\setup_space.py" -unattended -nopause -nullrhi -nosplash
# build_maps.py bricht ab, wenn die Zieldatei noch existiert: nur die Karten löschen, die neu gebaut werden
$env:WL_MAPS = "Sella"                  # Komma-Liste; leer baut nichts, weil die .umap noch daliegt
foreach ($M in $env:WL_MAPS -split ",") { Remove-Item (py -3 -I "$P\Scripts\world_path.py" file $M) -ErrorAction SilentlyContinue }
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\build_maps.py" -unattended -nopause -nullrhi -nosplash
```

Die Fotos der Welten für das Menü (`RawAssets\WorldShots\*.png` → `import_worldshots.py`) nimmt
`Scripts/worldshots.sh` auf dem Mac auf; auf Windows ist es ein Spielstart je Welt, die Aufnahme-
punkte und Ansichten stehen als Tabelle oben in jenem Skript:

```powershell
& "$UE\Engine\Binaries\Win64\UnrealEditor.exe" "$P\Wattlands.uproject" /Sella/Maps/Sella -game `
  -DisablePython -RenderOffScreen -windowed -ResX=1600 -ResY=900 -wlwatts=250 -wlstartkm=2.5 `
  -wlshot=25 -wldetail=4 -wlview=7 -wlpostcard -wlnoble -nosound -nosplash -unattended
# danach das neueste Bild aus Saved\Screenshots\WindowsEditor nach RawAssets\WorldShots\Sella.png
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_worldshots.py" -unattended -nopause -nullrhi -nosplash
```

## 9. Was auf Windows (noch) nicht geht

Bluetooth ist seit 12.8 auch auf Windows nativ gebaut: `Source/Wattlands/Windows/WLBleWin.cpp` löst die
Stub-Fassung aus `WLBle.cpp` ab, spricht WinRT an (Radsuche über den Advertisement-Watcher, Dienste und
Charakteristiken, Abos auf Fitness Machine, Cycling Power, Herzrate und Speed/Cadence, Control Point mit
ERG/Steigung/Spindown, Click-Fernbedienung) und trifft dieselben Entscheidungen wie
`Mac/WLBleMac.mm`; die Paketformate bleiben in `WLBleParse.h` geteilt. **Gelaufen ist dieser Weg noch auf
keinem Windows-Rechner** — geprüft wurde er gegen die WinRT-Doku, gebaut wird er mit `WindowsApp.lib`
(`Wattlands.Build.cs`). Wenn die Gerätewahl im Spiel nichts findet, ist das der erste Punkt zum Melden; der
Rückfall ist die UDP-Brücke wie bisher: `py -3 -m pip install bleak`, dann `py -3 Scripts\trainer_bridge.py`
vor dem Spiel starten (`bleak` läuft auf Windows über WinRT). Im Entwicklermodus geht es auch ohne beides
mit `-wlwatts=250`.

Windows-Eigenheit: Das Spiel merkt sich ein Gerät an seiner Bluetooth-Adresse (der Mac bekommt von
CoreBluetooth eine feste Kennung je Gerät). Pulsgurte, die mit wechselnder Adresse werben, erscheinen
deshalb nach einer Weile als neues Gerät in der Liste und werden nicht von selbst wieder verbunden —
dann im Menü Geräte neu wählen.

- **Trainer und Sensoren über die Brücke.** `Scripts\ant_bridge.py` (ANT+) braucht zusätzlich libusb und
  ist ungetestet.
- **Mac-Skripte.** `check.sh`, `build_all.sh`, `package_mac.sh` und `worldshots.sh` sind zsh; für
  Windows gibt es `Scripts\windows.ps1` (Build, Tests, Paket). Die Video- und Messskripte
  (`make_demo_video.sh`, `make_route_video.sh`, `perf_*.sh`) bleiben Mac-only — sie greifen auf
  `pmset`, `pgrep` und macOS-Schriften zurück.
- **`Scripts/.venv`** ist ein macOS-Venv (155 `.so`, dazu die Symlinks) und bleibt deshalb schon beim
  Packen draußen (Abschnitt 2); auf Windows eine eigene anlegen (`py -3 -m venv Scripts\.venv`,
  `Scripts\.venv\Scripts\python.exe -m pip install bleak`) und den Interpreter entsprechend
  aufrufen. Für Build und Paket wird sie nicht gebraucht.
- **`RawAssets/`** liegt nicht im Archiv. Ein Teil davon holen die Skripte selbst (die CC0-Pakete
  `fetch_assets.py`, die Human-Base-Meshes `make_rider_model.py`), der Rest — Weltfotos, Musik,
  Vorlagen für die Blender-Modelle — fehlt ohne die Dateien, und `Content/` lässt sich dann nicht
  vollständig neu erzeugen (Abschnitt 8).

## 10. Kontrolle nach dem Start

- `Saved\Logs\Wattlands.log`: beim Öffnen von `/Sella/Maps/Sella` steht dort eine Zeile
  `WL road network: … route 49,8 km` (die Zahlen hängen an `Scripts/sella_route.json`); im Log darf
  keine Zeile mit `Error:` stehen (die bekannten `LogTemp: Error test`-Zeilen der Engine-Tests
  zählen nicht).
- Menü und eine Runde fahren (`-wlwatts=250`), auf DirectX 12 dieselbe Bildrate wie auf dem Mac
  anstreben — das ist die eigentliche Frage hinter 12.3.
