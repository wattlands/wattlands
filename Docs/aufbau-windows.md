# Project on a Windows machine (and in an external Windows VM)

State 29.12.2026 (UE 5.9, Win64 package). The path is **archive on the Mac → copy → build and package
on Windows**: `make sourcearchive` makes one zip, `make release` is the one command on Windows. Checked
against the code on 12.11.2026 and updated 29.12.2026. The first package was built on Windows on 29.12.2026;
the game itself has not been played through there yet. Where that matters it says so.

Short path:

```
Mac:  commit, then `make sourcearchive`            -> Dist/wattlands-<version>-src.zip (~9 GB)
VM:   install UE 5.9, VS 2022, Python 3.13, GNU make, Inno Setup (downloads, nothing copied)
      copy the zip in, unpack to C:\Wattlands (short path)
      cd C:\Wattlands && make release              -> Dist\wattlands-<version>-win64-setup.exe
                                                      and Dist\wattlands-<version>-win64-content.zip
                                                      (Dist\Content\windows\ as one file; unpack it in Dist/Content)
back: only those two outputs (the installer for the download, the packs for the website)
```

## 1. What gets copied

One file: `Dist/wattlands-<version>-src.zip` from `make sourcearchive`. It holds every tracked file at
HEAD (`Wattlands.uproject`, `Config/`, `Source/`, `Scripts/`, `Workouts/`, `Assets/`, `Docs/`, …;
about 57 MB) plus `Content/` (9.1 GB) and `Plugins/Worlds/*/Content` (79 MB), which are not in git.

| Not in the archive | Why |
|---|---|
| `RawAssets/` (8.2 GB) | only for rebuilding `Content/` (`build_all.sh`); not needed to build or package |
| `.git/` | only if you want to commit in the VM (copy it next to the unpacked tree) |
| `Saved/`, `Intermediate/`, `Binaries/`, `DerivedDataCache/`, `Dist/` | build output |
| `Scripts/.venv/` | macOS venv; not needed to build or package (Abschnitt 9) |

`Content/` is `.uasset`/`.umap` that is already compressed, so the zip stays about 9 GB — nothing
smaller is possible without leaving assets out. Everything else (UE 5.9, Visual Studio, Python) is
downloaded inside the VM, not copied.

`make sourcearchive` packs **HEAD only**: uncommitted changes stay out (the target prints a note).

## 2. Pack the archive (Mac)

```sh
cd <Projektordner>
git status          # commit first; uncommitted changes are not in the zip
make sourcearchive  # -> Dist/wattlands-<version>-src.zip
```

It runs `git archive HEAD` and adds `Content/` and `Plugins/Worlds/*/Content` with `bsdtar` (about three
minutes). Not with `zip`: the macOS version does not mark file names as UTF-8, Windows garbled the Cyrillic
texture names of `Content/Fab/Models/boat_motor`, and the first Windows package lacked those five textures.
Unpack every new archive into a **new, empty folder**, or the garbled files of the old one stay in `Content/`.

## 3. Get the archive into the VM

- **VM on the same Mac** (Parallels, VMware, UTM): share the project folder or `Dist/`, no copy at all.
- **Remote / cloud VM**: upload the zip to cloud storage or your server and pull it in the VM with
  `curl.exe -L -o C:\wl-src.zip <url>` (curl is built into Windows); RDP drive redirection or a USB
  stick works too. Downloading in the VM is usually faster than copying to it.
- The zip is plain (no resource forks, path lengths fine on exFAT/NTFS). Unpack to a **short path**,
  e.g. `C:\Wattlands` — Unreal writes paths like
  `Intermediate\Build\Win64\x64\UnrealEditor\Development\Wattlands\Module.Wattlands.cpp.obj`, and
  libraries under `C:\Users\…` get long fast. The zip has no top-level folder, so create the folder
  first and extract into it (`tar` is built into Windows 10+ and faster than `Expand-Archive`):

  ```powershell
  New-Item -ItemType Directory -Force C:\Wattlands | Out-Null
  tar -xf C:\wl-src.zip -C C:\Wattlands
  ```

  Long paths in Windows (`HKLM\SYSTEM\CurrentControlSet\Control\FileSystem\LongPathsEnabled=1`)
  help, but the short path is the safer half.

## 4. Prepare the VM

- Windows 11 x64, DirectX-12 GPU (needed to start the game for a smoke test), 32 GB RAM recommended,
  **120 GB free**: UE 5.9 about 50 GB, Visual Studio about 15 GB, the unpacked project 9 GB, build and
  cook output about 15 GB, `Dist` about 3 GB.
- **Epic Games Launcher** with **Unreal Engine 5.9** — exactly that version, it is
  `"EngineAssociation": "5.9"` in `Wattlands.uproject`. If the engine is not under
  `C:\Program Files\Epic Games\UE_5.9`, set `UE_ROOT` before calling make/scripts in that terminal:
  `$env:UE_ROOT = "D:\Epic\UE_5.9"`.
- **Visual Studio 2022** (17.14 or newer) or **2026** with the workload *Game development with C++*
  (*Spieleentwicklung mit C++*): MSVC (x64) v14.44 (from 14.44.35211) or v14.50 (from 14.50.35723),
  not 14.51 (blocks UE 5.9), and a Windows SDK from 10.0.22621. No separate .NET SDK: UnrealBuildTool
  brings its own runtime (`Engine\Binaries\ThirdParty\DotNet`).
- **Python 3.13 or newer** (python.org, *Add python.exe to PATH*) — `make release` needs it for
  `content_package.py`; the script prefers `py -3`. For `make test` also
  `py -3 -m pip install pillow numpy` (three texture selftests import them at start).
- **Inno Setup** 6.3 or newer for the installer: `winget install --id JRSoftware.InnoSetup -e -s winget`.
- **GNU make** (optional): `winget install GnuWin32.Make`, then a new terminal so PATH sees it. On
  Windows only `make release` and `make test` work (`make` alone and `make help` fail in cmd because
  they call `sed`/`cut`). Without make, the same commands work directly in PowerShell:

  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File .\Scripts\windows.ps1 package  # = make release
  powershell -NoProfile -ExecutionPolicy Bypass -File .\Scripts\windows.ps1 check    # = make test
  ```

  Neither Cygwin nor WSL: Cygwin's make/POSIX paths fight the Windows Unreal tools, and WSL is Linux —
  it has no MSVC or Win64 Unreal toolchain and cannot build this project.
- PowerShell scripts are blocked by default (`Restricted`) and a browser-downloaded zip carries
  Mark-of-the-Web. `make release` and the direct call above pass `-ExecutionPolicy Bypass`; only for
  calling `Scripts\windows.ps1` directly as `.\Scripts\windows.ps1` run once:

  ```powershell
  Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
  Unblock-File .\Scripts\windows.ps1
  ```

- Only if `Content/` has to be rebuilt: **Blender** in `PATH` and **ffmpeg** (`winget install ffmpeg`).

Die `.uproject` und die Target-Dateien kennen keine Plattformbeschränkung; Windows nutzt die
Zielplattform aus `[/Script/WindowsTargetPlatform.WindowsTargetSettings]` in `Config/DefaultEngine.ini`:
DirectX 12 mit SM6 (nötig für Nanite), DirectX 11 mit SM5 als Rückfall. Mac-Abschnitte in `Config/DefaultEngine.ini`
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
   & "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" `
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
(wird beim Start geleert). Aus dem Projektordner ruft `make test` genau das auf (`-Tests Wattlands`).

```powershell
.\Scripts\windows.ps1 check                     # Build, Python, alle Automation-Tests
.\Scripts\windows.ps1 check -Tests Wattlands.Hud   # nur eine Testgruppe
.\Scripts\windows.ps1 check -NoBuild            # ohne C++-Build
```

Von Hand sind es dieselben beiden Aufrufe:

```powershell
& "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" `
  WattlandsEditor Win64 Development -project="C:\Wattlands\Wattlands.uproject" -WaitMutex

& "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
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
den Installer `Dist\wattlands-<Version>-win64-setup.exe`. Die Content-Packs liegen zusätzlich als eine Datei in
`Dist\wattlands-<Version>-win64-content.zip` (auf dem Mac in `Dist/Content` entpacken). Gestartet wird es über `Wattlands.exe`.
Seit 130.7 kocht es wie `package_mac.sh` chunked (Content-Packs, `Docs/konzept-inhalt-download.md`):
`content_package.py lists` und `chunk-mode on` vor dem Cook, `chunk-mode off` auf jeden Fall danach
(`finally`), dann `content_package.py dist <Version> Saved\StagedBuilds\Windows Dist\Content\windows`
(für `https://wattlands.fun/content/windows/`; der Ordner muss wie `content/` hochgeladen werden, die
Pak-Sets zuerst, `index.json` zuletzt). In `Dist\Windows` und im Installer bleibt nur chunk 0 (Core, Menü und
gemeinsame Assets) — das Paket startet damit auf dem Ladebildschirm und lädt die Packs beim ersten Start.
`-prereqs` legt `vc_redist.x64.exe` nach `Engine\Extras\Redist\en-us`; `Wattlands.exe` startet ihn, wenn die
VC++-Laufzeit fehlt. Das Skript bricht ab, wenn er oder die SM6-Shader im Staging fehlen. `Wattlands.pdb` kommt
nicht in den Installer, sondern nach `Dist\Symbols\<Version>-win64\`: je Release aufheben, Absturzberichte brauchen sie.
`Engine\Build\InstalledProjectBuild.txt` im Paket lässt das Spiel nach `%LOCALAPPDATA%\Wattlands\Saved` speichern statt
in den Programmordner; Kontrolle: im Log steht `Installed Engine Build: 1`.

**Installer** (since 30.12.2026 instead of a zip). `Scripts\windows_installer.iss` needs Inno Setup 6.3 or newer
(`winget install --id JRSoftware.InnoSetup -e -s winget`); the script stops right at the start without it. The setup installs for the
current user to `%LOCALAPPDATA%\Programs\Wattlands` without an administrator prompt, German or English, with start menu entry,
optional desktop icon and uninstaller. An update installs over the old version; the uninstaller asks whether profile, rides
and downloaded worlds go too (default no, a silent uninstall keeps them). Both ask to close a running game first (mutex `WattlandsRunning`). It is not signed, so SmartScreen warns.

Auf Windows ist `make release` der eine Befehl dafür (ruft `windows.ps1 package` auf); ohne make
geht derselbe Aufruf direkt in PowerShell (Abschnitt 4).

Von Hand sind es dieselben Aufrufe wie im Skript: erst Editor und Spiel bauen, dann kochen und staged
kopieren; dazu kommen `py -3 -I Scripts\content_package.py lists`, `chunk-mode on` vor dem Cook,
`chunk-mode off` danach und `content_package.py dist` (siehe Skript).

```powershell
& "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" `
  WattlandsEditor Win64 Development -project="C:\Wattlands\Wattlands.uproject" -WaitMutex
& "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" `
  Wattlands Win64 Development -project="C:\Wattlands\Wattlands.uproject" -NoUBTMakefiles -WaitMutex
& "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
  -project="C:\Wattlands\Wattlands.uproject" -noP4 -platform=Win64 -clientconfig=Development `
  -skipbuild -cook -stage -pak -prereqs -unattended -utf8output `
  "-AdditionalCookerOptions=-DisablePlugins=AllToolsets,MCPClientToolset,AIModuleToolset"
```

`-NoUBTMakefiles` gehört an den `Build.bat`-Aufruf (`RunUAT` kennt den Schalter nicht): UBT löst die
Platzhalter aus `RuntimeDependencies` in `Wattlands.Build.cs` nur beim Schreiben seines Makefiles auf,
sonst reist die alte Workout-Liste (`Workouts/*.zwo`) mit.

Die Mac-Schritte aus `Scripts/package_mac.sh` (PlistBuddy für die Version, Bluetooth-Text, ad-hoc
Signatur mit `Config/Mac/Wattlands.entitlements`, Startskript) entfallen auf Windows vollständig. Aus
`ProjectVersion` in `Config/DefaultGame.ini` kommen nur Name und Version des Installers und die Anzeige im Spiel;
die Windows-exe trägt wie auf dem Mac die Version der Engine.

Wie auf dem Mac liegt `trainer_bridge.py` neben der exe, damit die UDP-Brücke ohne den Quellbaum
startbar ist (Abschnitt 9). `ant_bridge.py` bleibt draußen — ANT+ braucht zusätzlich libusb.

## 8. Inhalte neu bauen (nur wenn `Content/` fehlt)

Reihenfolge wie in `Scripts/build_all.sh`, hier mit Windows-Pfaden. `Scripts\windows.ps1` deckt das
nicht ab — es braucht zusätzlich Blender, ffmpeg und Pillow, und die Karten entstehen im Editor:

```powershell
$P = "C:\Wattlands"
$UE = "C:\Program Files\Epic Games\UE_5.9"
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
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\setup_materials.py" -unattended -nopause -RenderOffScreen -nosplash
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_music.py" -unattended -nopause -nullrhi -nosplash
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\import_space_kit.py" -unattended -nopause -nullrhi -nosplash
py -3 -I "$P\Scripts\make_space_textures.py"
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\setup_space.py" -unattended -nopause -RenderOffScreen -nosplash
# 116.3: after the last import, or the imported models are grey in the game (import_animals.py and import_scifi_kit.py before it, as in build_all.sh)
& $EDITOR "$P\Wattlands.uproject" -ExecutePythonScript="$P\Scripts\set_material_usage.py" -unattended -nopause -nullrhi -nosplash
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
`Mac/WLBleMac.mm`; die Paketformate bleiben in `WLBleParse.h` geteilt. **Gebaut ist dieser Weg seit dem
29.12.2026 auf Windows, mit einem echten Gerät gelaufen noch nicht** — geprüft wurde er gegen die WinRT-Doku,
gelinkt wird er mit `WindowsApp.lib` (`Wattlands.Build.cs`). Wenn die Gerätewahl im Spiel nichts findet, ist das der erste Punkt zum Melden; der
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
