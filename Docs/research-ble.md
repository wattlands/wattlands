# Recherche: native Bluetooth-Anbindung

Stand 19.10.2026. Markierungen: **[E]** im Engine-Quellcode (UE 5.8) geprüft, **[D]** Doku/Quelle, **[U]** ungeprüft.

## Objective-C++ im Spielmodul

- UBT kompiliert `.mm` als Objective-C++ **[E]** (`UEBuildModuleCPP.cs`, `AppleToolChain.cs`).
  Datei in einen Unterordner `Mac/` legen: UBT lässt Plattformordner auf anderen Plattformen automatisch weg **[E]**.
- ARC aus lassen. `bEnableObjCAutomaticReferenceCounting` gilt für das ganze Modul und verträgt sich nicht mit Shared PCHs
  (`ModuleRules.cs`) **[E]**. Die Engine nutzt manuelles `release` (Vorbild `AvfMediaCaptureHelper.cpp`) **[E]**.
- Framework: `if (Target.Platform == UnrealTargetPlatform.Mac) PublicFrameworks.Add("CoreBluetooth");` **[E]**
- Systemheader zwischen `Apple/PreAppleSystemHeaders.h` und `Apple/PostAppleSystemHeaders.h` einbinden **[E]**.
- Die Engine selbst nutzt CoreBluetooth nirgends **[E]**. Vorbild für Delegate plus eigene Dispatch-Queue: `Plugins/Media/AvfMedia/.../AvfMediaCaptureHelper.cpp` **[E]**.

## Berechtigung (TCC)

- **Editor:** `UnrealEditor.app` enthält `NSBluetoothAlwaysUsageDescription` schon **[E]**. Das Projekt muss dort nichts tun.
- **Gepacktes Spiel:** `Build/Mac/Resources/Info.Template.plist` einmal von UBT erzeugen lassen, den Schlüssel ergänzen und committen.
  Die Einstellung heißt `TemplateMacPlist` in `BaseEngine.ini` **[E]**.
  *Umgesetzt am 28.10.2026 anders:* `Scripts/package_mac.sh` setzt den Text beim Signieren in die `Info.plist` des
  fertigen Pakets (`Config/Mac/Wattlands.entitlements`, s. u.) — der Vorlagenweg entfällt damit.
  Achtung Sandbox: `PremadeMacEntitlements=Sandbox.Server.entitlements` aktiviert die App-Sandbox **[E]**. Dann braucht es zusätzlich
  `com.apple.security.device.bluetooth` **[U]**, oder man nutzt `Unrestricted.entitlements` **[E]**.
  Für Shipping gilt ein eigener Schlüssel: `ShippingSpecificMacEntitlements=Sandbox.NoNet.entitlements` (`BaseEngine.ini`,
  `XcodeProject.cs`) **[E]**. Diese Datei erlaubt weder Bluetooth noch Netzwerk, also auch nicht den UDP-Fallback.
  Deshalb auch diesen Schlüssel überschreiben (betrifft auch 12.1).
  *Geprüft am 28.10.2026:* Unter der Sandbox antwortet CoreBluetooth ohne das Recht mit „unsupported“, nicht mit
  „unauthorized“ (`WL BLE state Bluetooth nicht verfügbar`); mit `com.apple.security.device.bluetooth` und Nutzungstext
  meldet es „bereit“ und findet Geräte **[E]**.
- Der erste `CBCentralManager` löst die Abfrage aus. Bis zur Antwort ist der Zustand „unauthorized“ oder unbekannt, das muss
  `centralManagerDidUpdateState` behandeln **[U]**. Aus dem Terminal gestartet fragt macOS für das Terminal **[D]**.
  Für autonome Läufe muss die Abfrage also vorher einmal interaktiv bestätigt sein.

## Threading

- `CBCentralManager initWithDelegate:queue:` mit eigener serieller `dispatch_queue_create`. Nicht die Main-Queue nehmen,
  denn auf dem Mac ist der Game-Thread nicht der Cocoa-Main-Thread **[E]** (`CocoaThread.h`).
- Übergabe an den Game-Thread: `std::atomic<float>` für Watt, Kadenz und Puls plus `std::atomic<double>` für den letzten Datenzeitpunkt.
  Der Game-Thread pollt wie heute beim UDP-Weg. `TAtomic` ist veraltet **[E]**.
- Vom Game-Thread zum Gerät (Steigung, ERG): `dispatch_async(Queue, ^{ ... })` mit kopierten Werten.
- Beenden: `delegate = nil`, dann `dispatch_sync(Queue, ^{})` zum Leeren der Queue, dann `release`.
  Das `CBPeripheral` stark halten (`retain`), sonst bricht die Verbindung ab **[U]**.
  Ein erneutes `connectPeripheral` in `didDisconnect` reicht für Auto-Reconnect, weil es kein Timeout hat **[U]**.

## Minimaler Entwurf

| Datei | Inhalt |
|---|---|
| `WLBleParse.h/.cpp` | reine Parser ohne Plattformcode |
| `Tests/WLBleParseTest.cpp` | Testfälle wie in `trainer_bridge.py --selftest`, dazu CP, HR und Kadenz |
| `Mac/WLBleMac.mm` | ObjC-Delegate und Implementierung von `FWLBle` |
| `WLPowerSource.h/.cpp` | neue Klasse `UWLBlePower : UWLPowerSource` (atomics lesen, `SetGrade` sendet 0x11) |

- `UWLTrainerPower` (UDP) bleibt als Fallback.
- Kein Interface und keine Factory, solange es nur eine Implementierung gibt.

## Protokolle (little-endian)

- **FTMS Indoor Bike Data 0x2AD2:** Flags `u16`, danach in dieser Reihenfolge:
  - bit0 = 0 → Geschwindigkeit `u16`
  - b1 Durchschnittsgeschwindigkeit `u16`
  - **b2 Kadenz `u16` × 0,5**
  - b3 Durchschnittskadenz `u16`
  - b4 Distanz `u24`
  - b5 Widerstand `s16`
  - **b6 Leistung `s16`**

  Deckt sich mit `parse_indoor_bike_data`.
- **FTMS Control Point 0x2AD9:** Zuerst Indications abonnieren. Befehle:
  - `0x00` Steuerung anfordern
  - `0x05 s16` Zielleistung (ERG)
  - `0x11 s16 Wind (0,001 m/s), s16 Steigung (0,01 %), u8 Crr (0,0001), u8 Cw (0,01 kg/m)`
    Cw ist ½·ρ·CdA in kg/m, **nicht** CdA in m². Siehe `trainer_bridge.py`: 51 entspricht 0,51 kg/m.

  Antwort: `0x80 <op> <ergebnis>`, 0x01 = OK.
- **Cycling Power 0x2A63:** Flags `u16`, Leistung `s16` immer ab Offset 2. Danach:
  - b0 Balance +1
  - b2 Drehmoment +2
  - b4 Rad +6
  - **b5 Kurbel: `u16` Umdrehungen, `u16` Zeit in 1/1024 s**
- **CSC 0x2A5B:** Flags `u8`; b0 Rad +6; b1 Kurbel wie bei CP.
- **Puls 0x2A37:** Flags `u8`; bit0 ? `u16` : `u8` ab Offset 1.
- **Kadenz aus Kurbeldaten:** `(u16)(Revs - PrevRevs) * 60 * 1024 / (u16)(Time - PrevTime)`.
  Überläufe fängt der Cast auf `u16` ab.
  Nur rechnen, wenn sich die Ereigniszeit geändert hat: Sensoren wiederholen sonst die alte Zeit, das wäre eine Division durch 0.
  Bis dahin den alten Wert behalten; ohne neues Ereignis nach etwa 3 s die Kadenz auf 0 setzen.

## ANT+ (2.7)

- Realistischster Weg: eine Brücke mit `openant` (Python, libusb, ANTUSB2/ANTUSB-m-Stick) und demselben UDP-Protokoll wie
  `trainer_bridge.py` **[D]** (https://github.com/tuna-f1sh/openant). Der Stick kann nur von einer App gleichzeitig genutzt werden.
- Das ANT+-Mitgliedschaftsprogramm endete am 30.06.2025. Die Profile laufen unter dem ANT+ Adopter Agreement,
  der Netzwerkschlüssel darf nicht veröffentlicht werden **[D]** (https://developer.garmin.com/ant-program/licensing/).
- Natives libusb in C++ lohnt sich nur, wenn das Spiel wirklich ohne Python ausgeliefert wird.
