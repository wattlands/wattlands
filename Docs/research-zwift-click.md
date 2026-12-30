# Research: Zwift Click and the Zwift accessory BLE protocol

Date: 2026-12-28. Markers: **[E]** verified in source code or captured frame data read for this note,
**[D]** documented in a primary/authoritative source (Zwift, FCC, vendor blog), **[U]** unverified,
single-source, or conflicting reports. Sources are linked inline; all GitHub links were read at HEAD on
2026-12-28.

Scope: the hardware sold as "Zwift Click" (especially the two-controller Click v2), its Bluetooth LE
services, handshake, message formats and how it relates to the Click v1 code already in this repo.

## 1. What hardware "Zwift Click with two remotes" is

Zwift has shipped three controller families that share the same "Zwift Accessory Protocol" (ZAP) GATT
layout. Only **Zwift Click v2** is a *Click* product with two controllers; it replaced both the original
single-unit Click and the Zwift Play controllers in September 2025 [D:
<https://zwiftinsider.com/click-v2-announced/>, <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html>].

| Product | Units | Buttons | BLE message type | Encryption | FCC model / ID |
|---|---|---|---|---|---|
| Zwift Click v1 (2023) | 1 | `+`, `−` | `0x37` | plain by default; some units also/only offer ECDH + AES-CCM (see §3) | Z006 / 2A4DF-Z006 [D: <https://fccid.io/2A4DF-Z006>] |
| **Zwift Click v2 (Sept 2025)** | **2 (left + right)** | left: `← ↑ → ↓ −`; right: `A B Y Z +` | `0x23` | plain; refuses encrypted session; left pod needs periodic Zwift app unlock | Z007 / 2A4DF-Z007 [D: <https://fccid.io/2A4DF-Z007>] |
| Zwift Play (2022/23) | 2 (left + right) | D-pad, A/B/Y/Z, on/off, two analog paddles | `0x07` | ECDH P-256 + AES-256-CCM (plain `RideOn` also reported after reset) | Z003 ("Bluetooth Games Controller") [D: <https://fccid.io/2A4DF-Z003>] |
| Zwift Ride / Ride V2 (2024/25) | 2 handlebar pads | 18 buttons + analog shift paddles | `0x23` | plain; Ride V2 (fw ≥ 1.3) needs daily Zwift unlock like Click v2 | Z005 / 2A4DF-Z005 [D: <https://fccid.io/2A4DF-Z005>] |

Zwift Insider's announcement uses "Click v2" as its own shorthand; Zwift's support pages call the
products "Zwift Click V2" and "Zwift Click V1" [D:
<https://zwift.helpjuice.com/zwift-click-getting-started/using-your-zwift-click>].

### Click v2 in the box and button layout

- Two controllers (one left, one right), four handlebar straps, two soft rubber mounting pads, paperwork
  [D: <https://zwiftinsider.com/click-v2-announced/>,
  <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html>].
- "The left module has four arrow buttons"; "the right module has colored Y, Z, A, B buttons, a plus
  button, and a small speaker grille" [D: <https://zwiftinsider.com/click-v2-announced/>].
- "The left controller has black buttons; the right controller has colorful buttons." [D:
  <https://support.zwift.com/en_us/-H1pXM6Zp>]
- The left `−` shifts down (easier gear), the right `+` shifts up (harder); left/right arrows steer;
  `A` selects/turns, `B` goes back / opens the menu, `Y` uses a power-up, `Z` returns a Ride On
  [D: <https://zwiftinsider.com/click-v2-announced/>,
  <https://zwift.helpjuice.com/zwift-click-getting-started/using-your-zwift-click>].
- Each unit takes a CR2032 coin cell (four tiny screws per side), claimed ~100 h [D:
  <https://zwiftinsider.com/click-v2-announced/>; battery type/screws also reported in DC Rainmaker
  comments, <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html>].
- Launched 4 Sept 2025, shipping 9 Sept 2025, bundled with Zwift Cog v2 upgrade kits and Zwift Ready
  trainers at $/£/€ 49.99; not sold standalone at launch [D:
  <https://zwiftinsider.com/click-v2-announced/>].
- "Bluetooth connectivity only"; "The two units are bridged together, so they use only 1 Bluetooth
  connection" [D: <https://zwiftinsider.com/click-v2-announced/>]. See §5 for what this means on the
  air: both pods still advertise as separate peripherals, and third-party hosts connect to either or
  both.
- Zwift's own support page lists the Click V2 with ten button labels: A, B, Y, Z, Left, Up, Right,
  Down, +, − [D: <https://zwift.helpjuice.com/zwift-click-getting-started/using-your-zwift-click>].

### How to tell which Click the user has

| Observation | Click v1 | Click v2 |
|---|---|---|
| Units seen in a BLE scan | one `Zwift Click` | two `Zwift Click` advertisements (may repeat/alternate) |
| Manufacturer data first byte after company `0x094A` | `0x09` (`BC1`) | `0x0A` right, `0x0B` left |
| Advertised vendor service | `00000001-19ca-4651-86e5-fa29dcdd09d1` (sometimes omitted in adv) | `0000fc82-0000-1000-8000-00805f9b34fb` (the `19ca` service is not advertised) |
| Button notification type | `0x37` (two fields, + and −) | `0x23` (32-bit bitmask) |
| Firmware seen in the field | `1.0.0` (and latest supported `1.1.0`) | `1.1.0` at launch, `1.2.0` seen later |
| Hardware revision | `A.0` | `B.0` |
| GATT characteristics `0100`, `0101`, `0102` | absent | present in the same vendor service (firmware/OAD + keep-awake) |

Sources: side bytes and services [D/E:
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>,
<https://github.com/Atlanwhite147/openzclick/issues/3>,
<https://github.com/jasasonc/clickbridge/blob/main/src/clickbridge/protocol.py>,
<https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>]; firmware versions [D:
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_click.dart>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_clickv2.dart>,
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>,
<https://github.com/Atlanwhite147/openzclick/issues/3>].

The advertised name is literally `Zwift Click` for both generations and both v2 pods; no left/right
or version suffix has been observed [D/E:
<https://github.com/Atlanwhite147/openzclick/issues/3> ("advertising name `Zwift Click`"),
<https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_side.dart>
("Two pods advertise the same name — `Zwift Click`")]. One secondary research note claims a
`Zwift Click 8D38` name with a MAC suffix [D:
<https://github.com/lukasz-toporek/my-zwift-click/blob/main/docs/research.md>], but that is not
confirmed by any packet capture read here [U].

## 2. BLE services, characteristics and advertisements

### 2.1 Service and characteristic UUIDs

The Zwift Accessory Protocol ("ZAP") uses a 128-bit base `19ca-4651-86e5-fa29dcdd09d1` with a
numbered prefix per item [E/D:
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/device/common/ZapBleUuids.kt>,
<https://github.com/ajchellew/zwiftplay/blob/main/README.md>]:

| Role | UUID | Properties |
|---|---|---|
| Custom service (v1, Play, pre-2025 Ride) | `00000001-19ca-4651-86e5-fa29dcdd09d1` | primary service |
| Custom service advertised by Click v2 / newer Ride firmware | `0000fc82-0000-1000-8000-00805f9b34fb` | primary service; the `19ca` characteristics below are its children |
| Async channel — buttons, battery, status | `00000002-19ca-4651-86e5-fa29dcdd09d1` | Notify |
| Sync RX — host → device (handshake, commands) | `00000003-19ca-4651-86e5-fa29dcdd09d1` | Write / Write-Without-Response |
| Sync TX — device → host (handshake reply, indications) | `00000004-19ca-4651-86e5-fa29dcdd09d1` | Indicate, Read |
| Vendor-specific 5 | `00000005-19ca-4651-86e5-fa29dcdd09d1` | seen in Click v1 GATT table (with CCCD); not used |
| Vendor-specific 6 | `00000006-19ca-4651-86e5-fa29dcdd09d1` | Indicate, Read, Write, Write-Without-Response (Click v1/Play) |
| Click v2 pod firmware/OAD channels | `00000100-…`, `00000101-…`, `00000102-…` | Write + Notify (keep-awake / firmware update) |
| Battery Service | `0000180f-…` / Battery Level `00002a19-…` | read + notify; percentage |
| Device Information | `0000180a-…` (`2A29`, `2A25`, `2A26`, `2A27`) | manufacturer `Zwift Inc.`, serial, firmware, hardware |
| Generic Access | `00001800-…` | name `2A00`, appearance `2A01` = 964 (Gamepad), etc. |

Sources: [E/D:
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/device/common/ZapBleUuids.kt>,
<https://github.com/ajchellew/zwiftplay/blob/main/README.md>,
<https://github.com/jat255/zwift_click_handling/blob/main/bluetoothctl_characteristics.txt>,
<https://github.com/Atlanwhite147/openzclick/issues/3>,
<https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>,
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>].

Important detail for Click v2: the advertisement carries only `fc82`, never
`00000001-19ca-4651-86e5-fa29dcdd09d1` [E/D:
<https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_protocol.dart>,
<https://github.com/Atlanwhite147/openzclick/issues/3>]. A scan filtered on the `19ca` service will
silently find nothing on Click v2. Inside the `fc82` service, the characteristics still use the
`00000002/00000003/00000004-19ca-…` UUIDs, plus `00000100/00000101/00000102-19ca-…` [E/D:
<https://github.com/Atlanwhite147/openzclick/issues/3>].

The characteristic direction is easy to get backwards: `0003` is host → device (write), `0004` is
device → host (indicate reply), `0002` is device → host notifications [D:
<https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>].

### 2.2 Advertising data

Zwift's Bluetooth SIG company identifier is `0x094A` (2378), "Zwift, Inc." [E/D:
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>,
<https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>].

Makinolo's capture of the advertising manufacturer data (5 bytes):

```
[company_lo 0x4A] [company_hi 0x09] [type/side byte] [addr_lo] [addr_hi]
```

Type/side byte values [D/E:
<https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>,
<https://www.makinolo.com/blog/2024/07/26/zwift-ride-protocol/>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>]:

| Value | Device |
|---|---|
| `0x02` | Zwift Play right |
| `0x03` | Zwift Play left |
| `0x07` | Zwift Ride right |
| `0x08` | Zwift Ride left |
| `0x09` | Zwift Click v1 (`BC1`) |
| `0x0A` | Zwift Click v2 right |
| `0x0B` | Zwift Click v2 left |
| `0x0E` | Zwift Play with firmware 2 |

The side byte is the reliable way to tell Click v2 pods apart, because both advertise the same name
`Zwift Click`; some advertisements omit the name entirely [D/E:
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/ble_client.py>,
<https://github.com/climbingtornado/zwiftboard/blob/main/internal/zwift/protocol.go>].

## 3. Handshake, pairing, encryption and sleep

### 3.1 No BLE-level bonding

None of the Click/Play/Ride projects require OS-level Bluetooth pairing or bonding; they connect
directly over GATT. On Windows a pairing prompt can usually be dismissed [D:
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/README.md> (Platform notes)].
"Encrypted" below refers to the Zwift application-layer handshake, not BLE link security.

### 3.2 Plain ("unencrypted") handshake

Click v1 (plain mode) [D/E:
<https://github.com/ajchellew/zwiftplay/issues/3>,
<https://github.com/jat255/zwift_click_handling/blob/main/app.py>,
<https://github.com/benoitzelsmann/swift-click/blob/main/android/core/src/main/kotlin/org/swiftclick/core/ClickProtocol.kt>]:

1. Subscribe to `0002` notify (and, for the reply, `0004` indicate).
2. Write ASCII `RideOn` (`52 69 64 65 4f 6e`) to `0003` (write-without-response or with response).
3. The Click starts sending `0x37` button frames on `0002`.

Click v2 plain session, as measured by multiple independent implementations:

- Basic form: write `RideOn` to `0003`; the pod answers `RideOn` (six bytes, or `RideOn 02 03 C8 00 …`)
  on `0004`, then streams `0x23` button frames [D/E:
  <https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>,
  <https://github.com/Atlanwhite147/openzclick/issues/3>,
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>].
- Activation variants used in the field:
  - `zwiftboard`: write `RideOn 02 03`, then `00 08 00`, then `00 08 10` (100 ms apart); optionally
    `FF 04 00` as an ack when the device echoes `RideOn`; then write `RideOn` every 3 s as a liveness
    probe [E/D: <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>,
    <https://github.com/climbingtornado/zwiftboard/blob/main/internal/zwift/protocol.go>].
  - `clickbridge`: `RideOn 02 03`, then `FF 04 00` 300 ms later; no periodic `RideOn`
    [E/D: <https://github.com/jasasonc/clickbridge/blob/main/src/clickbridge/protocol.py>,
    <https://github.com/jasasonc/clickbridge/blob/main/README.md>].
  - `click2whoosh`: bare `RideOn`, then `FF 04 00` on the left pod
    [E/D: <https://github.com/NicolaM96/click2whoosh/blob/main/src/ble.py>].
- Locked/unpaired Click v2: sending an encrypted request gets only a bare `RideOn` receipt and the pod
  then stays silent on buttons; the plain handshake is required to open a session [D:
  <https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>,
  <https://github.com/Atlanwhite147/openzclick/issues/3>].
- Stop notice: while still connected, a locked/stopping pod sends `FF 05 00 EA 05 …` or
  `FF 05 00 FA 05 …` on the reply channel; `FF 04 00` is the ack that re-arms an already-unlocked pod;
  writing `0x18` (RESET) reboots the pod so it re-advertises and accepts a new session [E/D:
  <https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_protocol.dart>,
  <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>,
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>].
- `0xFF 03 …` on `0002` is described as a crypto challenge that an already-unlocked pod should be
  acknowledged for with `FF 04 00`; `0xFF 05 …` is treated as a routine battery/status frame [E/D:
  <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go> (asyncNotify)].
- `0x0F` (POWER_OFF) is answered NOT_SUPPORTED; `RESET` (`0x18`) is the working power-off-ish command
  [D: <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>,
  <https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>].

### 3.3 Encrypted handshake (Zwift Play; some Click v1 units)

Used by Zwift Play and documented by Makinolo and ajchellew [D/E:
<https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>,
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/crypto/ZapCrypto.kt>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>]:

1. Host generates a P-256 (prime256v1 / NIST P-256) key pair, takes the 64-byte uncompressed public
   key without the leading `0x04`, and writes to `0003`:
   `RideOn` + `01 02` (some tools use `00 09` and note the two bytes seem not to matter) + 64-byte
   host public key.
2. Device answers on `0004` (indicate): `RideOn` + `01 03` (or `00 09` / `02 03` depending on model)
   + 64-byte device public key.
3. Shared secret = ECDH (P-256). HKDF-SHA256 derives 36 bytes with salt = device public key || host
   public key: first 32 bytes = AES-256 key, last 4 bytes = IV prefix [D/E:
   <https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>,
   <https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_crypto.dart>].
   Discrepancy: Makinolo/jat255 mention `info = "handshake data"` / a non-empty info input, while
   openzclick and redfalcon6's working Click v1 implementation use empty info; redfalcon6 reports the
   working derivation is salt = device key || app key, empty info [U/D:
   <https://github.com/jat255/zwift_click_handling/blob/main/app.py> (info=b'handshake data'),
   <https://github.com/Atlanwhite147/openzclick/issues/3> (empty info, working), note the
   `HKDFKeyDerivator` bug comment there].
4. Each frame: `[counter 4 bytes] || ciphertext || MIC (4 bytes)`, AES-256-CCM with 4-byte tag and
   8-byte nonce = IV (4) || counter (4). Decryption uses the received counter bytes verbatim. Sources
   disagree on counter endianness when sending (Makinolo/jat255: little-endian; ajchellew's Java
   `putInt` and openzclick's Dart code: big-endian) [U/D:
   <https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>,
   <https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/crypto/ZapCrypto.kt>,
   <https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_crypto.dart>].
5. The plaintext starts with the message-type byte (e.g. `0x07` Play, `0x37` Click, `0x19` battery).

Click v1 and encryption — conflicting field reports:

- The repo currently assumes plain `RideOn` → plaintext `0x37` frames, which matches cagnulein's
  discovery (Feb 2024): "if i send `52 69 64 65 4f 6e` the click sends the data without any
  encryption!" [D/E: <https://github.com/ajchellew/zwiftplay/issues/3>, comment 2024-02-06], and the
  working implementations `jat255`, `thezenox`, `swift-click` [D/E:
  <https://github.com/jat255/zwift_click_handling/blob/main/app.py>,
  <https://github.com/thezenox/click2keyboard/blob/main/clickshift/protocol.py>,
  <https://github.com/benoitzelsmann/swift-click/blob/main/android/core/src/main/kotlin/org/swiftclick/core/ClickProtocol.kt>].
- One Click v1 (model Z006, firmware 1.0.0, hardware A.0) report says the opposite: "A bare `RideOn`
  gets no answer. It answers `RideOn 01 02` + the 64-byte app key with `RideOn 01 03` + its own key.
  After that, every frame is AES-CCM encrypted: `0x37` button frames … and `19 10 <level>` battery
  frames every 5 s." The same report says no Zwift account/unlock is needed on Click v1 [D:
  <https://github.com/Atlanwhite147/openzclick/issues/3>, comment by redfalcon6].
- Resolution: probe the device rather than assume by name — send the plain `RideOn`; if no frames
  arrive, try the encrypted handshake and decrypt. This is the model openzclick documents ("Encrypted
  / Plain / Silent") [D: <https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>].
  It is unknown whether the difference is firmware, hardware revision, or timing/platform [U].

Click v2 does **not** accept the encrypted session: an encrypted request returns only the bare
`RideOn` echo, no public key, and the pod stops talking until the plain handshake is sent [D:
<https://github.com/Atlanwhite147/openzclick/issues/3>,
<https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>].

### 3.4 The Click v2 daily unlock and sleep behaviour

- BikeControl documents that Click v2 left pod expects an encrypted handshake refreshed by the Zwift
  app about every 24 hours; once that lapses it stops sending button events roughly a minute after a
  connection opens. The right pod "never locked" and works without Zwift [D:
  <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>,
  <https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_clickv2_left_side.dart>,
  <https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_clickv2_right_side.dart>].
- Measured: left pod stops sending buttons ~51 s after connect unless unlocked, announces
  `ff 05 00 ea 05 <len> 0a 0c <serial> 10 <state> 18 <value> …` (state 0 at start, 1 at lock), and
  restarts only after `RESET` (`0x18`) [D:
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>].
- Counter-evidence: clickbridge "was tested on several days with no Zwift app installed, and both
  units worked for full rides" on Click v2; it still sends RESET if a unit stops after ~1 min [D:
  <https://github.com/jasasonc/clickbridge/blob/main/README.md>]. So the lock is not deterministic
  across units/firmware [U].
- Sleep: without Zwift, a Click v2 pod switches itself off about 60 s after its last button press;
  writes to the command channel (`RideOn`, requests, keepalive) do not prevent it. On a right pod the
  link dropped ~65–72 s after the last button regardless of `RideOn` keepalive [D/E:
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>,
  <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>,
  <https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>].
- Keep-awake: writing a sequence to the firmware-update/OAD characteristics `00000102-…` ← `01`,
  `00000100-…` ← 18-byte message, `00000102-…` ← `03` keeps a right pod on for ~944 s per run;
  renewed every 5 minutes [D/E:
  <https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>,
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>]. This uses the
  firmware-update mechanism; swift-click warns it "can erase the secondary firmware slot", long-term
  effects unknown [D: <https://github.com/michalbychawski/zwift-click-bridge/blob/main/README.md>,
  <https://github.com/benoitzelsmann/swift-click/blob/main/README.md>]. For a game, the safer policy
  is to let the pod sleep/reconnect or accept the ~1 min drops rather than poke OAD [U, design
  recommendation].
- `zwiftboard` reboots an idle pod proactively with a single `0x18` after ~55 s of button silence,
  then reconnects when it advertises again [E/D:
  <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>].
- Firmware updates only via Zwift Companion; BikeControl warns not to update unless it recommends it,
  because updates can alter the protocol [D:
  <https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>,
  <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>]. BikeControl treats Ride
  firmware > 1.2.0 as server-locked/unsupported; a DC Rainmaker commenter claims a recent Click v2
  firmware introduced encryption to block third-party apps [D/U:
  <https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/firmware_support.dart>,
  <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html> (comment #59)].

## 4. Message formats (notifications on `0002`)

Every plaintext notification starts with a one-byte message type, followed by a protobuf body (except
the single-byte empty message) [E/D:
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/device/common/ZapConstants.kt>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_device.dart>].

### 4.1 Message types

| Byte | Meaning | Notes |
|---|---|---|
| `0x37` (55) | Click v1 keypad | protobuf fields, see §4.2 |
| `0x23` (35) | Click v2 / Ride keypad | protobuf field 1 = 32-bit bitmask, see §4.3 |
| `0x07` (7) | Zwift Play keypad | protobuf fields, see §4.4 |
| `0x19` (25) | Battery / status | `19 10 <percent>` for Click v1; field 2 = percent [D: <https://github.com/jat255/zwift_click_handling/blob/main/app.py>, <https://github.com/Atlanwhite147/openzclick/issues/3>] |
| `0x15` (21) | Empty / idle | single byte, sent ~1 Hz on Play; nothing happened |
| `0xFE` | Disconnect | one byte |
| `0x3C` (60) | GET response | reply to `00 08 00`, contains "Zwift SF2", address, hardware version [D: <https://www.makinolo.com/blog/2024/07/26/zwift-ride-protocol/>] |
| `0xFF 0x03 …` | Crypto challenge | on Click v2; ack with `FF 04 00` [E/D: <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>] |
| `0xFF 0x05 …` | Stop / lock status | `FF 05 00 EA 05` / `FF 05 00 FA 05`; also used for battery/status [E/D: <https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_protocol.dart>, <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>]. **Measured on a real pair (28.12.2026):** only `FF 05 00 EA 05 <len> <protobuf>` is the lock notice (field 2 = state, 0 at the start, 1 at ~51 s with field 3 = 900); `FF 05 00 FA 05 …` arrives every ~3 s from both pods as a heartbeat (right `… 10 13 18 45`, left `… 20 5A 28 64 …`) and must be ignored. Both pods relay each other's `0x23` frames (a right-pod `Z` press also appears on the left connection ~50 ms later). |
| `0x18` (write) | RESET | reboot pod; `0x0F` POWER_OFF unsupported |

### 4.2 Click v1 — type `0x37`

Body is a flat protobuf with two varint fields [E/D:
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/proto/ClickNotification.kt>,
<https://github.com/ajchellew/zwiftplay/issues/3>,
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/test/java/com/che/zap/ZwiftClickTest.kt>]:

| Field | Tag | Meaning | Value |
|---|---|---|---|
| 1 | `0x08` | `+` (up / harder) | `0` = pressed, `1` = released |
| 2 | `0x10` | `−` (down / easier) | `0` = pressed, `1` = released |

Captured frames (from cagnulein, real Click v1) [D: <https://github.com/ajchellew/zwiftplay/issues/3>]:

```
37 08 01 10 01   idle (both released)
37 08 00 10 01   + pressed
37 08 01 10 00   − pressed
```

The device repeats the current state in bursts; only edge transitions should act [E/D:
<https://github.com/thezenox/click2keyboard/blob/main/clickshift/protocol.py>,
repo `Source/Wattlands/Mac/WLBleMac.mm` lines 882-892].

### 4.3 Click v2 / Zwift Ride — type `0x23`

Frame shape: `23` + protobuf. Field 1 (tag `0x08`) is a varint holding a 32-bit button mask where
**bit 0 = pressed**, bit 1 = released (active-low). Idle frame: `23 08 ff ff ff ff 0f`
(mask `0x0FFFFFFF`, i.e. the low 28 bits set). A held button clears its bit [E/D:
<https://github.com/Atlanwhite147/openzclick/blob/main/docs/controllers.md>,
<https://github.com/Atlanwhite147/openzclick/blob/main/core/lib/src/protocol/controller_protocol.dart>,
<https://github.com/jasasonc/clickbridge/blob/main/tests/fixtures/frames.txt>].

Bit map (bits 0-15; Click v2 bits confirmed by captured frames and multiple projects, Ride-only bits
from BikeControl) [E/D:
<https://github.com/jasasonc/clickbridge/blob/main/src/clickbridge/protocol.py>,
<https://github.com/jasasonc/clickbridge/blob/main/tests/fixtures/frames.txt>,
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_ride.dart>]:

| Bit | Mask | Click v2 physical button | Pod | Captured frame while held |
|---|---|---|---|---|
| 0 | `0x0001` | `←` | left | `23 08 fe ff ff ff 0f` |
| 1 | `0x0002` | `↑` | left | `23 08 fd ff ff ff 0f` |
| 2 | `0x0004` | `→` | left | `23 08 fb ff ff ff 0f` |
| 3 | `0x0008` | `↓` | left | `23 08 f7 ff ff ff 0f` |
| 4 | `0x0010` | `A` (green) | right | `23 08 ef ff ff ff 0f` |
| 5 | `0x0020` | `B` (pink) | right | `23 08 df ff ff ff 0f` |
| 6 | `0x0040` | `Y` (blue) | right | `23 08 bf ff ff ff 0f` |
| 7 | `0x0080` | `Z` (orange) | right | `23 08 ff fe ff ff 0f` |
| 8 | `0x0100` | `−` (shift down / easier) | left | `23 08 ff fd ff ff 0f` |
| 9 | `0x0200` | Ride-only shift down | Ride | — |
| 10 | `0x0400` | Ride-only power-up L | Ride | — |
| 11 | `0x0800` | Ride-only on/off L | Ride | — |
| 12 | `0x1000` | `+` (shift up / harder) | right | `23 08 ff df ff ff 0f` |
| 13 | `0x2000` | Ride-only shift down R | Ride | — |
| 14 | `0x4000` | Ride-only power-up R | Ride | — |
| 15 | `0x8000` | Ride-only on/off R | Ride | — |

Naming caveat: implementations disagree on labels for bit 8 (`0x0100`). clickbridge calls it
`SHIFT_UP_L`; zwift-click-bridge calls it `shift_down`; BikeControl calls the mask `SHFT_UP_L_BTN` but
maps it to its `shiftDown` action. Physically on Click v2 it is the **left pod's `−` button**
(shift to an easier gear); the captured frame confirms it [E/D:
<https://github.com/jasasonc/clickbridge/blob/main/tests/fixtures/frames.txt>,
<https://github.com/michalbychawski/zwift-click-bridge/blob/main/src/zwift_click_bridge/constants.py>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_ride.dart>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/constants.dart>].

Zwift Ride additionally has protobuf field 2: a repeated nested message with an analog paddle ID
(`0` = left lever, `1` = right lever, `2`/`3` reserved) and a signed value −100…100 (zigzag-like
encoding), always present as zero on Click v2. The generated protobuf type is named
`RideKeyPadStatus` in BikeControl's `prop` library [D/E:
<https://www.makinolo.com/blog/2024/07/26/zwift-ride-protocol/>,
<https://github.com/OpenBikeControl/bikecontrol/blob/main/lib/bluetooth/devices/zwift/zwift_ride.dart>].

### 4.4 Zwift Play — type `0x07`

Plaintext body is a protobuf with varint fields [D/E:
<https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/>,
<https://github.com/ajchellew/zwiftplay/blob/main/zaplibrary/src/main/java/com/che/zap/proto/ControllerNotification.kt>]:

| Field | Meaning | Values |
|---|---|---|
| 1 | controller side | `0` = right, `1` = left |
| 2 | Y / up | `0` pressed, `1` released |
| 3 | Z / left | same |
| 4 | A / right | same |
| 5 | B / down | same |
| 6 | on/off | same |
| 7 | shifter | same |
| 8 | analog left/right | zigzag-like; LSB = direction (0 right, 1 left), magnitude up to ~100 |
| 9 | brake | `0xC8` (200) max |

### 4.5 Control-point commands (host → device)

| Write to `0003` | Purpose | Source |
|---|---|---|
| `RideOn` | plain handshake / keepalive marker | [D: ajchellew, clickbridge, zwiftboard] |
| `RideOn 01 02 <64-byte pubkey>` | encrypted handshake request (Play; some Click v1) | [D: Makinolo] |
| `RideOn 02 03` | Click v2 plain opening (what the pod itself answers) | [E/D: openzclick, clickbridge, zwiftboard] |
| `00 08 00` | GET request (Ride info page); also activation step | [D: Makinolo, zwiftboard] |
| `00 08 10` | second activation step | [D: zwiftboard] |
| `FF 04 00` | ack / activation step / challenge re-arm | [E/D: zwiftboard, clickbridge, openzclick] |
| `0x18` | RESET (reboot pod) | [E/D: openzclick, zwiftboard, click2whoosh, clickbridge] |
| `0x12 0x12 0x08 0x0A 0x06 0x08 0x02 0x10 0x00 0x18 <pattern>` | haptic vibration (Play/Ride) | [D: Makinolo, qdomyos `vibrate`] |

## 5. Two remotes over BLE: how the Click v2 pair behaves

The consumer-facing statement and the on-air behaviour need to be read together:

- Zwift's marketing says the two units are "bridged together, so they use only 1 Bluetooth
  connection", and reviewers report the Zwift app shows one pairing entry / one BLE signal [D:
  <https://zwiftinsider.com/click-v2-announced/>,
  <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html> (comments #8, #9, #20)].
- On the air, each pod is its own BLE peripheral advertising `Zwift Click` with its side byte
  (`0x0A` right, `0x0B` left). clickbridge: "Each Click v2 unit is a separate BLE device. clickbridge
  connects to the left and the right unit at the same time." [D/E:
  <https://github.com/jasasonc/clickbridge/blob/main/README.md>,
  <https://github.com/Atlanwhite147/openzclick/issues/3>].
- The pods relay/mirror button state between them. A right-pod press has been observed arriving as the
  same `0x23` frame on the **left** pod's notify stream as well; click2whoosh says "The left Click
  relays the right one. Over its own connection the left side also reports the right side's buttons
  and battery … Without filtering, every right button arrives twice." zwiftboard says the pair
  "mirrors every press on both units" and its tests feed the same frame from both pods [D/E:
  <https://github.com/NicolaM96/click2whoosh/blob/main/docs/HOW-IT-WORKS.md>,
  <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/buttons.go>,
  <https://github.com/michalbychawski/zwift-click-bridge/blob/main/README.md> ("pressing the right pod
  also shows up on the left pod's connection, so connecting both made every press count twice")].
- Whether **left-pod** presses also appear on the **right-pod** stream is not consistently documented:
  most projects treat each side as owning its own bits and filter by side, and swift-click/openzclick
  support only the right pod (Y, A, B, Z, +), while BikeControl's right-side-only mode has no D-pad or
  `−` [U/D: <https://github.com/benoitzelsmann/swift-click/blob/main/README.md>,
  <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>]. Practical model: the left
  pod connection carries all buttons; the right pod connection carries the right pod's five buttons
  (plus possibly mirrored traffic).
- Lock asymmetry: the right pod works without Zwift and is the one third-party tools prefer; the left
  pod carries the daily-unlock/locking behaviour (§3.4) [D:
  <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>,
  <https://github.com/benoitzelsmann/swift-click/blob/main/README.md>]. Because the right pod has no
  `−`, tools that connect right-only map `B` (`0x20`) to shift down as a second trigger [D:
  <https://github.com/michalbychawski/zwift-click-bridge/blob/main/README.md>,
  <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>].

## 6. Open-source implementations used as evidence

| Repository | What it contributes |
|---|---|
| [ajchellew/zwiftplay](https://github.com/ajchellew/zwiftplay) | Original ZAP reverse engineering: UUIDs, constants, Click `0x37`, Play `0x07`, ECDH/AES-CCM, encrypted Click frames; [issue #3](https://github.com/ajchellew/zwiftplay/issues/3) is the source of the plain-`RideOn` discovery and the `0x37` captures |
| [cagnulein/qdomyos-zwift](https://github.com/cagnulein/qdomyos-zwift) | Qt/C++ implementation of Click, Click v2, Play, Ride; [src/zwift_play](https://github.com/cagnulein/qdomyos-zwift/tree/HEAD/src/zwift_play); Click v2 right-pod idle reset (`0x18`), manufacturer type 10 |
| [jat255/zwift_click_handling](https://github.com/jat255/zwift_click_handling) | Python Click v1 plaintext client, `bluetoothctl` GATT dump, battery/field parsing |
| [thezenox/click2keyboard](https://github.com/thezenox/click2keyboard) | Python Click v1 client with keepalive, `0x37` and `0x23` decoders, sleep/reconnect notes |
| [lukasz-toporek/my-zwift-click](https://github.com/lukasz-toporek/my-zwift-click) | Secondary research summary (Click v1/v2, side bytes, handshake variants); useful but partly unverified |
| [OpenBikeControl/bikecontrol](https://github.com/OpenBikeControl/bikecontrol) | Most complete public implementation: Click v1, Click v2 left/right, Play, Ride, unlock machinery, button bitmaps, firmware checks (`lib/bluetooth/devices/zwift/`) |
| [climbingtornado/zwiftboard](https://github.com/climbingtornado/zwiftboard) | Go Click v2 bridge: GATT UUIDs, activation sequence, `0x23` bitmap, mirroring/dedup, idle reset; `internal/ble/ble.go`, `internal/zwift/protocol.go` |
| [michalbychawski/zwift-click-bridge](https://github.com/michalbychawski/zwift-click-bridge) | Python Click v2 bridge: empirical side bytes, activation writes, keep-awake via OAD `0100`/`0102`, sleep measurements |
| [NicolaM96/click2whoosh](https://github.com/NicolaM96/click2whoosh) | Click v2 both-pod implementation: `docs/HOW-IT-WORKS.md` (left relay, lock status frame, wake sequence, reset) |
| [benoitzelsmann/swift-click](https://github.com/benoitzelsmann/swift-click) | Click v1 + Click v2 right-pod implementation; `ClickProtocol.kt` masks and model detection; README warning about left pod/OAD |
| [jasasonc/clickbridge](https://github.com/jasasonc/clickbridge) | Click v2 both-pod Linux bridge; captured frame fixtures (`tests/fixtures/frames.txt`), activation sequence, RESET handling |
| [Atlanwhite147/openzclick](https://github.com/Atlanwhite147/openzclick) | Click v1/v2 protocol docs and Dart implementation: `docs/controllers.md` (channels, three handshake behaviours), `core/lib/src/protocol/controller_protocol.dart`, `controller_crypto.dart`, [issue #3](https://github.com/Atlanwhite147/openzclick/issues/3) (Click v1 encrypted and Click v2 plain hardware reports) |
| [Makinolo: Connecting to Zwift Play controllers](https://www.makinolo.com/blog/2023/10/08/connecting-to-zwift-play-controllers/) | Play protocol: advertising data, ECDH P-256, HKDF, AES-CCM framing, `0x07` fields, `0x15` idle |
| [Makinolo: Zwift Ride protocol](https://www.makinolo.com/blog/2024/07/26/zwift-ride-protocol/) | Ride protocol: no encryption, plain `RideOn`, `0x23` bitmap and analog paddles, `0x3C` GET response, `FC82` service after Jan 2025 firmware |

## 7. FCC and regulatory

Zwift, Inc. (grantee code `2A4DF`, FRN `0030484257`, Long Beach, CA) [D:
<https://fccid.io/2A4DF>]:

| FCC ID | Model | Description | Granted | Radio |
|---|---|---|---|---|
| 2A4DF-Z003 | Z003 | Bluetooth Games Controller (Zwift Play; inference from timing/photos) | 2023-02-21 | 2402–2480 MHz, 0.5 mW |
| 2A4DF-Z004 | Z004 | Stationary Smart Cycling Trainer | 2022-08-30 | — |
| 2A4DF-Z005 | Z005 | Accessory & controllers for indoor cycling (Zwift Ride; label "Zwift RIDE, Model: Z005") | 2024-04-07 | BLE 5.4 LE, 2402–2480 MHz, 0.8 mW, PCB antenna 5.3 dBi; two BLE transmitters ("BLE Left"/"BLE Right") |
| 2A4DF-Z006 | Z006 | Zwift Click (v1) | 2023-06-24 | 2402–2480 MHz, 265 µW (−5.8 dBm), BLE LE 1M/2M, PCB antenna 2.7 dBi |
| 2A4DF-Z007 | Z007 | CLICK V2 | 2025-06-17 | 2402–2480 MHz, 1.4 mW conducted, DTS Part 15C; CR2032; "Identical Declaration Letter" says left and right units share the RF chip/antenna/component |

Sources: <https://fccid.io/2A4DF-Z006>, <https://fccid.io/2A4DF-Z007>,
<https://fccid.io/2A4DF-Z005>, <https://fccid.io/2A4DF-Z003>,
<https://zwift.helpjuice.com/en_US/legal/zwift-click-compliance>. Internal photos and schematics are
confidential/exhibit-only on fccid.io; no Nordic/SoC part number was extracted from the pages read
here [U]. Zwift's own compliance page lists a "Zwift Click V1" FCC SDoC and a "Zwift Click V2" FCC
Certificate [D: <https://zwift.helpjuice.com/en_US/legal/zwift-click-compliance>].

## 8. What this means for Wattlands

### 8.1 State of the existing implementation (verified in this repo)

- **Click v1 only**: `Source/Wattlands/WLBleParse.cpp:255-296` implements `ClickHandshake()` =
  ASCII `RideOn`, and `ClickButton()` accepts only `0x37` frames with protobuf fields 1 = plus,
  2 = minus, value 0 = pressed [E]. Unit tests: `Source/Wattlands/Tests/WLBleParseTest.cpp:181-203`
  (`37 08 00 10 01`, `37 08 01 10 00`, padding/foreign frame cases) [E].
- **Discovery**: both Mac (`Source/Wattlands/Mac/WLBleMac.mm:49-52`, `569-575`) and Windows
  (`Source/Wattlands/Windows/WLBleWin.cpp:105-108`, `909-911`) match the Click by service
  `00000001-19ca-4651-86e5-fa29dcdd09d1` or by device name containing `Zwift Click`; the name match
  catches Click v2 (both pods) [E].
- **GATT discovery**: both platforms discover all services and all characteristics
  (`WLBleMac.mm:720-765`, `WLBleWin.cpp:1130-1210`), so the `0002/0003/0004` characteristics inside
  the Click v2 `fc82` service are found; Mac subscribes to every notify/indicate characteristic on
  the Buttons link (including `0004`) [E].
- **Handshake**: `WLBleMac.mm:777-792` / `WLBleWin.cpp:1327-1351` write bare `RideOn` to `0003` once
  notify is active, retry up to 3 times on write failure, and ignore the reply; no activation sequence,
  no `FF 04 00`, no `0x18` reset, no `0xFf` handling, no sleep/keep-awake handling [E].
- **Button mapping**: `ClickButton()` yields plus/minus; Mac `WLBleMac.mm:875-893` turns plus into
  `EButton::Right`, minus into `EButton::Left`, edge-triggered with a 4-deep counter; `WLBle.h:57-58`
  defines `EButton { None, Left, Right }`; `WLHud.cpp` uses them as steer/lane/junction input
  [E]. Windows mirrors this at `WLBleWin.cpp:1663-1675` [E].
- **Documentation**: `Docs/technik.md:1212-1219` says Click v2 and handlebar controllers "encrypt
  their packets (ECDH/AES) and are not supported" [E]. That is inaccurate for Click v2: it speaks a
  plaintext `0x23` protocol after a plain handshake; the ECDH/AES path is Zwift Play (and some Click
  v1 units). It is accurate that Click v2 is not implemented and has the unlock/sleep quirks above.

### 8.2 What the user's Click v2 pair needs

**Minimum path (works without touching the left pod or the daily unlock):** use the **right pod**
(`0x0A`) only.

1. **Discovery**: accept service `0000fc82-0000-1000-8000-00805f9b34fb` in addition to
   `00000001-19ca-…`; keep the `Zwift Click` name match. Read the manufacturer data for company
   `0x094A` and store the first payload byte as the side (`0x0A` right, `0x0B` left, `0x09` Click
   v1) so the picker/log can name the pod. Prefer the right pod for the single Buttons connection;
   skip `0x0B` unless the left pod is explicitly wanted.
2. **Handshake/activation**: after subscribing to `0002` notify and `0004` indicate, write
   `RideOn 02 03`, then `00 08 00` and `00 08 10` (or `FF 04 00` ~300 ms after the opening). Treat
   `RideOn` on `0004` as ack. On `FF 03` challenge send `FF 04 00`. On `FF 05 00 EA/FA 05 …` or
   silence, write `0x18` to reset and reconnect. Do not rely on repeated `RideOn` to keep the pod
   awake; a pod that sleeps simply needs a button press/reconnect.
3. **Parsing**: add a `0x23` decoder: first byte `0x23`, protobuf field 1 varint, 32-bit active-low
   mask, idle `23 08 ff ff ff ff 0f`. Handle `0x19` battery (field 2 = percent) and ignore
   `0x15`/`0x19`/`0xFE`/`0xFF` status frames safely. Keep `0x37` for Click v1.
4. **Buttons on the right pod**: `+` = bit 12 (`0x1000`), `A` = bit 4 (`0x10`), `B` = bit 5
   (`0x20`), `Y` = bit 6 (`0x40`), `Z` = bit 7 (`0x80`). There is no `−` on the right pod; use `B`
   for the "minus / left" input (the same workaround BikeControl's right-side-only mode and
   zwift-click-bridge use), or use `+`/`B` as shift up/down if virtual shifting is ever added.
5. **Left pod (optional, full 10 buttons)**: connect a second Buttons link to the left pod
   (`0x0B`), decode the same `0x23` frame, and use bits `0x1/0x2/0x4/0x8` (arrows) and `0x100`
   (`−`). Deduplicate mirrored right-pod frames: either ignore on the right link any bits not in the
   right pod's set, or track button state per logical button across both connections (the
   `heldCount` pattern in zwiftboard's `internal/ble/buttons.go`). Expect the left pod to lock
   without a recent Zwift app session (stops ~1 min, requires `0x18` reset/reconnect); do not treat
   it as a dependable input without that caveat.
6. **Click v1 robustness (optional)**: probe plain `RideOn` first; if a Click v1 unit answers
   nothing, try the encrypted handshake (`RideOn 01 02` + P-256 key, ECDH + HKDF + AES-CCM) as an
   alternate path. This is not needed for the user's two-remote Click v2.

### 8.3 Rough change surface in the repo

- `Source/Wattlands/WLBleParse.h/.cpp` + `Tests/WLBleParseTest.cpp`: add `ClickV2Button()`/a combined
  Click decoder for `0x23`, keep existing `0x37` test vectors, add captured `0x23` vectors
  (`23 08 ff ff ff ff 0f` idle, `23 08 ff df ff ff 0f` plus, `23 08 ff fd ff ff 0f` minus,
  `23 08 df ff ff ff 0f` B, etc.), plus `ClickV2` handshake/activation builders.
- `Source/Wattlands/WLBle.h`: extend `EButton` if A/B/Y/Z or steering are exposed; consider a
  `FDevice` side/model field (manufacturer payload byte) for the device picker.
- `Source/Wattlands/Mac/WLBleMac.mm` and `Source/Wattlands/Windows/WLBleWin.cpp`: add `fc82` to
  Click service recognition; record manufacturer data side byte; select right pod; write the
  activation sequence and subscribe to `0004` on the Buttons link; handle `FF 04 00`/`0x18`/stop
  notices; optionally allow the left pod as a second Buttons link. The Windows scan currently keeps
  only the first manufacturer block's company ID (`WLBleWin.cpp:860-880`); it needs the first data
  byte too.
- `Docs/technik.md` (not edited in this research task) should be corrected: Click v2 is **not**
  ECDH/AES-encrypted; it is plaintext `0x23` with a daily-unlock/sleep caveat, and currently
  unsupported only because the parser/handshake are v1-only.

## 9. Open questions / ambiguities

1. **Click v1 plain vs encrypted**: whether a given Click v1 accepts a bare `RideOn` or requires the
   encrypted handshake (redfalcon6 fw 1.0.0) is unresolved; firmware/hardware revision is the likely
   factor [U].
2. **Mirror direction**: right-pod presses are documented on both pods' streams; whether left-pod
   presses arrive on the right pod's stream is not established by the sources read [U].
3. **Left pod lock determinism**: BikeControl/click2whoosh/swift-click/openzclick report a ~24 h
   Zwift-app unlock / ~1 min lock; clickbridge ran full rides for days without Zwift. Likely
   firmware/unit dependent [U].
4. **Encrypted-path details**: HKDF `info` (empty vs "handshake data") and counter endianness differ
   between working implementations; only matters if Play/encrypted Click v1 support is added [U].
5. **Firmware drift**: BikeControl only supports up to firmware 1.2.0 (Click v2/Ride) and treats newer
   Ride firmware as locked; a DC Rainmaker commenter reports a Click v2 firmware adding encryption.
   Click v2 units should be tested against their actual firmware; keep protocol probing rather than
   hard-coding by model name [U/D: <https://bikecontrol.app/blog/zwift-click-v2-with-other-trainer-apps/>,
   <https://www.dcrainmaker.com/2025/09/zwift-click-v2-in-depth-review.html>].
6. **`0x3C` / GET response fields, `0xFF 05` status payload layout, OAD keep-awake side effects**:
   partially decoded; not needed for button input [U].
7. **BLE address rotation / privacy**: zwiftboard notes BLE addresses can rotate; the advertised
   `Zwift Click` name is identical for both pods, so the manufacturer side byte is the only stable
   discriminator in a scan [D: <https://github.com/climbingtornado/zwiftboard/blob/main/internal/ble/ble.go>].
