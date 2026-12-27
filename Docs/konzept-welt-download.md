# Konzept: Welten zum Herunterladen

Welten lassen sich mit ihren Routen unabhängig vom Projekt erstellen, damit die Basis schlank bleibt;
angeboten werden sie einzeln zum Download.

## 1. Ziel und Entscheidungen

Eine neue Welt wird getrennt vom Basisspiel gebaut, als eigener Pak auf die Webseite gelegt (69.7), im Menü
geladen und ohne Neustart der Basis eingehängt. Die Basis wächst dadurch mit neuen Welten nicht weiter.

| Frage | Entscheidung (8.11.2026) |
|---|---|
| Vertrieb | Seit 69.7 als einfache Dateien auf der Webseite, `https://wattlands.fun/worlds/` (Entscheidung vom 24.12.2026), ohne Spielserver und ohne Konto; das Relay kann sie zum Testen ausliefern. Steam und andere Stores spielen keine Rolle |
| Wer baut Welten | Nur wir, im selben Repo. Es gibt kein Modder-SDK |
| Bestehende Welten | Zehn eingebaute Welten bleiben in der Basis. Ladbar werden neue Welten und die Sella Ronda (Entscheidung vom 23.12.2026) |
| Erste Download-Welt | Sella Ronda, `Plugins/Worlds/Sella`, ab Basis 1.3 (69.6). Bisher nur für den Mac gepackt: `package_world.sh` kennt nur diese Plattform, einem Windows-Spiel wird die Welt nicht angeboten |

## 2. Ausgangslage

- Die Weltliste ist hart codiert: `WLWorldList()` in `Source/Wattlands/WLWorlds.h` (Map, Name, Freischaltstufe,
  Akzentfarbe). Genutzt wird sie in `WLHud.cpp`, `WLHudWidget.cpp`, `WLNet.cpp` und `WLBike.cpp`.
- Geladen wird mit `OpenLevel(Map)` in `WLHud.cpp` (über den Ladebildschirm) und `WLBike.cpp`.
  Das Menübild kommt per Textpfad aus `/Game/WorldShots/<Map>`.
- Die Maps stehen von Hand in `+MapsToCook`, Textpfad-Assets in `+DirectoriesToAlwaysCook`
  (`Config/DefaultGame.ini`). `Scripts/package_mac.sh` erzeugt einen Pak-Satz (`.pak`/`.ucas`/`.utoc`), die gepackte App hat
  rund 2,4 GB.
- Es gibt keine Plugins, kein Chunking, keine GameFeatures und keine Primary-Asset-Labels.
- **Was hilft:** Routen sind schon Daten. `AWLRoad` baut Straße, Netz und Routen zur Laufzeit aus seinen
  UPROPERTYs (`Seed`, `ShapePoints`, `bShapeIsOutAndBack`, `Segments`, Streu-Ebenen). In der Map liegt nur
  das eine Actor-Objekt plus die gebackene Landschaft. Eine Welt braucht keinen eigenen Code, solange sie
  ohne Sonderzweige wie `bStation` auskommt.
- **Größen pro Welt:** Die Map mit Landschaft hat 10–61 MB. Dazu kommen nur die weltspezifischen Assets;
  der große PolyHaven-Bestand (1,5 GB) wird geteilt.

## 3. Welt = Content-Plugin

Jede ladbare Welt liegt als reines Content-Plugin im Repo:

```
Plugins/Worlds/<Id>/
  <Id>.uplugin          CanContainContent: true, ExplicitlyLoaded: true, EnabledByDefault: false, keine Module
  world.json            Manifest (Abschnitt 4)
  Content/Maps/<Id>.umap
  Content/WorldShot.uasset
  Content/...           nur Assets, die sonst keine Welt nutzt
```

- Geteilte Assets (PolyHaven, AmbientCG, Bikes, Rider, People, Materials, Musik) bleiben in der Basis.
  Das Plugin verweist nur darauf.
- Der Mount-Punkt ist `/<Id>/`, die Map heißt also z. B. `/SellaRonda/Maps/SellaRonda`.

**Regeln für ladbare Welten**

1. Kein weltspezifischer C++-Code. Alles Besondere ist Daten auf `AWLRoad` oder ein Feld im Manifest.
   Braucht eine Welt doch neuen Code, kommt er generisch in die Basis (geschaltet über ein Flag), und
   die Welt verlangt eine Basis-Release, die diesen Code hat.
2. Keine Textpfade (`LoadObject("/Game/…")`) auf Assets der Welt. Die Map referenziert ihre Assets
   direkt, dann packt der Cooker sie mit ein.
3. Die Welt-ID ist eindeutig, unveränderlich und gleichzeitig der Plugin-Name, der Server-Datenname und
   die Kennung im HELLO.

## 4. Manifest `world.json`

```json
{
  "id": "SellaRonda",
  "name": "Sella Ronda",
  "version": 1,
  "baseRelease": "1.2",
  "unlockLevel": 0,
  "accent": [0.35, 0.6, 0.9],
  "map": "/SellaRonda/Maps/SellaRonda"
}
```

- Die Felder entsprechen `FWLWorld` und ersetzen für Download-Welten den Eintrag in `WLWorldList()`.
- `version` zählt Neubauten derselben Welt hoch, damit das Spiel Updates erkennt.
- `baseRelease` ist die Basis-Release, gegen die der Pak gebaut wurde (Abschnitt 5).

## 5. Bauen

**Basis.** `package_mac.sh` bekommt einen Release-Parameter und ruft BuildCookRun mit
`-createreleaseversion=<ver>` auf. Die Release-Daten (`Releases/<ver>/`) kommen ins Repo bzw. werden
gesichert. Ohne sie lässt sich keine Welt mehr gegen diese Basis bauen.

**Welt.** Vorlage: `Scripts/templates/world_plugin/` (`world.uplugin.in`, `world.json.in`,
`Config/DefaultGame.ini.in`, `__ID__`/`__NAME__`/`__RELEASE__` als Platzhalter). Neues Skript
`Scripts/package_world.sh <Id> [<ver>]`:

0. Plugin aus der Vorlage anlegen (`Plugins/Worlds/<Id>/`), Id und Basis-Release einsetzen. Der Descriptor
   bleibt im Repo **inaktiv** (`ExplicitlyLoaded: true`, `EnabledByDefault: false`).
1. Map bauen: `build_maps.py` mit `WL_MAPS=<Id>`. Der Builder schreibt in den Plugin-Pfad statt nach
   `/Game/Maps` (seit 69.3: `map_path()`, sobald `Plugins/Worlds/<Id>/<Id>.uplugin` existiert; der Builder
   heißt wie die Id).
2. Weltbild machen (`worldshots.sh`) und ins Plugin importieren. (Noch offen, siehe 6b.)
3. DLC-Cook: `RunUAT BuildCookRun -DLCName=<Id> -BasedOnReleaseVersion=<ver> -cook -stage -pak`, davor
   **temporär** das Plugin einschalten und `ExplicitlyLoaded` auf `false` setzen (sonst sieht der Cooker den
   Inhalt nicht), danach zurücknehmen. Der Cooker packt nur, was in der Basis-Release fehlt.
4. Ausgabe nach `Dist/Worlds/<Id>/<version>/`: **`<Id>Wattlands-Mac.pak` und `.ucas`/`.utoc`** (IoStore ist
   an; das Pak allein enthält nur die Nicht-IoStore-Dateien), dazu `world.json` (der Cook legt es nicht mit
   ins Pak) und je Datei `size` und `sha256` im Index.

**Grenze:** Ein Welt-Pak gehört zu genau einer Basis-Release. Ändert ein Basis-Release geteilte Assets
oder Klassen, müssen die Welten neu gebaut werden. `package_world.sh` macht das pro Welt in einem Lauf;
bei wenigen Welten ist das billig. Erst wenn die Liste lang wird, lohnt eine Prüfung, ob sich eine
Welt mit der neuen Basis überhaupt geändert hat.

## 6. Ausliefern

Statische Dateien, kein eigener Dienst. Since 69.7 they lie on the website (`https://wattlands.fun/worlds/`, the list as
`index.json`); the relay still serves the same paths for tests:

| Pfad | Inhalt |
|---|---|
| `GET /worlds` | Liste der Manifeste (`{"worlds": [...]}`), jede angebotene Version mit `files` (`name`, `size`, `sha256`) |
| `GET /worlds/<Id>/<version>/<Id>Wattlands-<Platform>.{pak,ucas,utoc}` | der Pak-Satz (IoStore ist an), je Datei mit `size` und `sha256` |
| `GET /worlds/<Id>/<version>/world.json` | das Manifest, damit der Store es ohne Pak lesen kann |

- Ausliefern tut seit 69.4 der Relay selbst (6c); über HTTPS, sobald es öffentlich wird. Ein CDN braucht es
  erst, wenn die Last es verlangt.
- Bezahlung: offen. Standard ist ein freier Download. Soll eine Welt am bezahlten Konto hängen, prüft
  der Server das Konto vor der Auslieferung des Paks; am Spiel ändert das nichts.

## 6a. Erprobt: Spike als Content-Plugin (26.11.2026)

Vorlage: `Scripts/templates/world_plugin/` (Descriptor, Manifest, Plugin-Config mit `__ID__`-Platzhaltern).
Der Spike lief mit der Platzhalterwelt „Spike"; ihre Map war ein Duplikat der Wüste aus einem Einmal-Skript,
weil `build_maps.py` den Plugin-Pfad erst mit 69.3 lernt. Der Descriptor der Vorlage bleibt **inaktiv**
(`ExplicitlyLoaded: true`, `EnabledByDefault: false`) — so gehört er ins Repo.

```sh
# 1. Spiel-Target. Der xcodebuild-Aufruf ist der Fallback aus package_mac.sh (Zeilen 18-26), der auf diesem
#    Mac nötig ist: UBT ruft xcodebuild selbst auf und scheitert an "Touch UBT generated tiles".
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" Wattlands Mac Development -project="$PWD/Wattlands.uproject" \
  -NoUBTMakefiles -WaitMutex
UBT_NO_POST_DEPLOY=true UE_XCODE_BUILD_MODE=PostBuildSync xcodebuild build \
  -workspace Intermediate/ProjectFiles/Wattlands_Mac_Wattlands.xcworkspace -scheme Wattlands \
  -configuration Development -destination 'generic/platform=macOS' \
  CODE_SIGN_ALLOW_ENTITLEMENTS_MODIFICATION=YES -allowProvisioningUpdates UE_XCODE_BUILD_MODE=PostBuildSync
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" Wattlands Mac Development -project="$PWD/Wattlands.uproject" \
  -SkipBuild -WaitMutex

# 2. Basis-Release (8:56 min, App 2,4 GB)
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PWD/Wattlands.uproject" -noP4 -platform=Mac \
  -clientconfig=Development -skipbuild -cook -stage -pak -unattended -utf8output -createreleaseversion=1.1

# 3. Welt-Cook (56 s). Davor das Plugin temporär in Wattlands.uproject eintragen und im Descriptor
#    ExplicitlyLoaded auf false setzen, danach beides zurücknehmen.
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PWD/Wattlands.uproject" -noP4 -platform=Mac \
  -clientconfig=Development -skipbuild -cook -stage -pak -unattended -utf8output \
  -DLCName=Spike -BasedOnReleaseVersion=1.1
```

Ergebnisse:

- **Release-Daten:** Für den Welt-Cook braucht es nur `Releases/1.1/Mac/AssetRegistry.bin` (1,1 MB) und
  `Metadata/` (2,6 MB). Die 1,8 GB `Wattlands-Mac.{pak,ucas,utoc}`, die der Release-Lauf dort ablegt, sind
  nicht nötig — ohne sie kocht der DLC-Lauf identisch (getestet). Zu sichern sind also die 3,7 MB Registry,
  nicht 1,8 GB.
- **Der Cooker sieht den Weltinhalt nur bei eingehängtem Plugin.** Mit `ExplicitlyLoaded: true` bleibt der
  Inhalt ungesehen (`Unable to generate long package name … kein Child eines vorhandenen Verknüpfungspunkts`,
  Pak 1,3 kB). Der Welt-Cook schaltet deshalb temporär ein (`EnabledByDefault`/`.uproject`) und
  `ExplicitlyLoaded` aus.
- **Ausgabe ist ein Dateisatz**, kein einzelner Pak: `.pak` 3.569 B, `.ucas` 32.533.856 B (32,5 MB Inhalt),
  `.utoc` 13.002 B. `world.json` legt der Cook nicht mit ab — 69.3 kopiert es daneben.
- **Einhängen von Hand:** der Pak-Satz in `Wattlands.app/Contents/UE/Wattlands/Content/Paks/` wird beim Start
  eingehängt (`LogPakFile: Mounting pak file …SpikeWattlands-Mac.pak`, dazu der IoStore-Container). Die Map lud
  und fuhr: `WL signs: … (Spike)`, `WL routes: Runde 11.4 km/46 m elev …`, `WL Dev: shot at 2.737 km`.
  **Aber** das gelang in einer Basis, die das Plugin kannte: Der Pak bringt den Mount-Punkt `../../../` mit,
  die Pfade darin lauten `Wattlands/Plugins/Worlds/Spike/Content/…`, und erst der registrierte Plugin-Inhalt
  macht daraus `/Spike/`.
- **Empfohlener Weg, noch nicht ausgeführt:** `UWLWorldStore` hängt den Pak-Satz selbst mit eigenem
  Mount-Punkt ein (`FPakPlatformFile::Mount(PakPath, 0, TEXT("/<Id>/"))`), ohne dass die Basis das Plugin
  kennt. Das ist in 69.4 zu bauen und mit einer Basis **ohne** `Plugins/Worlds/` zu belegen. Offen dabei: die
  `AssetRegistry.bin` des Pak-Satzes wird beim Plugin-Weg automatisch gemergt, beim manuellen Mount nicht —
  dafür muss der Store sie selbst nachladen (Soft-Refs im Menü). Der Mount-Punkt ist immer `/<Id>/`, nie `/`.
- **Die Basis nimmt Welt-Plugins mit:** `Manifest_UFSFiles_Mac.txt` des Basis-Stagings führt
  `Wattlands/Plugins/Worlds/Spike/Spike.uplugin` und `…/Config/DefaultGame.ini`. 69.3 muss `Plugins/Worlds/**`
  aus dem Basis-Staging ausschließen und im Manifest prüfen, dass keine Welt und keine Welt-Map darin steht.
- **Zweiter Cook kocht nur die Differenz:** nach einem `-createreleaseversion`-Lauf entstand ohne die Option
  ein 10,6-MB-`.pak` statt des 1,9-GB-`.ucas` samt Inhalt. Vor einem vollen Basis-Pak also `Releases/` und
  `Saved/StagedBuilds/` leeren oder die Option mitgeben.
- **`baseRelease` hat eine Quelle:** `ProjectVersion` in `Config/DefaultGame.ini` (1.2; 1.1 trug den Spike 69.1). `-createreleaseversion`
  und `world.json` leiten daraus ab; die laufende Basis-Release muss das Spiel kennen, sonst kann 69.4
  „Update nötig“ nicht entscheiden.

## 6b. Build (69.3, 5.12.2026)

- **`Scripts/package_world.sh [--cook-only] <Id> [<Release>]`** führt die Schritte 0, 1, 3 und 4 aus Abschnitt 5
  aus: Plugin aus der Vorlage (nur wenn es fehlt), `cook-mode on` (Eintrag in `Wattlands.uproject`,
  `ExplicitlyLoaded: false`; gezielte Textersetzung, eine Falle nimmt beides auch nach einem Fehler oder einem
  Signal zurück — nachgewiesen nach einem gescheiterten Cook und mit einem Probelauf ohne Unreal, der das Skript
  per `SIGINT`/`SIGTERM`/`SIGHUP` an die Prozessgruppe abbricht), Map mit `build_maps.py` ins Plugin, DLC-Cook mit
  `-DLCName=<Id> -BasedOnReleaseVersion=<Release>`, `cook-mode off`, Ausgabe nach `Dist/Worlds/<Id>/<version>/`.
  `WL_RELEASES=<Ordner>` nimmt die Release-Daten aus einem anderen Ordner (`-basedonreleaseversionroot`).
- **`Scripts/world_package.py`** (Selbsttest in `check.sh --py`): `cook-mode on|off`, `dist` (Pak-Satz kopieren,
  `world.json` = Manifest des Plugins mit `baseRelease` des Cooks und `files` je Datei mit `name`, `size`,
  `sha256`; `ParseManifest` ignoriert das zusätzliche Feld; dieselbe Version gegen eine andere Basis bricht ab) und
  `check-base`.
- **`build_maps.py`**: `map_path()` legt die Map einer Welt mit Plugin unter `/<Id>/Maps/<Id>` an, die
  eingebauten bleiben in `/Game/Maps`; `new_map()` bricht ab, wenn `new_level` scheitert (sonst speichert der
  Builder seine Actors in die zuletzt offene Map); ein voller Lauf ohne `WL_MAPS` überspringt
  Welten mit Plugin.
- **`package_mac.sh`**: Der Release-Parameter ist seit 98.1 `ProjectVersion` (eine Quelle für `baseRelease`).
  Die 1-GB-Untergrenze ist ersetzt durch `world_package.py check-base` auf den Staging-Manifesten: jede Map aus
  `MapsToCook` steht als `.umap` drin, jeder Ordner aus `DirectoriesToAlwaysCook` mit mindestens einer Datei,
  keine Datei unter `Plugins/Worlds/`.
- Ids: reservierte Mount-Punkte lehnt das Skript ab; eine Id wie eine eingebaute Welt (so der Nachweis unten)
  ergibt nur einen Testbau, denn `WLWorlds::Merge` ignoriert einen Download mit dem Namen einer eingebauten Welt.

**Nachweis.** Wegwerf-Welt „Desert" (Plugin aus der Vorlage, Builder der Wüste; danach wieder entfernt):

- Gegen `Releases/1.2` scheitert der Cook: `Uncooked Engine or Game content …/Content/Materials/SSP_RiderSkin.uasset
  is being referenced by DLC!` (dazu `M_RiderHair`, `T_RiderHair_N/M`). `Content/` ist seit der Basis 1.2
  gewachsen; eine Welt lässt sich nur gegen eine Basis kochen, die alle Assets hat, auf die sie verweist.
  Das Skript nennt diesen Fall jetzt in der Fehlermeldung. **Für 69.6 heißt das: erst eine neue Basis-Release
  (`ProjectVersion` hochzählen, `package_mac.sh`), dann die Welt dagegen kochen.**
- Darum eine Wegwerf-Basis „693" aus dem aktuellen Stand nach `/private/tmp` (`-createreleaseversion=693
  -createreleaseversionroot=… -stagingdirectory=…`, 5 min, `.ucas` 1.956.332.928 B), mit dem inaktiven Plugin
  `Plugins/Worlds/Desert` auf der Platte und frisch gebautem Spiel-Target: `check-base` grün, keine Datei unter
  `Plugins/Worlds/` im Staging — die inaktive Welt gelangt also nicht in die Basis. `Releases/1.2`, das
  Basis-Staging 1.2 und `Dist/wattlands-1.2-mac.dmg` sind unverändert (sha256 vor und nach dem Lauf gleich).
- `WL_RELEASES=/private/tmp/…/Releases ./Scripts/package_world.sh Desert 693`: 80 s (Map etwa 45 s, Cook etwa 35 s),
  `Dist/Worlds/Desert/1/` mit `DesertWattlands-Mac.pak` 3.586 B, `.ucas` 32.534.000 B, `.utoc` 13.006 B und
  `world.json` (`baseRelease: "693"`, sha256 je Datei, mit `shasum` gegengeprüft). `Wattlands.uproject` danach
  unverändert, Descriptor wieder `ExplicitlyLoaded: true`.

**Offen für 69.4 ff.:**

- Weltbild (Schritt 2): `worldshots.sh` kennt nur `Content/Maps`; `/<Id>/WorldShot` fehlt im Pak, das Menü hat
  für Download-Welten noch kein Bild (69.5/69.6).
- Schritt 5 (Kantentabelle → `<Id>.json` im Relay-Datenordner) und der Index `/worlds/index.json` aus den
  `world.json`-Dateien in `Dist/Worlds` gehören zum Server-Teil von 69.4. (Der Index ist umgesetzt als `GET /worlds`,
  6c; Schritt 5 braucht eine fahrbare Download-Welt und bleibt für 69.6.)
- Einhängen ohne Plugin in der Basis (eigener Mount-Punkt, AssetRegistry nachladen) ist weiter unbelegt (6a).
  (Seit 69.4 gebaut und bis zum eingehängten Pak belegt, 6c.)
- Nur Mac (`PLATFORM` in `world_package.py`, `ponytail:`); Windows-Welten brauchen die Plattform als Parameter,
  `world.json` dann `size`/`sha256` je Plattform (Abschnitt 6), und `dist` darf nicht mehr den ganzen Ordner
  `<Id>/<version>/` ersetzen, sonst löscht ein Windows-Lauf den Mac-Satz daneben.

## 6c. Store (69.4, 5.12.2026)

- **Spiel** (`UWLWorldStore`, `WLWorldStore.h`): Index über die HTTP-Adresse von `UWLNet`, nur über TLS oder
  Loopback (der Index ist der Vertrauensanker); Download je Datei auf dem HTTP-Thread direkt in
  `Saved/Worlds/<Id>/<version>/<Datei>.tmp` und in SHA-256 (OpenSSL der Engine), Prüfung von Größe und Hash, dann
  Umbenennen; `world.json` zuletzt. Welten mit fremder `baseRelease` lädt der Store nicht und hängt sie nicht ein
  (`NeedsUpdate`). `WLWorldList()` enthält nur eingehängte Welten und wird nur zwischen zwei Levels neu gebaut.
- **Einhängen, berichtigt gegenüber 6a/7:** der Pfad in `FPakPlatformFile::Mount` ist ein Dateisystem-Pfad, kein
  Paketpfad. Der Pak behält seinen gekochten Mount-Punkt `../../../` (darin `Wattlands/Plugins/Worlds/<Id>/Content/…`),
  eingehängt über `FCoreDelegates::MountPak` mit Reihenfolge 0; der Paket-Mount-Punkt `/<Id>/` kommt von
  `FPackageName::RegisterMountPoint("/<Id>/", Plugins/Worlds/<Id>/Content/)` — dasselbe, was der Plugin-Manager
  für ein Content-Plugin tut, ohne dass die Basis das Plugin kennt. Die `AssetRegistry.bin` des Paks wird nicht
  nachgeladen (`ponytail:`; `OpenLevel` und `LoadObject` brauchen sie nicht).
- **Nachweis.** Automatisierte Tests `Wattlands.WorldStore.*` (Index und jede Art kaputter Einträge, Zustände samt
  fremder Basis, Dateinamen, Größen-/Hash-Prüfung mit Umbenennen bzw. Verwerfen, SHA-256-Testvektoren in Stücken,
  eigener gegen fremden Mount-Punkt). Läufe im Editor gegen einen Relay auf Loopback (`--worlds` mit dem
  Pak-Satz „Desert", Basis „693" aus 6b, `-wlworldtest=Desert`):
  1. ohne weitere Option: Index mit einer Welt, Zustand `NeedsUpdate`, kein Download (Basis 1.2 ≠ 693);
  2. mit `-UsePaks` und `ProjectVersion=693` (`-ini:Game:[…GeneralProjectSettings]:ProjectVersion=693`): 3 Dateien,
     32.550.592 B in 0,3 s geladen und geprüft, installiert, `LogPakFile: Mounted Pak file …DesertWattlands-Mac.pak,
     mount point: '../../../'`, wieder ausgehängt, Ordner gelöscht, Zustand danach `Download`;
  3. wie 2, aber ein Byte der `.utoc` auf dem Server verändert (Größe gleich): `sha256 … the index says …`,
     Zustand `Failed`, Versionsordner gelöscht.
- **Nicht belegt:** IoStore-Container und Laden der Map. Der Editor hat für gekochte Pakete keinen IoStore-Weg
  (nur die `.pak` wurde eingehängt, `map not found`), das braucht eine gepackte Basis, deren `baseRelease` zum
  Welt-Pak passt — gehört zu 69.6, das ohnehin eine neue Basis-Release braucht (6b).

### 6d. What 69.6 showed (24.12.2026)

- **First download world:** the Sella Ronda left the base (`Plugins/Worlds/Sella`, id `Sella`, so rides, records and the
  relay's data stay valid). Base 1.3 is cooked without it; the world's pak set is 84,877,556 bytes, cooked in 47 s.
- **Shared content only one world uses:** a DLC cook stops at `/Game` content the base has not cooked.
  `-DLCIncludeEngineContent` lets it go into the world's pak instead (`/Game/Sella/Houses`, the Fab cliff rock).
- **Shaders:** the pak brings its own shader library. The engine opens it only for an enabled plugin, so
  `UWLWorldStore::Mount` does it.
- **Packaged app against a local relay:** offer in the menu, download, `sha256`, mount and map load in the same process,
  mount again at the next start, online ride with two riders in sight, "download update" for a version 2, and a version
  for base 1.4 left alone. Not tried: a relay on the internet over TLS, Windows.
- **Editor toolsets** in `Wattlands.uproject` bring the game feature plugins, whose missing asset manager rule fails the
  cook; both packaging scripts switch them off for the cook (`-DisablePlugins`).

## 7. Laden im Spiel

Neues `UWLWorldStore` als `UGameInstanceSubsystem`:

1. **Index holen** über `FHttpModule` (gehört zur Engine). Schlägt das fehl, zeigt das Menü nur die
   installierten Welten.
2. **Herunterladen** nach `Saved/Worlds/<Id>/<version>/`, zuerst als `.tmp`, dann `sha256` prüfen und
   erst danach umbenennen. Ein abgebrochener Download hinterlässt also nie einen halben Pak.
3. **Einhängen** (umgesetzt in 69.4 anders als hier geplant, siehe 6c): den Pak-Satz mit eigenem Mount-Punkt `/<Id>/` einhängen
   (`FPakPlatformFile::Mount(PakPath, Order, MountPoint)`, je Datei des Satzes), die `AssetRegistry.bin` des
   Pak-Satzes nachladen. Die Basis braucht dafür weder Plugin noch Descriptor (Spike-Ergebnis, 6a; seit 69.4 bis
   zum eingehängten Pak belegt, IoStore und Map-Laden stehen mit 69.6 aus, 6c). Alternative, falls Welten doch als
   Plugins verteilt werden: `IPluginManager::AddToPluginsList` + `MountExplicitlyLoadedPlugin`, dann muss die
   Basis das Plugin aber kennen.
4. **Beim Start** werden alle installierten Welten eingehängt, deren `baseRelease` zur laufenden Basis
   passt. Passt sie nicht, steht die Welt als „Update nötig“ im Menü.
5. **Entfernen** hängt die Welt aus und löscht `Saved/Worlds/<Id>/`.

**Weltliste** (umgesetzt in 69.2, `WLWorlds.cpp`, Tests `Wattlands.Worlds.*`). `WLWorldList()` liefert „eingebaut + installiert“:

- `FWLWorld` bekommt `MapPath` (voller Pfad), `bDownloadable` und `Version`.
- `OpenLevel` in `WLHud.cpp` und `WLBike.cpp` nutzt `MapPath` statt des Kurznamens.
- Das Weltbild kommt bei Download-Welten aus `/<Id>/WorldShot`.

**Menü** (umgesetzt in 69.5, `WLHud.cpp`/`WLHudWidget.cpp`). Die Weltauswahl zeigt unter Bühne und Streifen
die Angebote aus dem Index, mit Größe und „Enter: laden“; während des Downloads steht dort „Lädt … N %“ und im
Zeilenfeld ein Fortschrittsbalken. „Update nötig“ steht bei fremder `baseRelease` (gesperrt), eine neuere Version
desselben Anbieters als „Enter: Update laden“. Entf (auf der Mac-Tastatur Backspace) entfernt eine installierte
Download-Welt auf der Bühne oder in einer Zeile, die der Index als installiert führt (auch „nicht eingehängt“),
außer sie ist gerade geladen; sie verschwindet von der Bühne und steht sofort wieder als Angebot da, solange der
Index geladen ist, die Weltliste folgt mit dem nächsten Level. Eine in derselben Sitzung installierte Welt lädt über „installiert · Enter: laden“.
Die Freischaltstufe gilt wie bei eingebauten Welten.

## 8. Multiplayer

- Die Welt-ID im HELLO ist die Plugin-ID. Chat, Rennen und Sichtfilter laufen weiter je Welt.
- Wer eine Welt nicht installiert hat, sieht deren Fahrer nicht; das ist bei verschiedenen Welten heute
  schon so.

## 9. Risiken

| Risiko | Gegenmittel |
|---|---|
| Mount zur Laufzeit verhält sich in UE 5.8 anders als erwartet | Spike 69.1: der Plugin-Weg ist belegt; der eigene Mount-Punkt ist seit 69.4 gebaut und im Editor bis zum eingehängten Pak belegt, IoStore und Map-Laden im Paket stehen mit 69.6 aus (6c); der Plugin-Weg bleibt der Ausweg |
| Welt-Pak passt nach einem Basis-Update nicht mehr | `baseRelease` im Manifest, Hinweis „Update nötig“, `package_world.sh` baut neu |
| Release-Daten der Basis gehen verloren | `Releases/<ver>/Mac/AssetRegistry.bin` und `Metadata/` sichern (3,7 MB; die 1,8 GB Pak-Dateien daneben sind neu erzeugbar), sonst lässt sich keine Welt mehr bauen |
| Welt braucht doch eigenen Code | Regel 1: generisch in die Basis, Welt verlangt die neue Basis-Release |
| Manipulierter oder kaputter Download | `sha256` aus dem Index über HTTPS prüfen; Pak-Signatur erst, wenn es nötig wird |

## 10. Ablauf

- **69.1 Spike:** Platzhalter-Welt als Content-Plugin bauen, DLC-Cook gegen eine Basis-Release, den
  Pak in der gepackten Basis von Hand einhängen und fahren. Damit ist der Mount-Weg entschieden.
- **69.2 Weltliste aus Manifesten:** `FWLWorld.MapPath`, Manifest lesen, eingebaute und installierte
  Welten zusammenführen. Test für Parsen und Zusammenführen.
- **69.3 Build:** `package_world.sh`, Release-Parameter in `package_mac.sh`, Builder schreibt in den
  Plugin-Pfad, Ausgabe nach `Dist/Worlds`.
- **69.4 `UWLWorldStore` und Server:** Index, Download, `sha256`, Einhängen, Entfernen; `/worlds` auf
  dem Server.
- **69.5 Menü:** Laden, Fortschritt, Entfernen, „Update nötig“.
- **69.6 Erste Download-Welt** (Sella Ronda oder die nächste neue Welt) über den ganzen Weg ausliefern
  und online fahren.

**Abnahme:**

- Die gepackte Basis enthält die Download-Welt nicht und bleibt gleich groß.
- Das Menü zeigt die Welt mit „Laden“. Nach dem Download vom lokalen Server ist sie fahrbar, mit
  Routen und Segmenten.
- Eine Online-Fahrt dort wird vom Relay angenommen.
- `./Scripts/check.sh` ist grün.
