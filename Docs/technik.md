# Wattlands — technical reference

The detailed description of the project: every world, every menu, the start options (`-wl…`), measurements,
the build pipeline and the structure of the code. The entry point is [README.md](../README.md)
(German: [README_de.md](../README_de.md)); paths in this document are relative to the project folder.

## Prerequisites

- Unreal Engine 5.9 via the Epic Games Launcher, installed under `/Users/Shared/Epic Games/UE_5.9`
  (other path: set the environment variable `UE_ROOT`)
- Xcode with the Metal Toolchain; the game does not start without it:
  `xcodebuild -downloadComponent MetalToolchain`
- For the trainer: Python 3 (included with macOS)
- For `build_all.sh` (music import) and the demo video: ffmpeg (`brew install ffmpeg`)

## Starting the project

### 1. Once: build everything

Models, textures, materials and maps are not in Git. A script downloads and generates them,
including the C++ build:

```sh
./Scripts/build_all.sh          # Downloads (~600 MB), C++, asset import, materials, maps
```

The first run takes a long time because the trees have millions of polygons and become Nanite meshes.

The build does not always download one package itself: the base bodies for riders and spectators ("Human Base
Meshes" from Blender Studio, CC0). The Blender server sometimes rejects script downloads with "HTTP 403"; in that
case `build_all.sh` carries on without riders and spectator figures (the Sella passes stay without people, the
rider tests in `check.sh` fail) and names the steps. By hand: download
<https://mirror.blender.org/demo/asset-bundles/human-base-meshes/human-base-meshes-bundle-v1.4.1.zip> in the browser,
put `human_base_meshes_bundle.blend` from the zip into `RawAssets/HumanBaseMeshes/` and start `build_all.sh` again.
If you already have a built checkout, copy the file from there.

After changes to the C++ code only, the build is enough:

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" \
  WattlandsEditor Mac Development -project="$PWD/Wattlands.uproject"
```

The editor must be closed for this.

### 2. Open the editor

Double-click `Wattlands.uproject` in the Finder, or in the Epic Games Launcher under Library → My Projects.
From the terminal:

```sh
open -a "/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor.app" --args "$PWD/Wattlands.uproject"
```

The editor loads the jungle route. The first start takes a few minutes because shaders are compiled.

The editor starts an MCP server on `http://127.0.0.1:8000/mcp`, through which Claude Code can control the running editor
(plugin `ModelContextProtocol`; since UE 5.9 the engine enables `AllToolsets` by default, which brings all toolsets, not only
the ones named in `Wattlands.uproject`; the packaging scripts switch them off for the cook). `.mcp.json` connects
Claude Code to it. Autostart is set once by `Saved/Config/MacEditor/EditorPerProjectUserSettings.ini`:

```ini
[/Script/ModelContextProtocolEngine.ModelContextProtocolSettings]
bAutoStartServer=True
```

While the editor is running, `Build.sh` cannot replace the game module (it produces `libUnrealEditor-Wattlands-0001.dylib`).
Close the editor before running the headless scripts below.

### 3. Ride off

Click **Play** in the editor. For a separate, larger window, choose "New Editor Window" in the menu next to Play.

The main menu appears first on the start map `Menu`: a lit surface, sky and your own rider on the right, no
road and no bots. "Ride now" loads the chosen world; race, group ride, workout and FTP test also load it
first and then start in it. Up/down selects a row, left/right changes the value,
Enter triggers it. The rows are in three sections with an orange header line (Ride, Collection, System):
Ride now, World & route, Workout, Race, Group ride; Garage (shop for frames, wheels, jerseys, helmets,
glasses and shoes, shows the watt points), Rides, Profile; Devices and Quit. Header lines themselves are not
rows: up/down and clicks skip them. The three subpages World & route, Workout (library from
`Workouts/`, training plan) and Profile (weight, FTP, maximum heart rate, FTP test as ramp test or 20-min test) open with Enter,
Esc or M goes back one level. The world page (90.1) shows the highlighted world on a stage: its photo
(`/Game/WorldShots`, cropped to 760 × 330) with lock level, number ("4 / 11"), name, progress and what Enter
does; below it a strip of five thumbnails that moves along with the selection, so any number of worlds fits;
if more worlds lie beyond the strip, a dark arrow ("‹" or "›") sits at its edge so the page
does not look like a list of five worlds.
Left/right (also D-pad and mouse wheel) pages through (at the end it starts over), a click on a thumbnail selects, Enter or a click on the
stage loads the world and opens its routes. Locked worlds can be viewed (dimmed, "Locked until level 18"),
Enter then only reports the required level. Other worlds show the routes ridden ("0 routes ridden"), the loaded
world the route progress ("loaded · 0/18 routes"). The route page lists the routes of the loaded world with distance,
elevation gain and feeder, `active` on the current route and `✓` on ridden ones; Enter starts it, the world's accent
(`FWLWorld::Accent` in `WLWorlds.h`) tints the selection. The map next to it draws the highlighted route, so
each row shows its shape (lap, loop, point-to-point). The two fixed routes (Stelvio, Sella Ronda)
also offer start points: left/right on a route cycles through them (`WLStartPoints` in `WLWorlds.h`),
the bar below names the chosen one ("Start: Passo Pordoi"), and lap, lap time and badges begin at
that place (`WLLapPositionFromStart` in `WLRoadNetwork.h`). A race and a group ride always start at the start gate,
and a best time from a different start point is listed as its own time. When switching worlds, a loading screen covers the frozen
image: brand, world name, short accent line, below it the route with distance and elevation gain. Workout lists "Free ride", every `.zwo` from `Workouts/`
with duration and mean FTP share, and below that the next training plan session; the help line explains the highlighted
row (description and blocks like `10:00 Z2 · 3× 10:00 Z4`), Enter starts it. In the Garage the list is on the left,
and on the right the rider with the equipped gear slowly rotates as a preview; the map gives way for it.
On the other pages the right column stays empty — the map belongs to the route page, the summary
after the ride and the pause menu; since 106.3 the world page shows the marked world's whole map there too
(no route, no start or finish), and on the devices and mode
pages (steps 1 and 2, including the mode's subpages) the start flow shows the bike on the smart trainer (94.13).
With developer options (`-wlshot=`, `-wlstartkm=`, `-wlworkout=`, `-wlftptest=`) the ride starts directly.

Every world switch (world row, "Continue" in the summary, F1–F9) shows a loading screen: the name of the
target world and "Loading …" cover the old image. In the new world, world name, route, length and
elevation gain are shown for two seconds, for routes with a feeder also its length. The start map has no loading screen, the menu
appears immediately. The switch itself happens one frame later so that the overlay is still drawn before the
blocking load.

The gear icon on the right of the header (or O) opens the settings from any menu page; on the
settings page it closes them again, just like "Back", Esc or M. At the top are five tabs — Profile, Garage,
Trainer, Display, World & graphics — which you click, cycle with Tab and Shift+Tab, or cycle with the shoulder buttons.
Profile: weight, FTP, maximum heart rate and FTP test. Garage: the whole catalog next to the rotating rider. Trainer: device status
(Enter opens the device selection), trainer difficulty. Display: HUD › opens the dedicated HUD page (ride mode,
main switch, one row per display element to switch on and off, reset to the mode's default, plus the
HUD style), Units (km or miles), Language (German or English), Resolution (four presets),
Render resolution (100, 85, 67 or 50 % of the window), Frame rate (Unlimited, 30, 60, 120), Sound (On or Off),
Music, Effects and Ambience (0–100 % each). World & graphics: detail level, time of day (Real time, Morning, Noon, Evening, Night),
weather (Sunny, Cloudy, Rain, Fog), season (Automatic, Summer, Autumn, Winter) and liveliness (Little,
Normal, Lots).
Enter on "Graphics" picks the detail level by hardware test. The first start runs it too; a graphics card without SM6 gets the
lowest level at half render resolution instead, because an old Radeon R4 hung in the test (116.5, 29.12.2026). `HardwareTest` in
`[Wattlands.Detail]` of GameUserSettings.ini is `running` during the test (found at a start: the test killed the game, lowest level), then `done` or `skipped`. Weight, FTP, HUD, HUD style, units, language, sound, music, effects, ambience,
time of day, weather, season, liveliness and frame rate are stored by the rider profile (GameUserSettings.ini), the
resolution and the render resolution are written by the engine into the same file. The render resolution is kept when the
detail level changes (the hardware test measures it anew); the 3D world is upscaled (TSR), HUD and menus stay
sharp. Since 106.18 a detail level picked in the pause menu shows in the row at once; Unreal's scalability and
the world's detail decor are applied once when the menu closes, not on every step. English translates only the
interface; route, workout and gear names stay German.
The HUD page (Settings → Display) shows per mode which elements are switched on.

Liveliness (`WLLife.h`) is a factor in the world build — Little 0.5, Normal 1, Lots 1.6: trees, rocks and
vegetation stand correspondingly denser (buildings keep their spacing), spectator groups and passersby get larger,
plus more bird flocks and animals, two to six vehicles per direction of travel in the cross traffic and more parking spaces occupied. Normal
leaves every world exactly as before; a change in the menu rebuilds the route.

The time of day turns sun, sky light and haze; in the morning and evening the light turns warm, at night the moon stands
in place of the sun, with denser haze and weak sky light. Windows then glow warm, street lamps glow via a
shared night level (`MPC_Night` in the material). "Real time" starts at 8 o'clock and takes 24 minutes per day (one
hour per minute); for screenshots `-wlhour=22` sets a fixed hour.

The weather sets clouds, sun, haze and wetness: "Sunny" keeps a few fair-weather cumulus in the daytime worlds (107.1,
before that on the Coast alone; not on the Stelvio and in the jungle, whose frame time has no 2 to 3 ms left, and since 107.4 not on the Sella, where a cloud over the rider flattened the midday picture): the same volumetric layer, at 1.5 km in the lowlands and 3.6 km in the mountains
(`WLLook::FairCloudBaseKm`), sparse and with a third of the ray samples; `-wlfaircloud=0.13` is the coverage they add to
the material's own, 0 hides them. The clouds throw soft shadows on the land, except on the Coast (another ms). "Cloudy" dims the
sun and raises the sky light, "Rain" makes the road surface darker and smoother via a shared wetness (`MPC_Weather` in the material),
so that light reflects on it and puddles form, and lets rain fall around the rider: 3000 thin streaks that face the
camera and stand still in the world, slanted by the speed of the ride, and 160 splash rings on the road;
"Fog" omits the cloud cover and pulls in dense, gray haze. The weather runs after the time of day and
only lowers its light values further. For screenshots `-wlweather=2` forces a mode.

**The look of the picture (107.1).** `WLLook.h` holds exposure and local exposure per world and by night; `AWLBike::ApplyExposure`
puts them on the camera after `WLDayNight::Apply`, so this bias replaces the one of the map's post-process volume. The sun
stays at least 7° high and turns warm but not brown in the evening, with more sky light in the shadows. The view widens
by up to 5° between 20 and 60 km/h and leans up to 3° into corners (`WLCamera::Feel`, switched off with "Camera motion" on
the display page). Trackside cameras have a shallow depth of field. Motion blur is limited to 1 % of the picture width:
at the default 5 % the fast tyres frayed beyond their rims. Name tags have a minimum size, and one that would cover a
nearer one is left out (`WLNameTags.h`).

**The meadow (107.3).** On the detail levels Epic (22 m) and Maximum (32 m) dense grass grows around the camera in the Alps, on the Stelvio, the
Sella, in the villages and on the Coast (`WLMeadow.h`, `WLRoadMeadow.cpp`): 5 m cells in a ring, each cell always in the same slot, so
riding on only refills slots. The tuft is a mesh built in code (40 blades, opaque, no shadow) on `M_Meadow`; its colour comes
from `ATint` of the world's ground material, it sways, sinks into the ground towards the edge of the ring and in
winter. Road, bridges, rock, snow and sand stay free. The scanned grass of the ground cover was tried first: a dozen
thin stalks per clump, invisible even at 30,000 of them. Log line: `WL meadow:`.

The season uses its own parameter collection (`MPC_Season`) to color the foliage autumnal and in winter to lay
snow over the ground, everywhere down to the valley, while the leaves under the snow only turn gray; without winter
the snow in the Alps stays on the peaks above the snow line. "Automatic" chooses per world: city in autumn, Alps (since 120, even a touch of autumn turned the meadow ochre), jungle, coast and desert summery; Neon and Board game stay leafless.
Trees and rocks hang on the glTF material and stay green; the paved ground of the City keeps its grey (113.2), only its lawn turns. For screenshots `-wlseason=3` forces a mode.
The Ice world always has `Snow` = 1, whatever the menu says (118.1, `WLSeason::Snow(Mode, Map)`). Snow then also lies on what looks
upwards: on needles and leaves (`LEAF_SNOW` in `M_Foliage`, every world in winter) and on the boulders, stumps and conifers of
`SNOW_CAPPED` (static switch `SnowCap` of `M_Gltf`, off for all other props).

Small details arise like the rain from instances (soft quads that face the camera, 107.2) with tinted variants of the rain material
(`MI_Particle_*`): on gravel dust whirls up behind the wheel, in the jungle insects buzz around the rider,
and when wet, water splashes up behind the wheel. What falls from the sky follows the world: in the ice world
snow falls briskly, in Neon a few pink sparks sink slowly (117.2); all other worlds stay without falling particles
(`WLParticles::FallForMap`). In the
jungle, leaves tumbled until 82.4 (own, procedurally drawn leaf model from
`make_jungle_models.py`); in the video they read like dirt on the image, so now only the
insects buzz there.
Only the player throws particles, the bots stay plain.

**Snowfall (118.1).** The flakes hang in the world like the rain and share its wrapped box (`WLParticles::WrapLocal`): 24 x 24 x 10 m,
6 m ahead of the camera, so at 35 km/h they come towards the rider (before, they rode along with the bike). `WLParticles::Snowfall`
gives count and wind per weather: 120 fine flakes as glitter in the sun, 450 under clouds, 900 drifting ones for "Rain", 250 in fog.
It never rains in Ice: `WLWeather::Wetness(Mode, Map)` is 0 there, so no streaks, puddles or spray, while clouds and light stay those
of rain. Under clouds and in snowfall 40 flat streaks (`MI_Particle_Drift`) blow over the road at 4 m/s.

**Light of the Ice world (118.1).** `WLDayNight::SunHeight` lets the sun rise to 16° at noon instead of 70 (8° at 8 h); day, night and colour
keep the plain elevation. If the shaded west side looks flat, raise 16 to 20 there, not the sky light. The fair-weather cumulus are off
(2 to 3 ms), the exposure has its own line in `WLLook::Exposure`.

**Northern lights (118.3).** At night a sphere of 6 km radius around the camera carries `M_Aurora` (`WLAurora.h`, `UpdateAurora` in
`WLDayNight.cpp`): three curtains round the whole horizon and stars, computed from the view direction alone, additive and unlit, hidden
by trees and mountains. Clouds and fog leave a tenth of them. The sky capture does not see them, so the sky light gets their green
and up to 35 % more. `Gain` in the material is their brightness; log line `WL aurora: on`.

Three worlds have a soft section shortly after the start: in the desert there is sand on the road, on the ice
snow and in the villages meadow (shares of the lap in `WLSoftGround.h`). The surface rolls harder (rolling resistance
sand 0.02, snow 0.01, meadow 0.014), sand and snow sound duller, and sand and meadow throw dust. Every rider lays
tire tracks there: every 2 m a piece in the direction of travel, 40 pieces in a ring, which fade after 6 s (`WLTracks.h`).
A piece is as wide as a road bike tire (4 cm, `WLTracks::WidthM`), so that the track reads as a tire line and not
as a lane.
Asphalt and cobblestones stay clean, the gravel and dirt paths of the network carry tracks like sand, and the
tracks are a single instance mesh per rider (`M_Track`), one draw call for all pieces. Bots also lay tracks,
but only within 120 m of the player; further away no piece of it would be visible.

In the ice, the snow is followed by a bare sheet of ice (2.5 to 5.5 % of the lap, a second one beside the lake at 90.2 to 93.7 %,
118.1): blue-gray, glossy, with white hairlines from the photo and a few cracks as thin dark splinters on the surface, and like sand and snow it takes tire tracks. Grip depends on the surface
(`WLPhysics::Grip`: asphalt 1, cobblestones 0.9, gravel 0.8, meadow 0.7, snow 0.6, sand 0.55, ice 0.25):
before corners the bike brakes on ice to half the speed of asphalt and only leans flat
into the corner there.

The ride sounds: the riding noises are produced in the game itself, without audio files. Wind noise gets
louder with speed, the tires sound different per surface (asphalt quiet, cobblestones dull, gravel bright, sand and
snow muffled, ice bright and fine, meadow medium), the chain
clatters in time with the crank. In the menu as on the ride the Wattlands music also plays as a loop (56.3, 3:19): source
`Assets/Music/Wattlands_intro.m4a` (in Git), `Scripts/import_music.py` converts it with ffmpeg
(WAV in a temporary folder) and imports it as SoundWave `/Game/Music/wattlands_intro` with looping; `build_all.sh`
calls the import. Without the asset it stays silent (log line `WL music: … missing`). The demo video carries
the same music, looped to its length, with a 1 s fade-in and 3 s fade-out.
"Sound: Off" mutes everything, "Music", "Effects" (the rider's own sounds and the beeps) and "Ambience" control the
three channels separately from 0 to 100 %.

**Ambience (108).** The worlds sound from field recordings, all CC0 (`CREDITS.md`). `Scripts/make_ambience.py` cuts one or
two recordings per loop, evens out their loudness, joins them into a ring without a seam and writes
`Assets/Ambience/<name>.opus` (in Git); `import_music.py` turns them into `/Game/Ambience/<name>`. `WLAmbience.h` holds the
balance: `Mix` gives the bed of a world (stereo) by day and night, in rain, in winter and under a roof (tunnel, Pordoi
gallery: a third of the level and dull), `PlaceDef` the loudness and reach of the places (mono, with a direction).
`UWLAmbienceComponent` on the player's bike asks four times a second and fades in two seconds; while the game is paused it is
silent. `AWLRoad::SoundPlaces` (`WLRoadSound.cpp`) names the nearest place of each kind: the waterline, the river beside
the rider or its crossing, the falls, a harbour, the middle of the spectators within 50 m (louder with more people),
monkeys and camels; in Neon (117.4) the night market, the train while it runs, the nearest sign on a pole and the music behind every
fifth sign on a wall, and the canal sounds like a harbour. The waterline of the Ice world has no surf but `ice_lake` (118.4): five booms of breaking ice in 91 s, leveled to
their peak instead of their loudness (`SPARSE` in `make_ambience.py`), or the silence between them would lift them far too high. They are heard from the camera's point of view. A world without a bed of its own (downloaded) sounds
like open country. The log says what is heard, also with `-nosound`: `WL ambience: Coast, night 0.00: cicadas 0.40, … sea 1.00 at 63 m`.

M opens the pause menu during the ride (world stands, map next to it): Resume, Route, Graphics,
Trainer difficulty, Zones (time per power zone since the start), End ride and Quit. M closes it again.
"End ride" shows the ride summary: at the top distance (km and elevation gain), time and power (average
and W/kg) as three cards, below them the power curve (best 5 s, 1 min, 5 min, 20 min), time per power and
heart rate zone, the best session times at sprint, climb and lap, and the collected experience. Enter on "Continue"
reloads the world and shows the main menu.
The keys 1–8 switch the camera view (behind, close, head, side, from the front, bird, drone, dynamic), key 9
switches on the automatic camera, which runs through all views at one-minute intervals.
Since 16.12.2026 every ride starts with the **dynamic camera**; Garage and start map stay on "behind" because
they are composed for it (no director cut without a route). The dynamic camera (85.1,
`WLCameraDirector.h`) is a small director that goes through six shots in a fixed sequence, each 12–22 s:
Glider (slowly circles the rider on superimposed sine waves), trackside, low side, front pull (the
rider rides into the camera), trackside, crane (rises behind the rider) and heli. The trackside camera
stands 35 m ahead, 7 m beside the route on the lower side, 2 m above road or terrain, pans along and zooms
like a telephoto lens; it ends when the rider is 12 m past, and drops out if the route ahead is shorter than
50 m (end of a side path). Placement and end share the riding direction, so the camera also stands ahead on a
network edge that runs against its own spline (106.21: there it stood behind the rider and the shot flashed
for a single frame; the direction parity also holds for a turned bike and an oncoming rider on a reverse
twin). Between the following shots it cross-fades softly over 6 s, into and out of the trackside camera it
cuts hard; every cut writes `WL camera: dynamic shot <n>` to the log. Arm length,
offset, rotation and field of view move smoothly to the target in about a second. In the head view the rider's own
body is hidden. No view checks the line of sight against obstacles: trees, walls, gallery and guardrails
have no collision body, and close enough for the spring arm lies only the ground under the bike. The
terrain of the corridor lies nominally 15 cm below the asphalt, the grid of the landscape (2 m samples, 4 m
squares) lifts it above in places; the camera probe (12 cm radius) started inside it and pulled bird and
drone on the affected section (up to 160 m) back onto the rider (card 54.15).

**Problem report (106.5).** `#` in the ride view (not in photo mode or a menu) writes
`Saved/Problems/problem-<World>-<UTC date>-<time>.json`: world, rider position and rotation, the ride camera (world
position, rotation, field of view, view number), the active route with lap kilometre and road edge, detail level,
time of day, weather, season, liveliness, the equipped frame and jersey, window resolution, render scale and frame
limit, plus the project version, the engine version and the UTC date. The key is read as `#` on the keyboard layout
and as Shift+3 (which no longer switches to camera view 3). A short message on the HUD names the file. Starting the
game with `-wlproblem=<file>` (path relative to the project folder or absolute) loads the report's world if needed,
applies look and clothing, puts rider and camera where they were and holds them: the ride camera stands still at
the saved pose (`AWLBike::ApplyProblem`, the same picture comes back; the rider does not move and the camera
switches are ignored until the world is left). Look and clothing are session-only: the detail level is applied
without saving, and the profile values go back when the world is left. The file is parsed strictly; an unreadable
report, an unknown or not installed world is refused with a HUD message and the game starts normally. The window
size is only compared, not forced on the restore. `-wlproblemsave=<s>` writes the same report at that game second,
for tests and clips.

P opens photo mode: The world stands still, the HUD disappears, the camera flies freely (mouse looks, WASD moves,
Q/E raises and lowers, Shift triple speed) and the depth of field lies on the rider (aperture 0.8), so that surroundings
and background become soft. Enter saves the image without HUD in `Saved/Screenshots/MacEditor/`, P or Esc leads
back into the ride. Motion blur is off in it, otherwise the last image would stay smeared.

R, G, B and V trigger a gesture for three seconds: thumbs up (fist next to the head, thumb up),
wave (the forearm swings beside the head, palm forward), elbow (elbow out) and victory pose (upper body upright,
both arms stretched in a V, chin up; 3.8 seconds). A gesture that replaces another glides over from it (129.2). The hand shows the matching finger position (extended thumb,
extended index finger or open hand); "Point" (index finger forward) sits only in the gesture flyout of the bar. The right arm
detaches from the handlebar for this and glides softly back (the victory pose takes both arms). In a race the leader 1.6 seconds before the line
(129.2, so the arms are up at the line at any speed)
and the winner at the line take the victory pose by themselves (online the winner reported by the relay); it
holds briefly so that the results list does not cover it.

T takes the bottle from the holder on the down tube: The upper body leans to the grip, the right hand detaches
from the handlebar, fetches the bottle, brings it upright to the mouth, tips it there with two to three sips
and puts it back. X shakes out an arm, first the right, sometimes the left afterwards; they take
five to eight and three to four seconds respectively. By itself the rider drinks every four to eight
minutes, shakes out every five to ten and wipes the face every two and a half to seven (129.5); all only when seated, below 1.2 × FTP, without tuck, between 6 and
45 km/h, not in a bend and not on the last kilometer of a race. The hands first go to the hold for riding with one
hand (tops, or the base bar of the time trial bike). A key pressed when it does not fit, or while
something else runs, waits up to eight seconds. Every bike
carries a bottle holder.

What moves while nothing happens (129.2, `AWLBike::TickLife`): breathing, 14 a minute at rest to 42 above threshold; the
weight shifts on the saddle while coasting; the eyes go into the bend, stay level in a lean, and glance to the side or back
every 10 to 32 seconds. The pedals of a coasting rider come level, in a bend the inner one goes up. Out of the saddle the bike
rocks away from the pushing leg. The level of detail follows the size on the screen (distance times zoom, 129.1).

Movements (129.3). *Stop:* the rider sees it coming by the way the bike slows down (about 1.3 s ahead): hands to the hoods, where they stay until the start is over, the stand
pedal goes down, the hips come off the saddle; below 0.3 m/s the foot leaves the pedal, the bike tips towards it and the shoe lands
flat (`WLPose::StopPhase`, `StopReady`). *Start:* the same backwards; the foot stays where it stands on the road while the bike rolls
away, and the first strokes are slow. *Change of hold:* one hand after the other lifts 4.5 cm off the bar with open fingers
(`WLPose::ChangeHold`, 0.9 s). *Braking* (Shift, or slowing by more than 1.5 m/s², so bots and relay riders too): from the tops to
the hoods, from the aero bars to the base bar, index and middle finger on the lever; in the drops the hand stays closed, because it
holds the lower bend, out of reach of the lever. Slowing down for a bend is no stop, slowing down on a ramp no braking. A grip
chosen with L comes back afterwards. The logic is `WLPose::FStopClock` and `FGripClock::Lend`. *Ankle:* heel down on the push, toes down on
the way up, 24 degrees in all; the pedals tilt with it (`WLPose::FootTiltDeg`). On flat bars the knuckles point 10 degrees down, so the
wrist is bent less.

Variety (129.5). *Small gestures*, local only: every 2.5 to 7 minutes the back of the glove goes across the face
(`EActivity::Wipe`), and who coasts for 40 to 100 seconds on end gets out of the saddle for 3 to 5 (`WLPose::FStretchClock`). *Field:* bots
also differ in shorts, socks, eyes, the jersey's print (`PrintTint`, `PrintAmount`) and contrast sleeves (`Sleeves`), all from the
name (`WLGear::BotLook`). Relay riders, the player and a riding group (one kit
for all) keep the standard print. ponytail: slimmer and heavier builds are left out;
they need their own meshes or morph targets.

Model (129.4). The torso of the jersey is smoothed cloth 2 to 3.5 mm off the body (`loosen_jersey`), the shoes have a 9 mm sole. Six
helper bones at hips, knees and shoulders turn by half of what the joint does (`add_helpers`, `FRig::Halves`), so a bent knee keeps
its thickness; linear skinning alone kept 58 % at 110 degrees. The sleeves read the kit tile half its height further on, where it
has no print. The skin has blotches and uneven gloss (`T_RiderSkin_M`) and a pale strip under sleeves and shorts (COLOR_0 B).

The rider changes grip by themselves while seated: uphill above 5 % at moderate load to the tops,
in a hard attack (from 1.3 × FTP) and on fast descents to the drops, in a sprint standing; on
the time trial bike above 25 km/h and flatter than 4 % to the aero bars, otherwise on the base bar. City, trekking and BMX bikes
stay on the straight grip. A climb out of the saddle goes to the hoods. On calm rides the hoods last three to ten minutes, tops
and drops a third of that (129.2), so about three quarters of the time is on the hoods. L changes the grip by hand and holds the choice for three minutes against the
automation; the "Grip" badge in the HUD shows the current posture.

#### Key bindings

| Key | Function |
|---|---|
| Arrow up / down | Raise / lower power (watts); in a workout with trainer instead the base (FTP) by ±1 % (10–200 %) |
| N | In a workout: skip the current segment (jumps to the start of the next); on the last segment N does nothing |
| Arrow left / right | Change lane (soft, the bike turns into the new direction, up to 1 m before the road edge); before a junction: the arrow toward the junction takes it, the other stays on the route. With "Steering: By hand" they turn the handlebar (see below) |
| Page up / Page down | Virtual gear (1–12) on the trainer (virtual shifting): higher = harder |
| Shift (hold) | Brake: 5 m/s², also downhill |
| E | In a workout: ERG (trainer holds the target watts) or SIM (gradient and gear) |
| Space | Activate the collected power-up |
| 1 – 7 | Camera view: behind, close, head, side, from the front, bird, drone (soft transition) |
| 8 | Automatic camera: the next change comes after one minute, afterwards the next view every minute |
| F1–F9 | Load Jungle / City / Alps / Coast / Desert / Ice / Neon / Board game / Villages as soon as the level unlocks them (on the Mac with Fn) |
| M | Open / close pause menu (Route, Graphics, Trainer difficulty, End ride) |
| O | Open / close settings (in the menu; same as a click on the gear icon) |
| P | Photo mode: world stands, HUD off; mouse looks, WASD flies, Q/E raises and lowers, Shift triple speed, Enter saves an image (without HUD), P or Esc back |
| R / G / B / V | Gesture for three seconds: thumbs up, wave, elbow, victory pose ("Point" in the bar's flyout) |
| T / X | Drink (bottle from the holder, to the mouth) / shake out an arm |
| L | Change grip: brake hoods → tops → drops (time trial bike: base bar ↔ aero); the choice holds for three minutes against the automation |
| H | Show / hide key overview (keyboard, gamepad, mouse) |
| Esc | Close menu; otherwise end the ride in the editor (standalone game: Cmd+Q) |

#### Steering by hand (Phase 86)

Normally the game steers: the bike follows the road, left/right only select the lane. The menu row "Steering:
Automatic / By hand" (pause menu and settings, Trainer tab; `UWLProfile::SteerMode`, dev flag `-wlsteer`)
puts the handlebar in your hands:

- **Input**: arrow left/right turn the full lock, the left stick analog (from 20 % deflection), a press on the
  Click remote steers 0.3 s. The bike holds its direction in the world; without input the road turns away
  under it and in the corner it runs outward to the edge. The corner braking of the automatic mode is off — you have to brake
  yourself (Shift or L2, 5 m/s²).
- **Model** (`WLPhysics::SteerStep`, test `Wattlands.Physics.Steer`): riding within the frame of the road (edge, lane,
  angle to the road) by the Frenet equations, substeps of at most 0.05 s. Full lock is a radius
  of 3 m (`SteerMinRadiusM`; a U-turn needs a good 6 m), the handlebar follows the input in 0.15 s (`SteerTauS`), the
  tires hold at most 4.5 m/s² laterally, times the grip of the surface (cobblestones 0.9, gravel 0.8, meadow 0.7, snow
  0.6, sand 0.55, ice 0.25) — so at 40 km/h on asphalt no arc is tighter than 27 m, too fast into the hairpin
  means wide out. Below 1 m/s the handlebar turns the bike almost on the spot as if pushed.
- **Edge**: The bike stays on the road, turns parallel to the edge and loses 40 % × sin(impact angle) of
  speed (`SteerKerbLoss`); anyone who scrapes along the outer edge of a corner is slowed continuously that way. Log line
  `WL steer: kerb right at 55.1 km/h (the edge takes 84 km/h)` once per contact (it ends 10 cm from the edge; the
  value in parentheses is the speed the tires hold on the arc of the edge, "any speed" on the straight), plus a
  short pulse in the gamepad (86.5, 0.2 s, the steeper the impact, the stronger).
- **Turning around** works everywhere, slowly (below about 13 km/h, otherwise grip is not enough for 3 m) and with full
  lock; on 6.5 m wide pass roads the U-turn usually grazes the edge once, room for a U-turn without edge
  exist only in City (14 m), Neon (12 m) and Space Station (10 m). In reverse the bike rides back over all edges
  (`WL steer: riding backwards, back onto edge N`, once per backward ride); a dead end stops it
  (`WL steer: dead end`).
- **Junctions** are chosen by the riding lane: right turn only at the right edge (0.5 m), left turn 1 m left of the center, otherwise
  stay on the route; the hint reads "Turn: ride to the right edge / keep left". In reverse there is no
  junction, the bike stays on its road.
- **What follows the direction of travel** (86.4): in reverse no segments, laps or power-ups count, a segment only
  forward in one go from start to finish. A lap counts at the start arc only when since the last one almost a
  lap of road has been ridden forward (`FWLLapGate`, for every rider, also in Automatic mode; a jump resets the
  arc) — reverse meters count against it, a side path counts with its meters, circling at the arc brings
  nothing; a power-up arc gives something again after a pickup only after 15 % of the lap forward. The
  race progress is the meters along the route (`CourseM`) instead of the speedometer; slipstream exists only from
  riders in the same direction. The 1 km profile, the arrow of the minimap, "Riders nearby" (+ means ahead of me in
  my direction of travel), the pacer hint and the route camera follow the direction of travel. The relay
  carries the steering angle on (protocol 8), so after turning around, fellow riders also stand backwards for the others and roll
  on in reverse.
- **Check runs**: `-wlsteer` switches on self-steering without the profile (the profile's "By hand" does not apply in
  `-wlshot` runs so that `check.sh` stays the same), `-wlturn=8,110` lets an autopilot ride and turn around at the given
  seconds. Since 16.12.2026 it turns from the lane straight across the road; before, it first drove out to the edge, and
  that trip to the edge was the only edge contact of a U-turn on 14 m. Two turns in quick succession therefore make a
  figure eight, and `Wattlands.Physics.Steer` checks that no edge is touched in the process (U-turn clip of the demo video).
- **Test ride** (86.5, 5.12.2026, with the autopilot instead of hands on the handlebars): Stelvio uphill from km 8.4 at 250 W
  through the first hairpin (km 8.6) at 13–15 km/h without edge contact; the U-turn at km 10.5 grazes the edge once
  (9 km/h), then 1 km backwards downhill at 50–57 km/h (back then still logged after the edge loss, on a flat strip a few
  percent below the impact speed; since then the log line gives the speed at impact) and 15 short edge contacts, almost all in
  bends that the edge would hold at 67–174 km/h — that is the sluggish lane control of the autopilot, which never brakes, not the grip;
  the big city (`-wlnocars`, 150 W) turns on 14 m with one strip during the turn (11 km/h). The values (3 m, 0.15 s,
  4.5 m/s², 40 %) therefore stay; the user accepted the step on 22.12.2026 without asking for other values.

#### Gamepad and mouse

Gamepad: left stick steers analog, D-pad up/down sets the power, L1/R1 shift gears,
L2 brakes, X activates the power-up, Y cycles the camera, Start opens the pause menu. In menus the D-pad
or left stick selects the row, left/right change the value, A triggers, B goes back. In the settings
the shoulder buttons switch to the next tab, L1 back.

Mouse in menus (106.1): a moving pointer selects the row under it, so the help and previews follow the mouse;
clicking a row selects and triggers it. On a row whose value reads `‹ value ›` a click on the left or right half
of the value steps it like left/right (`AWLHud::IsStepRow`; garage, profile, plan and zone rows only open their page or show).
The right button and the mouse's back button go back, a hand cursor marks what can be clicked. The mouse wheel
changes the value of the row under the pointer; on long lists (World & route, garage, workouts, rides) it scrolls
the list by three rows instead, and the pointer then selects the row that came under it. Long lists keep their
own window (`MenuFirst`, `AWLHud::FollowWindow`) instead of centring the selection, so a clicked row stays where
it is; Page Up/Down jumps one page. The gear icon in the header opens the settings,
a click on a tab below the accent line switches the tab.

Mouse while riding: bottom left, instead of the key line, there is a bar with buttons for camera (with a flyout over
the eight views), gear ±, ERG/SIM, photo, gestures (flyout with thumbs up, wave, elbow, winner pose,
point, drink and shake out arms), grip
(shows the current posture and cycles on), keys and pause.
Holding repeats: the gear keeps shifting, the camera keeps cycling through the views. A button is grayed out
when its key would do nothing right now; the pointer disappears when it stands still for three seconds and comes back with the
next movement or a click — so a click always counts immediately. Over a button a short
explanation appears in its own badge above the bar; it does not change the bar. The ride keeps running meanwhile. In a workout, to the left of the panel there is a column with three small icon buttons:
`+` and `−` shift the workout base by one percent, `»` jumps to the next segment like N; holding
repeats the steps. The percentage display is at the top in the header. The buttons stay in the background: a
faint veil with the style's frame that only takes on the full chip color under the pointer. Graying out
works as with the keys: `+` and `−` without a trainer and in the FTP test, `»` in the FTP test and on the last segment.
If a power-up is in the pack, its row at the top left is also a button: a click triggers it, like the
space bar. A running power-up only shows its remaining time there.

Without the editor as a standalone game:

```sh
"/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor" "$PWD/Wattlands.uproject" /Game/Maps/City -game -DisablePython -windowed -ResX=1600 -ResY=900
```

On first launch the game measures CPU and GPU and picks the detail level itself. The choice is saved in
`Saved/Config/.../GameUserSettings.ini`. The detail level controls Unreal scalability
(Lumen, shadows, view distance, post-processing) and the density of grass and undergrowth.
"Maximum" is the cinema level: most realistic, but needs a strong GPU.
Changing the level in the pause menu (World & graphics → Graphics) applies the scalability once on closing the
menu and rebuilds only the detail-dependent decor of the road (106.18): the road wear ribbons exist from "Hoch"
on and are shown or hidden, the ground cover is scattered again with the new density and view distance, the
bike materials are reloaded. The whole road is no longer rebuilt: the old rebuild took 35 s on Coast per arrow
step, while re-scattering the ground cover takes 0.2–0.8 s and adding the wear ribbons back on an upward change
2.7 s more (measured on Coast; the engine's own `ApplyNonResolutionSettings` costs 3.3–3.5 s whenever it lowers
a level and 0.14 s to "Maximum").

Frame rate per level (MacBook, 1280×720, 250 W, battery and low power mode — higher on mains power and with
normal power mode). Target and measurement of 25.10.2026 (city of 23.10.2026; since 2.11.2026 the city runs
at level 3 with 54 instead of 45 fps and at level 4 with 47 instead of 18, see below):

| Level | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| Target (fps) | 60 | 45 | 30 | 24 | 15 |
| Jungle | 88 | 53 | 43 | 22 | 15 |
| City | 120 | 120 | 80 | 45 | 18 |

**Terrain 40 × 40 km (104.1, 12.12.2026).** For the new island coast we measured whether a single
`ALandscape` of this size still bakes: a throwaway map with a square `AWLRoad` of 37 km edge length
(with the 1.5 km margin the terrain becomes 40 × 40 km). 8 m grid: bake 35 s, map 273 MB. 4 m grid
(100 M quads): bake 141 s, map 864 MB, the editor reached a good 6 GB in the process. Both runs ended cleanly,
so it stays at one map over the whole area at 4 m, plus World Partition streaming and landscape LOD;
if the frame rate falls below that of Sella (27–33 fps, 104.8), we go to 8 m.

The first built island coast (104.8, 12.12.2026) confirms this: 202 km of network on 42.9 × 45.1 km of terrain at 4 m,
map 287 MB, build in about five minutes, in game 53.6 fps at detail level 4 (1600 × 900). Land and sea come from
the outlines of the network data (`Scripts/coast_network.json`); the towns came with 104.12–104.14. With the scatter
over all edges (104.9: olives, jacarandas, maquis, grass, rocks, anthuriums) it is 45.4 fps at detail level 4 and
14.7 s load time (1600 × 900, run from `check.sh Coast`); the scatter stands in the map with 58,199 decoration and 1,312,361
ground-cover instances (transient, not serialized) and mostly costs load time. The roadway
stays at about 50,000 spline-mesh pieces every 20 m, because this frame rate already exceeds the target (Sella: 27–33 fps);
1 km meshes and plant cells are only needed if the towns push it down.

**Single rocks instead of rock fields (104.19, 13.12.2026).** The coast's scatter layer used `coast_rocks_01` —
a photogrammetry **field** of 59.5 × 42.5 m, not a single rock — at 20 m spacing and scale up to
2.5, i.e. rigid fields up to 150 m wide per instance. The scatterer places each piece rigidly on the lowest
of its five terrain probes; over every dip the stones hang in the air by meters (user:
"quite a lot of rocks are floating in the air"). `check_placement.py` could not see it: builder and check
test the same five points (pivot and the four corners of the footprint), the interior is missing in both. Since
104.19 the coast scatters only single rocks (`boulder_01` 1.8 m, `namaqualand_boulder_03` 3.1 m,
`coast_rocks_05` 4.0 m, scale 0.8–1.5); the check warns for every scatter mesh whose asset is wider than
20 m and more than four times as wide as tall ("a flat piece that large hangs over every dip"; a 24 m
wide tree crown above its trunk stays quiet). Check the size before choosing: the glTF in
`RawAssets/PolyHaven/Models/<id>/` states it in its accessor bounds.

**Bays: roads by the sea (104.21, 14.12.2026).** The user found that the world did not look like a coast — and
was right: only 3.9 % of the network lay closer than 300 m to the shoreline (Scogliere on average 1 km), one rode
through green meadows. `coast_plan.py` now lays the shoreline as a bay along the coastal roads: `bay_shore()` takes
the road course between two length fractions, pushes it seaward (104.24: 60 m, `BAY_OFFSET` 0.045; 104.21
started with 173 m)
and joins the corners as a miter so the line does not fold over the road at sharp bends. Which side
is the sea is decided by the route to the hand-drawn coast (`MAINLAND_HAND`, the old line; a
fixed probe would land on land again in a shallow bay). Bays at `capo` (Capo Nord), `lido` (Portavela to
Marina Serena to the Salinen south) and `saline` (Capo Sud, only after Marina Serena — a bay straight through
the leveled town area would have put half the town into the sea); the beaches `Lido Lungo`, `Spiaggia Serena`
and `Cala Bianca` lie on the new shoreline. Afterwards, on the 200 m grid over all edge points (islets
included, state of 104.24 after the 60 m bay) 15.4 % of the network is < 300 m from the shore (104.21 with 173 m: 14.8 %,
before 3.9 %) and 19.8 % < 500 m; route lengths and
elevation gain stay within bounds (Gran Fondo 133.7 km, 1345 m). The selftest demands for these three edges a
median under 100 m and at least 25 m distance to the shore (since 104.24 — the plain 60-%-under-300-m test passed
even at 173 m) and that no road falls into the sea. Deliberate: the descent to Capo Sud lies in places on
an embankment up to 22.7 m above the terrain, because it may only shed the elevation difference from the Marina junction at 12 %;
that is a hill descent, not a beach embankment (the road itself stands 5 m above the slope there).

**Cliff coast instead of green plain (104.25, 17.12.2026).** The user's next finding: coastal roads lay
at 10 m, the sea was barely visible from the roadway. `BEACHES` now carries cliff sections
(`kind "cliff"`: Scogliera Nord, del Capo, del Faro, Ovest, delle Saline) — the shoreline at `capo` and
`saline` gets the cliff profile there (3 m beach, then 1.5 m/m), and the land rises by
`CLIFF_LIFT_M` = 55 m with a `CLIFF_FADE_M` = 40 m ramp: at `capo` and `saline` the road runs 60 m behind the shoreline on the
plateau, below it the wall drops to the sea. Which coast is cliff is decided by the **nearest**
shore section (`cliff_weight()` in the script, `WLCliffSectionWeight` in `WLRoadNetwork.h`), and the plateau
fades out 600–1200 m inland so that the hills stay unchanged; FLATS come afterwards, so a harbor in
a cliff bay stays flat. The JSON carries `cliff_lift_m`/`cliff_fade_m`, `WLNetworkGroundCm`
applies the lift before the flats. Cliff and beach sections are blended into each other over 240 m
(`0.5 + (distance to beach − distance to cliff) / 240`), otherwise the terrain jumps by 55 m at every section boundary.
The edges then stand at these medians: Küstenstraße Nord 122 m (was already the mountain route before),
Scogliera del Capo 52 m (before 10), Salzstraße 65 m (before 10), West 50 m; the Lungomare stays at 10 m on the
beach. `MI_Ground_Coast` keeps `RockSlope` 0.8: rock appears where the normal becomes flatter than the value,
so the 56° cliff wall (normal 0.56) has long carried it.

**Stone parapet and coastal vegetation (104.26).** The cliff roads now carry the dry-stone-wall parapet
of the references: `AddNetworkParapets()` walks every network edge, determines the sea side once per edge from the
land field (not per point — otherwise the wall breaks into stubs), checks every 5 m whether the ground 12 m beside the
road lies more than 3 m lower **or** the sea is closer than 60 m, and then lays a 0.9 m high,
0.45 m wide ribbon of `M_Stone_Wall_Dry` 1.6 m behind the road edge (105.1/105.11: within 60 m of the sea only a
cliff section walls the road, or a drop where the probe is already at sea; 0.7 m of pale `M_Stone_Wall_Coast`); the probe sits 20 m beside the
road because the 25 m blend band still keeps the ground closer to the roadway at road height. Runs under 60 m
are dropped, bridge edges and the Lido edge (the promenade with its own railing stands there) are exempt.
Log: `WL coast parapets: 16 runs over 16.6 km`. `roadside_walls=True` in the coast call switches them on; the
heavy walls and guardrails of `BuildRoadFurniture` (edge 0 only) no longer run in network mode — edge
0 there is `nord1`, a 1.6 km connector without coast.
The vegetation follows the references: palms now stand only at the Lido promenade, jacarandas only in the
towns, the tropical flowerpot (`anthurium_botany_01`) is gone, and the scanned coastal grass
(`coastal_grass()`, tundra and rough meadow grass from `/Game/Fab/Plants`, 0.7 m spacing, first 10 m) replaces
the old Poly Haven turf.

**Sea glitter and haze (104.27).** `AWLRoad::WaterSurface` sets `BaseRoughness` 0.10 for the sea instead of 0.25 —
the high value had been set against blocky Lumen reflections and swallowed every sun glitter; the surf
lies tighter at the cliff foot with `FoamDepthM` 1.0. The fog is at 0.0016 (104.23: 0.0012) so that the
headlands run softly into the sky. The 0.10 lets the blocky Lumen reflection of the scene through again,
against which 104.22 had set the 0.25 — knowingly accepted: the sun glitter is worth it,
and a bike as a blocky silhouette in the water was not visible in the comparison shots. A visible
sun glitter at a distance the change does **not** bring: the 16 Gerstner normals with 2.6 m wavelength
average out over kilometers to a smooth surface; for that `M_Water` needs detail normals or a
sparkle term (done in 109.1, see there). Rejected: tinting the coast's `FarColor` blue (0.16/0.24/0.30) —
the far-effect blend from `FarStartM` 150 m pulled the whole slope above the road into pale with it; the
coast keeps its dark olive, and the depth comes from the fog.

**Flat bridges, water only under the deck (104.29).** Two findings from the user: "The bridges should not be so
high" and at the Gran Fondo start the joining road ran through the bridge railing. The cause of the first was
the node height: the four bridges end on island nodes that since the cliff coast (104.25) lay at 50 to 60 m,
and the deck followed the straight connection between them — 53 m high over the water. Now
four FLATS hold the bridge landings at 12 to 14 m (`coast_plan.py`), the island road only climbs behind the
abutment. `BRIDGE_CLEAR_M` is at 4 m, the arches are flatter (suspension 4 m instead of 9, beam 1.2,
deck/causeway 0.6). The second finding was a railing without a gap: the first and last 25 m now stay open
(`RailGapCm` in `AddNetworkBridges`).

That brought out the actual bug: a bridge edge is not a pure bridge. The four edges lie 28 to 61 % on land
(Pont Lungo 1.3 km in one piece), and a deck that stays 4 m above the water there
lies up to 56 m **inside** the rock. Therefore `coast_plan.py` now writes `water` (water sections in meters) per
bridge edge into the JSON: over the water the deck holds 4 m plus arch, on land it follows the terrain and the
12 % profile (`limit_profile`). `AWLRoad` marks only the water sections as a bridge in the sample list —
there the ground stays unshaped (sea), on land the normal road corridor applies and cuts the alignment
into the terrain. Railing, girders and piers also stand only on the water sections; the pylons
of the suspension bridge and the arch window of the causeway sit in the longest water section instead of at one third of the
edge. Rejected: excavating a channel under the deck (FLATS along the edge) — the discs lay 200 m
apart and did not reach the terrain; besides, a 1.5 km long canyon through the cliff would have looked like a
bug.

**Green start (104.30).** Portavela, the Gran Fondo start, was bare: `town_layers` in `build_maps.py` had
no ground cover for the town zone, and the coastal grass only stood from 10 m distance at 3 m spacing. Now
`coastal_grass()` lays grass (Megascans tundra, rough meadow, cocksfoot) up to 20 m distance on a 0.7 m grid
and at 0.7–3.0 m size, the town zone gets ground cover, `wild_rooibos_bush` and succulents; palms stay on
the Lido promenade, jacaranda in the towns. The succulents stand globally on a 3 m grid (1.5 m only in the
town zone), otherwise every meadow looked like a cactus field.

**Minimap with terrain (104.31, 18.12.2026).** The map at the top right drew only the road layout.
Now the painted terrain lies beneath: `Scripts/dump_world_maps.py` reads height grid and
road splines per world from the baked map (line of sight downward, only the landscape answers), `Scripts/make_minimaps.py`
paints an image from it (green→dry→rock, snow from the world's snow line, sea only at the coast) and
`Scripts/import_minimaps.py` stores it as `/Game/UI/Map_<world>`; `build_all.sh` calls all three after the
map build. In the HUD `UWLHudWidget::EnsureMapTexture` loads the texture once per world (`DoesPackageExist` before
loading; if it is missing the map simply stays as it was), `PaintMap` draws it as an image and lays the roads
over it as spline polylines — before they were chords between nodes that ran straight across
bays on the painted terrain. The image section is a square around the roads with 300 m margin each side, exactly as in the dump, so that
the lines lie on the painted roads. In the route menu the shown route carries the accent color, the
other paths stay pale; the rider arrow (accent, direction of travel) is missing when a route other than
the active one is shown. Preview of all worlds: `Saved/MapPreview/alle-welten.html`.

**Sharper maps and the world page (106.3, 19.12.2026).** User: the world maps were too coarse in the menu.
`Scripts/dump_world_maps.py` now samples at 512 × 512 instead of 192 × 192 (measured: the whole set under three
minutes, the stage of `build_all.sh` allows 30); the painted PNG was 512 px before, so the terrain now arrives at
that size instead of being upsampled. The world page (step 3) shows the marked world's
whole painted map in the right column — no route, no start, no finish, since no ride is being set up yet;
`UWLHudWidget::EnsureWorldMapTexture` loads `/Game/UI/Map_<world>` for the marked world (the loaded one on the
other pages), a downloaded world without a painted map keeps the plain card. On the start map the page lays out
like the others for it (the paper covers the rider), so the map is there in the main-menu flow too.

**Edge, harbors, load time and water (106.17, 19.12.2026).** User reports on Coast after 106.3–106.5:
- *Frayed tarmac edge:* `AddEdgeFringe` passed `Band` as `EdgeSide`, which made the 0.9 m shoulder-texture band solid
  on its road-side long edge and frayed toward the asphalt; `-Band` puts the solid part on the asphalt edge on
  both sides and dissolves inward over the tarmac (commit `4d5b3d8`).
- *Load time:* `AWLRoad::Build()` ran twice during a Coast load (`OnConstruction` during the level load and
  again in `BeginPlay`), about 75 s each (coast scatter: 553 755 instances, 3.1 M ground cover pieces), and a
  problem restore added a third build via `WLDetail::Set → Rebuild`. Now `OnConstruction` returns early in a
  game world (`IsGameWorld()`; tests call `Build()` themselves), `WLDetail::Set` rebuilds only when the level
  actually changed (`AutoDetect` rebuilds itself when the benchmark changed the level, because the benchmark
  writes the settings before `Set`), and the scatter runs faster: the beach and cliff section walk of
  `TerrainHeight` was the hot spot (435 segments, twice, per probe). A 500 m grid of the beach segments (`FWLShoreIndex`, flat cell table,
  `AWLRoad::ShoreAt`) answers the nearest section, the nearest cliff segment and the nearest non-cliff segment
  in a few rings, stopping once the cliff lift (zero beyond 1.2 km) and the cliff weight (saturated 120 m
  beyond the nearest cliff section) cannot change; ties keep the earlier segment. The scatter also keeps one
  64-cell corner-height cache for the whole pass instead of five cells per piece, and ground cover skips the
  per-instance custom data (`M_Foliage` never reads it; facades still get it). Measured on Coast detail 4:
  `LoadMap` 155.7 s → 74.1 s after the single build, → 38.5 s (scatter 33.4 s) with the shore grid; a second
  problem-restore load measures the same 38.4 s.
- *Water reflections:* see the sea look note below. Water reflections now use SSR
  (`r.Water.SingleLayer.Reflection=3` in `Config/DefaultEngine.ini`, `[SystemSettings]`), the sea's
  `BaseRoughness` is 0.3, the sea plate is out of the Lumen scene and distance field, and the coast's
  post-process screen traces are back on for the opaque reflections (`grading()` no longer has the
  `screen_traces` switch).

**Load time and detail switch (106.18, 20.12.2026).** User reports: switching the detail level in the pause
menu hung the game for minutes, and the load time was still to be lowered.
- *Scatter on all cores:* `AWLRoad::Scatter` is a list of independent jobs (each scatter layer along the lap and
  its side paths, each roadside zone layer) with the same seeds and order as before. They run on threads of their
  own (since 106.20 one worker per core, at most 16, one of them on the game thread; the task graph of the
  game only has four worker threads),
  each with its own 64k-cell cache and result lists; the results merge in job order, so the layout is exactly
  the sequential one (verified: Coast detail 4 553 705 instances, 3 109 099 ground cover pieces; detail 1 875 009;
  detail 0 486 040; after the 106.18 houses 553 599). The grid vertex heights of the 4 m landscape are shared
  through a lock-free direct-mapped cache (`HeightVertexCache`, 4M slots = 32 MB, key (vx, vy) 14 bits each plus 1
  in the high 32 bits, float bits in the low 32), filled once for all jobs and reused by the ground-only pass;
  `FLandscapeCell` is a direct-mapped table (the linear scan fell back to slot 0 on every miss) and computes
  only the three corners of the quad's triangle that a probe reads. Coast `LoadMap` at detail 4: 38.5 s → 8.1–8.5 s
  (scatter wall time 1.35 s, CPU sum 13.8–15.4 s, merge 0.08 s; ground-cover components 1.44 s, others 0.32 s);
  detail 1 8.2 s, detail 0 6.3 s. The editor-side map build gets the same speedup per road rebuild.
- *Detail switch:* the old `WLDetail::Set` called `AWLRoad::Build()` per arrow step (~35 s on Coast each).
  `WLDetail::Step` (the pause menu row `EItem::Detail`) only records the pending level, `GetShown()` reports it at once;
  `FlushDeferred` in `CloseMenu` applies it once: `ApplyLevel` (the engine's `ApplyNonResolutionSettings` costs
  3.3–3.5 s whenever it lowers a level, 0.14 s to Maximum) and `AWLRoad::RebuildDetail`, which shows or hides the
  saved wear ribbons (`WearComponents`, no destruction of 20k spline meshes) and destroys and re-scatters only
  the ground cover components (`Scatter(true)`); bike meshes reload. Measured on Coast: re-scatter 0.21 s (to
  detail 0), 0.36 s (Mittel), 0.56 s (Hoch), 0.81 s (Episch); adding the wear ribbons on an upward change
  `AddRoadWear` 2.7 s plus 1.3 s ground cover. `Get()` stays the applied level for the world and the problem
  report; only the settings row and its description show the pending choice (`GetShown`). The pending level is
  committed without a rebuild before quitting (the Quit row and `EndPlay` for a window close) and before every
  map change (`CommitDeferred` in `BeginLoad`); a PIE session clears it (`EndPlay`, `Init`). A full `Rebuild` (liveliness) builds at the
  applied level and keeps a pending menu choice; the problem restore (`WLDetail::Set`) applies immediately and
  skips its detail rebuild when its full rebuild follows; the hardware test (`AutoDetect`) saves at once and
  defers its decor rebuild to the menu close.

**Load time part 2 (106.20, 20.12.2026).** Measured phases of a Coast `LoadMap` at detail 4 (1600 × 900,
`-wlproblem` run; log timestamps of `WL road network`, `WL road index`, `WL land field`, `WL road wear`, `WL decor`):
- The network JSON is not the cost: `ParseNetworkJson` (FJsonSerializer) takes 37 ms for the 1.3 MB file (the
  earlier 1.27 s between the game class and the network log were world bring-up and module loading).
- *Ribbons:* the road, shoulder, fringe, edge and centre line ribbons of the 202 km network are 57,920
  `USplineMeshComponent`s (the dashed 6 m centre line alone 15,607; the two masked fringe bands and the shoulder
  9,520 each); creating and registering them took about 1.9 s, of which `RegisterComponent` alone was 1.59 s
  (`NewObject` 0.25 s, the spline queries only 0.12 s). `AddRibbon` now registers the pieces of one ribbon in one
  `FRegisterComponentContext` and calls `Process()` once, which inserts them into the scene in parallel:
  `RegisterComponent` 1.59 → 1.20 s plus 0.15 s `Process`, about 0.25 s saved. A real reduction needs fewer
  components (merging ribbons into custom meshes); not done here.
- *Land field:* `BuildLandField` (1.2 M cells × every outline edge) used `ParallelFor` on the four task-graph
  workers: 0.43 s. `WLParallelFor` (`WLParallel.h`, std::threads, one per core up to 16, calling thread working)
  takes 0.20 s. The scatter (538 jobs, 15.5–17.1 s CPU time, max job 0.3 s) runs one worker per core since 106.20:
  1.36 → 1.29 s on the 14-core M4 Pro.
- *Remaining on Coast detail 4:* level bring-up before the road build 1.84 s (map package, modules), ribbons
  1.5 s + other road build 0.1 s, bridges/promenade/signs 0.4 s, scatter 1.3 s + merge 0.08 s, the scatter
  components 0.3 s (non-ground) and 1.4 s (`AddInstances` of 3.1 M ground-cover pieces, ~0.46 µs each inside the
  engine; `PreAllocateInstancesMemory` and `bUpdateNavigation = false` measured no change), land field 0.2 s,
  after the scatter 0.2 s. Coast `LoadMap` detail 4: 8.13 s → 7.43 s (earlier runs 7.99–8.13 s; the measured
  parts account for about 0.55 s of the 0.70 s, the rest is run-to-run variance; 155.7 s before 106.17).

**Sea from afar (109.1, 23.12.2026).** The sea was one flat colour with a black band at the waterline. Two causes:
- *No surface normal.* The sea plate was a cube of 4 cm beside a width of several thousand km. The GPU scene packs the
  three scales of an instance with one shared exponent and 15 bits of mantissa (`SceneData.ush`), so the thin axis
  became 0 and its reciprocal destroyed the normal: no sun and no sky on foam and waves. The sea is a plane with
  equal scales now (the ice around the Ice route is the same plate); `Wattlands.Road.ScaleRange` fails on any piece
  whose scales differ by more than 1:32768. The earlier tuning of roughness and foam (104.22 to 106.17) was made on the broken surface.
  All of this was seen in the development build; whether a packaged build had the fault too was not tested.
- *Opaque after 5 cm.* The sea's scattering and absorption were meant per metre, the engine takes them per centimetre.
  `WaterSurface(EWater::Sea)` multiplies them by 0.01; the sand shows through and the colour runs from the beach to the deep.
The harbour basin of the City has its own dark, calm water (113.2, `AddHarbor`: per-cm scattering and absorption, `Swell` 0, short
low waves, no foam). With `Swell` 1, `M_Water` adds what stays
visible at a distance: five swell waves of 14 to 70 m, wind patches (`WATER_PATCHES`) that ruffle or calm the surface, a ripple whose cells keep the same area in pixels at any distance, and
darker weed fields. Rivers, brooks, oases and fountains leave it at 0 (their own look: 109.3). `Specular` 0.25 is the
2 % reflection of real water and tames the glare of the low sun.
Cost: 0.13 ms (`SingleLayerWater` 0.57 → 0.70 ms, bridge at km 0.35 of Inselacht, two runs each, 1600×900, detail
level 4). Measured per pass with the engine's CSV profiler: `-csvGpuStats -csvCaptureFrames=500` plus
`-dpcvars=r.GPUCsvStatsEnabled=1`, median of the last frames; the file lands in
`~/Library/Application Support/Epic/UnrealEngine/5.9/Saved/Profiling/CSV`. One pass repeats to about 0.03 ms, while the
whole frame time of the same build varies by up to 6 ms from run to run and cannot show a change this small.

**Beach (109.2, 23.12.2026).** Surf and wash share one clock, `SURF_CLOCK` in `setup_materials.py`: a wave every 9 s,
delayed along the shore so a front arrives in pieces, each wave with its own size.
- *Surf lines* (`SURF` in `M_Water`, only with `Swell`): foam fronts 16 m apart walk in from 75 m out. The way to the
  waterline comes from the depth of the bed where the view hits it and the 1.2 % of `WLShoreProfileCm`; change both
  together. Seen from low and far away the fronts lie twice as close as they should or more. Steep ground (cliffs,
  quays, hulls) gets no surf, by the normal of the bed.
- *Wash and wet sand* (`BEACH_WASH` in `M_Ground`): when a front arrives, a film of water runs 0.5 to 3.5 m up the sand
  and drains, its rim of foam stays as a fading line; the sand is dark and glossy up to about 15 cm above the sea.
  Static switch `Beach`, on only in `MI_Ground_Coast`, so the other worlds compile without it. The wash is not in the
  runtime virtual texture, whose pages follow late.
Cost: nothing measurable (Promenaden km 23.8, two runs each, before → after: `SingleLayerWater` 0.52/0.49 →
0.52/0.48 ms, `Basepass` with the landscape 2.23/2.20 → 2.23/2.15 ms).
*No judder (109.4):* the sea plate was one plane 4,500 km wide. Its corners lie where a float step is 16 cm, so with the
camera's sub-pixel jitter the water's height jumped by centimetres from frame to frame, and on a beach that falls 1 to
2 cm per metre the waterline and the surf jumped by metres, in the 11-frame rhythm of the jitter. A network world now has
two plates: one as wide as the map at z 0, the wide one for the horizon 50 cm below. The front of a surf line also rises
over at least 1.5 pixels. Measured on 150 frames of a standing rider at Promenaden km 23.5 (`-benchmark -fps=30 -dumpmovie`):
the back and forth between frames (mean second difference of the brightness at the beach) fell from 10.3 to 1.2.

**River and oases (109.3, 23.12.2026).** `AWLRoad::WaterSurface` knows three kinds: sea, river, pond.
- *Current:* every ribbon piece of water carries its two ends, directions and way along the river in custom primitive data
  (13 floats, `AddRibbon`); `RIVER` in `M_Water` works out each pixel's place along and across the river from them, so
  ripples and flecks of foam drift with about 0.9 m/s (`Current`) through every bend, away from the waterfall. The way counts along the road, 24 m
  beside the river, so a bend stretches or squeezes the pattern a little.
- *Stones* (`RiverRocks`, `AddRiverRocks`): groups of one big and up to two small stones, 34 m or more apart because the
  shader knows one stone per piece; bow wave, two arms and churned water behind the big one. None near the stone bridges.
- *Colour:* `RiverColor` and `RiverAbsorption` count per metre now, like the sea; before, the engine took them per
  centimetre and the river was a coat of paint. The Jungle's values are new.
- *Ponds:* the oasis is a hollow in the landscape with a bank line of its own (`WLPondShoreCm`, `WLPondBedCm`), 1.45 m
  deep, clear and nearly still, no foam. It was a square slab on flat ground. The fountain of the City uses the pond's water.
The water at the river (Jungle km 3.45) costs 0.35 ms (`SingleLayerWater`), all of it, not only the change.
Jungle and Desert need `WL_MAPS=Jungle,Desert` once, the hollow is baked into the landscape. Tests `Wattlands.Road.River`
and `Wattlands.Road.Pond`.

**Sea look (104.22, 14.12.2026).** The sea was navy blue and flat. `AWLRoad::WaterSurface(EWater::Sea)` now sets
for the sea scattering (0.02; 0.10; 0.11), absorption (0.42; 0.12; 0.08), almost white foam, `FoamDepthM`
1.6 (about 32 m foam zone on the 5 % underwater slope), `WaveScale` 2.6 and `BaseRoughness` 0.25 (0.15 since
105.11, 0.30 since 106.17 with SSR). The new
material parameter `BaseRoughness` (default 0.04 = the former `const_a`) replaces the fixed roughness in the
M_Water graph: at 0.04 the water mirrored the scene through Lumen's screen traces as a hard, blocky
image (bike and guardrail stood as a silhouette in the sea) — 0.25 blurs that. Rivers, brooks and fountains do not set
the parameter and keep 0.04 (since 109.3 rivers 0.15, ponds 0.2). Deliberately open: at extremely shallow viewing angles directly above the
waterline, dithering edges of the single-layer water surface remain; those lie in the engine surface, not in
the parameters.

**Palms, white sand, green ground (104.23, 14.12.2026).** Request from the user. Palms: the CC0 pack "Free Palm
Treez V3" (Nobiax, OpenGameArt, five models in centimeters, 2,048 map) is loaded by `fetch_assets.py`
(7z, unpacked with bsdtar), `make_palm_models.py` scales to meters, bakes a common 1K texture into the five
GLBs and `import_assets.py` imports them to `/Game/Palms`; they are scattered only in zones of the coastal edges
(`capo`, `lido`, `saline`, `sud1`, `ost`), 3–25 m beside the road, scale 1.8–3.4 (the models are 1.6–2.4 m
high, so 2.9–8 m in the terrain) — the mountains stay palm-free. The GLBs carry the common 1K map that
`fetch_assets.py` generates from the 2,048 TGA (RGBA: the alpha is the frond mask; brightened 1.35× because the
2012 map is much darker than the scans); Blender sets the alpha cutoff as GreaterThan 0.5 so that the
glTF exporter writes MASK and UE imports the leaves as masked foliage (with `blend_method` it wrote
BLEND, which gave translucent, shadowless fronds). Ground: `ATint` of `MI_Ground_Coast` greener (0.5; 0.72; 0.34), beach with `STint`
(1.32; 1.30; 1.24) almost white. Haze: coast `environment` 0.0012 instead of 0.0008 so that sea and sky
meet softly instead of on a hard line.

**Signs and advertising in the network (104.9b, 12.12.2026).** `AddSigns` and `AddAds` read only the first edge;
`AddNetworkFurniture` lays the same for the other 20 data edges: kilometer stones (white with green cap) every
1 km, 60 m distance to the nodes, billboards (two per edge over 6 km, otherwise one, alternating right and left
2 m beside the asphalt) and at every node with three or more arms, 20 m before it for each approach, a green sign with a
white arrow whose side results from the direction of the other arms. Bridge edges stay free, and whatever
terrain or an existing object occupies is skipped; if the preferred road side drops away, the
board goes to the other. State of the coast: 157 kilometer stones, 31 node signs, 29 boards. The boards stand
5.5 m beside the road center, where the terrain still lies at road level (the transition into the natural terrain
begins at 5.5 m). Life stays on the coast at boats and buoys (104.11) — spectators, animals and traffic
depend on properties that this map does not set.

**Bridges in the network (104.10, 12.12.2026).** Every network edge can carry a construction type in `coast_network.json`
(`bridge`: `beam`, `suspension`, `deck`, `causeway`). The road band is the deck; `AddNetworkBridges()`
adds what carries and edges it: railing and girders in 5 m pieces, piers every 40 m (every 12 m on the lagoon walkway)
down to the seabed, on the suspension bridge two pylon pairs at one and two thirds of its widest water run with
main cable, back-stay cables anchored in concrete posts on the deck at the run's two ends and hangers every 12 m,
on the causeway a fill with an arch window in the middle of its widest water run. Since 106.24
`WLWidestWaterRunCm` picks that run (test `Wattlands.Road.BridgeSpan`): the earlier start value 0..L (the whole
edge) always beat the runs, so the cables anchored at the edge ends on land and the hangers stood along the land
parts, ending 1.15 m above the road with no railing to carry them, and the causeway arch sat near the run's end
instead of its middle. An edge without a run list keeps the whole edge as before.
Since 106.29 the causeway arch is half an ellipse (`WLArchRing`, test `Wattlands.Road.CausewayArch`), 40 m wide, from
0.5 m under the water line to right under the deck, with a wall on top; the deck beam is only 0.6 m deep there. Before, a
half circle stood on the sea bed about 30 m down and its crown stayed under water: a solid wall, no opening.
The parts lie in two instanced cube layers (concrete, steel) with 800 m view distance; the heights of the
deck profiles come from the script (at least 4 m above the water, `bridge_profile()`; since 104.29 only over
the water stretch, see the paragraph on 104.29).

Under a bridge the terrain stays as it is: `FindNearestInGrid` marks bridge samples, and
`TerrainHeight` takes the nearest *non*-bridge path within the corridor width there (otherwise the natural terrain).
So the sea lies under the deck instead of an earth embankment. Since 104.29 only the water sections of the edge
carry the bridge mark (`water` in the JSON); the land pieces are normal road and shape their corridor themselves.
`check_placement.py` measures every bridge every 5 m on the
water stretch (land pieces of a bridge edge lie on land and are skipped): outside
the 60 m at the abutments the deck must not lie less than 5 m above the water, not less than 1 m above the seabed (that would be
an earth embankment) and nowhere in the terrain. First run: 4 bridges, 32.0 km, 1,187 piers, deck at least
12.8 m above the water and 13.9 m above the ground.

**Boats and buoys (104.11).** `AddSeaBoats` in network mode no longer runs only toward +X: 14 slots (liveliness
scaled) are distributed over the edges, each sets off from the edge middle to both sides and in both
directions of travel until `CoastDistance` reports 120 m of water; each boat has a buoy pair attached that lies 40 m before
the shore. Edges whose middle already lies in the sea (bridges) get no boat. Measured at liveliness 2: 13 boats on
the coast, terrain and routes unchanged.

**Harbors (104.12).** Every place of kind `town`, `harbour` or `village` below 60 m elevation gets a basin
(`AddNetworkHarbors`): 104 × 60 m, floor at −6 m, water at sea level (the sea plate fills it, no
separate water), quay wall 8 m thick up to 1 m above the road, two end walls; the seaward side opens into a
channel that leads as a 40 m wide bed with 40 m slopes up to 200 m behind the shoreline — the roads
lie 250–1000 m inland, a harbor without a channel would have no water. `TerrainHeight` lowers basin and channel
via `HarborSpots`; inside the road corridor the terrain stays standing so that a curved coastal road
does not hang over the basin. Marinas (Marina Serena, Porto Isola) get three finger piers with eight masts
and hulls each, the others (Portavela, Calafonda) two ships at the quay, Calafonda three fishing boats (`ship_pinnace`).
Measured: four harbors, bake and `check.sh Coast` green. Borgo Serra (260 m) stays without a harbor.
Since 106.17 a basin may not cross another road. At a junction several edges meet at the place's node; the
nearest sample (on one of them) put Marina Serena's quay wall straight through the Lagunen-Lasso (user report,
19.12.2026, "the bridge goes through the road"). The harbor now tries the samples within 200 m of the nearest
one, closest first, and takes the first whose basin footprint (104 m basin ± 4 m half of the 8 m end walls,
from the front face of the quay wall out 60 m plus the 3 m terrain rim, sampled every 3 m) keeps at least the half road width
plus 2.5 m to every road centre (`FindNearest`); when no candidate is clear the place is skipped with
`WL network harbors: no clear basin for <place>, skipped`.

**Towns, lighthouses, salt pans (104.13).** `FWLRoadsideZone` now carries an edge ID (`edge`): a zone
scatters on exactly this data edge with fractions along the edge, without an ID as before on the loop. For each town
(Portavela, Calafonda, Borgo Serra, Porto Isola, Marina Serena) `build_coast` lays a zone around the nearest
point of every edge within 400 m (±320 m since 105.6, before only the nearest edge ±260 m) with three rows of
coast houses (`make_coast_models.py` since 106.18, cube facades before), street lamps and jacarandas; the
`vigne` edge gets a zone with dense low shrubs as vineyard rows (no vine model in the
Poly Haven set). `AddNetworkLandmarks` builds two lighthouses from cubes at Faro and Capo Sud (tower of three
tapering stories, gallery, lantern, red roof, keeper's house) and six salt basins at the
`saline` edge on the beach (white crust, four low walls). Measured: two lighthouses, six basins,
157 tests green, 45.4 fps.

**Promenade (104.14).** `AddNetworkPromenades` lays along the `lido` edge (17.2 km; the name comes from the
beach, the road itself lies 0.6–1.4 km inland) on the sea side (determined from the land field) a
3 m wide sidewalk 8 cm above the asphalt, a railing of two bands and posts every 3 m at 6.9 m beside
the road; 35 m before both nodes it ends so that the Ponte and Laguna roadway at the Lido ends stays
free. Lamps (every 35 m, 5.0–5.4 m from the center) and benches (every 90 m, 4.6–5.0 m) are scattered by a zone on
the same edge. The beach kinds (sand, shingle, lava; the code can do cliff) have shaped width and
shore height since 104.7. Measured: 157 tests green, 45.2 fps at detail level 4, 17.2 km of promenade.

**Beach material per kind (104.14b).** `BakeLandscape` writes from the shore sections of the network data two
landscape layers `Shingle` and `Lava`: full coverage up to 20 m distance from the shoreline, falloff up to 150 m, 30 m
end falloff, the pure function `WLBeachWeightsAt` (`WLRoadNetwork.h`) with the test
`Wattlands.Road.BeachWeights`. The weights go via `FLandscapeEditDataInterface::SetAlphaData` with an
**invalid** layer GUID directly into the final component weightmaps — only those are read by the scene proxy, and only
this way do the weightmaps come into existence at all: `ALandscapeProxy::Import` left no weightmap in any
component in the bake, and the editor's edit-layer merge does not run there (`ForceLayersFullUpdate` returns without
touching the components). The
layer info assets `LI_Shingle`/`LI_Lava` (in `/Game/Materials`, created by the bake on the first run) get
`FinalWeightBlending`: since 5.7 the default is `None` ("no weight blend"), and a layer without a
blend method stays out of the final weightmap set. After writing, every occupied component gets
its usage entry via `InitializeLayersWeightmapUsage(FGuid())`, otherwise the terrain crashes on load
(`FindChecked` in the usage map). Log: `WL beach layers: … sections … vertices covered` and
`… components carry the weights`.

`M_Ground` reads the weights with `LandscapeLayerSample` and blends the
S layer (sand, everything below 1.5 m above sea level) against `clean_pebbles` (gravel, Cala Bianca) and `coast_sand_02`
with dark lava clay (black sand, Spiaggia Nera); `Saturate((weight − 0.25) · 4)` gives the band a hard
edge, the rest stays sand. Worlds without the layers have weight 0, so their image is unchanged. Only the
base color changes — normal and roughness stay those of the sand —, which costs two additional
texture samples (gravel and lava) in the terrain shader of all worlds.

Parameters of a newly built terrain instance (texture, scalar, vector) reach the terrain without rebuilding the
map; the earlier note "map rebuild required" was a false conclusion drawn from a broken intermediate material state.
Landscape layers, on the other hand, belong to the bake: changing the weights needs a map rebuild
(`build_maps.py`). The weights are attached to the components, not to the instance — a test with
`BaseColor = layer weight` shows the band along the coast (gravel) and 0 (dark) inland.

**Hills in the terrain (104.17).** The roads of the coast network are designed from the hill field of `coast_plan.py`
(base 10 m above sea level, eight hills up to 910 m, ten flats for harbors, towns and bridge landings). Until 104.17
`TerrainHeight` in network mode only used the generic noise (20 m amplitude, no mountains) and blended over
25 m next to the road — roads at 70 to 900 m stood on embankments with steep flanks. Now
`coast_plan.py` writes the field into the JSON as `base_m`, `hills` (center, peak, spread in meters) and `flats`;
`WLNetworkGroundCm` (`WLRoadNetwork.h`, test `Wattlands.Road.NetworkGround`) builds the ground from it — the
highest hill wins, the hills fade out over the first 50 to 550 m inland, flats make towns and
harbors flat —, and in network mode `TerrainHeight` takes it plus 35 % of the noise as relief, then, as
before, the beach or cliff profile (the clamp at 0.35 · distance to the coast caps the field at cliffs;
since 104.25 `CLIFF_LIFT_M` raises the land at cliff coasts by 55 m, the clamp allows it). A change to the
hill field needs a map rebuild.

**Holiday coast (Phase 105).** The user found the coast a bleak steppe; 105 redraws it as a Mediterranean island
with Caribbean water.
- *Land (105.1):* the mainland no longer runs to the map edge; `bay_shore()` pulls the shore to 40–80 m from every
  coastal road (with a `centre` for the islands, whose sea side the hand-drawn mainland cannot tell). `BASE_M` is
  5 m, six low hills keep the plains rolling, the harbour towns sit at 5–6 m on their coves. Cliffs only at Capo
  Nord and the lighthouse rock; `cliff_weight()` / `WLCliffSectionWeight` also end 600–1200 m from the nearest cliff
  section, so a far shore is beach. Bridge landings stay at least `BRIDGE_CLEAR_M` above the water: no deck runs
  higher than 8 m over the sea (the Faro causeway stood 57 m up). 51 % of the land roads lie within 300 m of the
  shore (14 % before); the selftest of `coast_plan.py` keeps the share above 35 % and the decks at most 10 m up.
- *Shore (105.2/105.3):* `WLShoreProfileCm` (test `Wattlands.Road.ShoreProfile`): sand 90 m at 2 %, shingle and
  lava 30 m, default 60 m; the bed falls 1.2 % over the first 300 m (turquoise shallows), then 5 %, at most 30 m.
  The sea scatters turquoise over the shallows (0.025, 0.15, 0.22 per metre since 105.12, see *Look*).
- *Ground and light (105.4):* `MI_Ground_Coast` green meadow, sand to 2.1 m (the Megascans Thai beach sand with a
  bluish gain to near white; the Poly Haven sand keeps its own gain without the download), green verge; high
  white sun, light haze (fog 0.0005 with a blue inscatter since 105.12, 0.0008 before), a neutral grade. The scatter stops at 2.1 m on the network (`SandTopCm`).
- *Vegetation (105.5):* coconut (14 m) and date palms (11 m), Megascans palm bushes, marram grass and Thai rocks
  (`make_fab_models.py`) along every beach road; island trees out to 800 m; no Karoo plants. Measured: 570,586
  decoration instances, 28.6–32.2 fps at detail level 4 on the seven comparison spots (`WL fps` of `-wlshot` runs,
  1600 × 900).
- *Sand island (105.10):* Isola dei Pini is all sand. Its land outline carries `"sand": true`; the bake paints a
  "Sand" landscape layer over it, which the ground material takes as S at any height and slope; its dune hill is
  35 m (it was 90 m). Its two roads carry `"surface": "sand"`: a ribbon in the beach's own sand
  (`M_Track_Sand_Coast`) without shoulder, lines, give-way teeth, kilometre stones or ad boards, and
  `ESurface::Sand` for the ride (Crr 0.02, grip 0.55, tyre marks: 27.9 instead of 32.9 km/h at 200 W). Scatter
  layers with `bOnSand` (`layer(..., sand=True)`) stand only on the island, every other layer keeps off it — the
  palm forest of `build_coast`, 33 fps on piniost. The bridges stay paved, so their last 0.5 km on the island too.
  Test `Wattlands.Road.SandGround`.
- *Towns (105.6, 106.18):* low houses in three rows (8–16, 30–45 and 62–90 m from the road; a house reaches
  offset + half its width, 5.7 m at scale 1.08, so the rows never overlap: 21.7 < 24.3 and 50.7 < 56.3 m), spaced
  14, 16 and 18 m along the road at scale 0.9–1.08 and height stretch 0.9–1.1 (the scatter's aligned gap holds
  even spacing of the widest house: 2 × 5.6 + 2 = 13.2 m), and a villa every 700 m between the places (scale
  0.85–1.0, height stretch 0.85–1.0 since 106.23; until then it kept the cube facades' scale 9–12 and stretch
  0.45–0.6, so the real houses spanned 67–108 m in wall width and stood 28–58 m high). Since 106.18 the cubes
  are gone: `make_coast_models.py` builds five real houses (570 triangles each) with the farmhouse builder of
  `make_sella_models.py`, plaster on both floors, no balcony, a window row with shutters on the rear and on both
  gable walls (the scatter turns aligned layers in 90° steps) and a chimney — `coast_white_blue_a` (white,
  Aegean-blue shutters and door, terracotta roof), `coast_white_blue_b` (lower, whitewashed Cycladic lime roof),
  `coast_white_rose` (white, bougainvillea-rose shutters), `coast_pink_blue` and `coast_pink_rose` (pale pink
  plaster); no ochre. `import_assets.py` imports them to `/Game/Coast/Houses`, `setup_materials.py` reparents
  their materials to M_Gltf like the Sella sets. The four `M_Facade` cube instances (`Plaster_White`,
  `Plaster_White_Blue`, `Plaster_White_Pink`, `Plaster_Pink`) are gone. The lighthouse lanterns are a pale
  blue-white.
- *Beach life (105.7):* `WLBeachProps` (pure, test `Wattlands.Road.BeachProps`) puts a lido every 300 m of sand
  beach (every 600 m of shingle, parasols and loungers only; lava and cliff stay empty), 100 m clear of the section
  ends: two rows of six parasols 12 and 19 m from the waterline, each with two loungers, and on sand a lifeguard
  tower, a volleyball net and a beach hut. `AWLRoad::AddNetworkBeachLife` builds them from cubes (canopies white,
  teal, coral or navy per lido; culled at 500 m, towers and huts at 1.5 km) on dry sand only (5–210 cm above the
  sea) — so out of the dug harbour basins —, clear of the road verge; the sand island's beach stays wild. Log
  `WL beach life:` (lidos built of the stations).
- *Boats and lighthouse (105.6/105.8):* `make_fab_models.py` converts three Sketchfab models (CC BY): `boat_motor`
  (14 m cruiser) at sea and in the town harbour, `boat_sail` (Omega dinghy, bow turned to +X) at the fishing
  village, and `lighthouse` (20 m, red and white) at both capes (`LighthouseMesh`, the cube towers stay as the
  fallback, 15 m `KeepOut`). Since 106.18 the keeper's house behind each tower is the coast house
  `coast_white_blue_b` (`LighthouseHouseMesh`, door towards the road); the two cubes stay as fallback. A boat's GLB carries its waterline at z 0 and its footprint centred (options
  `waterline`, `flip`, `texture`); `AddSeaBoats` and the harbours put every ship at z 0 (the Poly Haven ships carry
  their waterline at the origin too, keels 2.0-2.4 m down). 40 sea-boat slots instead of 14 (each edge's middle,
  then its quarter and three-quarter points; 36 find open water, `WL sea boats: 36` on 19.12.2026). The lighthouse
  model is turned a quarter so one of its doors faces the keeper's house.
- *Look (105.11):* the sea scatters (0.02, 0.11, 0.2) and absorbs (0.45, 0.12, 0.03) for an azure deep water; since
  105.12 halfway back toward the first turquoise, scattering (0.025, 0.15, 0.22) and absorption (0.45, 0.09, 0.03),
  both per metre since 109.1 (times 0.01 in the code),
  because the 105.11 values read navy from the drone. `WaveStrength` 1.4. 105.11 had switched the Lumen
  reflection screen traces off on the coast (`grading(…, screen_traces=False)`), because Lumen reflected the
  bridge rails and palms as ghosts; with the traces off, Lumen's voxel trace reflected the 40 km sea plate and
  the long bridge decks as huge pale blocks in the water (user, 19.12.2026: "the reflections in the water are
  wrong"). 106.17 tested the alternatives on Coast: turning the screen traces back on made Lumen's reflection
  trace hit the water surface itself against the depth buffer (a flat cyan block across the sea, smaller but
  still there with `r.Lumen.Reflections.HierarchicalScreenTraces.RelativeDepthThickness` at 0.0002); SSR alone
  with 0.15 roughness reflected the bridge rail as a dotted white arc. Final state: `r.Water.SingleLayer.Reflection=3`
  (SSR) in `Config/DefaultEngine.ini` `[SystemSettings]` for all Single Layer Water, the sea's `BaseRoughness`
  0.30 (SSR blurs the rail arc into a soft sheen), the sea plate excluded from the Lumen scene and distance
  field (`SetAffectDistanceFieldLighting(false)`, `SetAffectDynamicIndirectLighting(false)` in `AWLRoad::Build`)
  so no opaque Lumen reflection can hit it either, and the coast's post-process screen traces on again for the
  opaque reflections. Checked on screen at the Lido (km 23.5, low view), over the sea toward the beach, at the
  bridge on Drei Brücken (km 3) and at the user's problem spot: clean deep water with a sky sheen, no cyan or
  pale blocks; rivers and fountains use the same SSR with their own roughness (109.3). The foam is cubic in depth — a solid white surf line over
  about the first 20 m with lace behind it — at `FoamDepthM` 1.0. The sea values are shared by every
  `WaterSurface(EWater::Sea)` (the Ice sea and the City harbour too), the foam curve by every water. The meadow is a
  deeper, bluer green (ATint 0.30, 0.56, 0.27) with grey-green macchia patches (B 0.25), the verge follows; trees
  stand from 6 m off the road, with three times the jacarandas, scanned willow/spindle shrubs and red poppies. The
  grade has saturation 1.08 and a slightly cool white; the sand track is a shade darker than the beach. The network
  bridges are white concrete with white rails, a 35 cm kerb under the rail and a 1.4 m fascia. The promenade is
  paved with pale seaworn tiles (`M_Stone_Slabs_Coast` since 105.13, falling back to `M_Stone_Slabs`), has a
  white-painted railing and palm bushes instead of planter crates; its layers carry `sea_side=True` (`bSeaSide`),
  which keeps them on the walk's side of the road (`SeaSideOf`, the promenade's own test). The coastal parapet is
  whitewashed (`M_Stone_Wall_Coast` on `white_stucco` since 105.13; the mossy sandstone stayed brown under any
  tint), 0.7 m high (`WL coast parapets: 11 runs over 9.3 km`), and within 60 m of the sea only a cliff section
  walls the road (the drop rule had walled the beach roads, where the ground falls to the sand).
- *Macchia (105.13):* the inland past 60 m was island trees on bare lawn and read as a park. Three more scatter
  layers: large Poly Haven shrub clumps (2.2–3.6×) every 10 m at 60–350 m, not ground cover so they stay visible
  from the drone; dense scrub (willow, spindle and the Poly Haven shrubs) every 5 m at 35–160 m and poppy patches
  every 6 m at 15–70 m as ground cover; about +8 % of the coast decor. No cypress, stone pine or dry-stone wall mesh
  is imported yet.
- *State at acceptance (105.9):* `WL decor: 91 meshes, 553755 instances` (570,586 after 105.5, 513,768 after 105.11),
  `WL beach life: 177 of 177 lidos`, 36 sea boats, 9.3 km of parapet, twelve routes from 19.9 km (Scogliere) to
  133.8 km (Gran Fondo, 1,097 m). 24.6–32.4 fps at detail level 4, mean 28.5, on thirteen spots (1600 × 900;
  a harbour town on Vier Häfen and the long bridge lowest).

**Frame rates of the worlds since phases 117 to 125** (26 Dec 2026, 1600 × 900, detail level 4, view from behind, one run each; "before" is 22 to 26 Dec 2026
at one to four places, so it compares only roughly; how low the slowest place is matters more than the best):

| World | Before | Now | Slowest place |
|---|---|---|---|
| Neon | 46–48 | 38–41 | km 5.2 |
| Ice | 32–37 | 36–53 | side view over the lake, km 13.2: 32 |
| Jungle | 22 | 27–32 | km 4.0 |
| Alps | 22–37 | 32–42 | km 6.65; drone at km 2.5: 31 |
| Villages | 33 | 37–44 | |
| Stelvio | | 31–50 | km 0.3 and 3.2; drone at km 13.5: 27 |
| Sella | | 36–47 | km 9.3 |
| Desert | 40 | 43–54 | km 6.4 |
| Station | 45 | 51–69 | |
| Coast | 24–25 | 26–34 | km 9.4 |

In the Jungle and on the Coast the crowns cost most. `WLLook::NanitePixels` lets Nanite draw them at two pixels an edge there (`r.Nanite.MaxPixelsPerEdge`):
Jungle km 2.7 21.8 → 27.6 fps, Coast km 9.4 22.8 → 25.6. The crowns stay full only because `tree_small_02` and the island trees keep their leaf area
(`NEEDLE_TREES`); without that they went bare.

**The Coast since phase 125.** Code: `WLRoadCoast.cpp` (methods of `AWLRoad`), `WLCoast.h` and
`WLRoadNetwork.h` (pure functions, tests `Wattlands.Coast.*`), map: `build_coast`, models: `make_coast_props.py`, `make_coast_models.py`.

- *Roads (125.1):* `coast_plan.py` swings every long straight and rounds the corners (radius of at least 100 m, nothing in sight for more
  than 200 m on a straight line), with ten hairpins on Monte Serra and twelve in two groups on Passo Serra. 205.1 km in all ("Explore", 2,140 m of climbing), Gran Fondo
  135.2 km with 1,112 m. The three changed segments and all twelve routes carry `Revision` 2, so their best times start anew. `M_Road_Coast` draws edge lines
  and worn tracks in the asphalt on every edge (`LineWhite`, `TrackDark`, `SideAsVerge` for the sides of the slab). Ribbons
  have draw distances (road 4 km, shoulder 1.5 km, lines 400 m); `-wlnoribboncull` measures them.
- *Towns (125.4):* `AddNetworkTowns` paves 3.5 m on both sides of the first 320 m of every road at a town, village or harbour, with lamps,
  benches, palms and tables (`WLCoast::StripPieces`); it stops at junctions, at other roads and on the sea side of the lido. Three closed
  rows of houses stand behind it (`house_row`, eight kinds); their zones carry `owns_roadside`: within 100 m of the road no other layer
  grows there. Portavela and Calafonda have a church on a paved square, Borgo Serra and Capo Nord a chapel; `place_coast_squares` takes the
  most even ground of all free places. Town boards and signposts carry the names of the places.
- *Harbours (125.1):* the quay lies level with the road (`AddNetworkQuay`), the railing stands at both ends only, and 18 berths hold
  sailing boats, cruisers and dinghies, a quarter stays empty (`MoorBoats`). Every third boat on the sea goes to and fro along the shore
  (`LaunchBoat`, `PoseBoats`, `WLNeon::Shuttle`).
- *Countryside (125.4):* vineyards with a vine model, dry stone walls, stone pines on the Pineta and in the back of the Pini forest,
  agaves and a lay-by at the capes, 32 salt basins with flamingos (`AddNetworkSaltPans`, place in `coast_network.json`), a surf beach with
  racks and boards; the lidos differ in size, a third of the places stays empty. The hills above 25 m are a drier green (`DryAmount`).
- *Life and light (125.5):* people at the water, at the huts and in the towns (from detail level 2 on, following the liveliness), gulls
  with real wings, parked cars. A rose evening (`WLLook::Evening`), sea mist from six to eight (`WLLook::SeaMist`), and light under the
  nearest lamps at night: `LightLamps` now takes the nearest road of the whole network.
- *Slopes and bridge ends (127.1):* what is parked or stands long on the paving (cars, benches, tables) takes the slope of the
  road (`TownPavingAt`, `WLParkedRotation`; also the parked cars of the City), lamps and palms stay upright. `AddRibbon` splits a road
  piece until it lies within 2 cm of the line the bike rides (`WLChordSagCm`): at the bridge ends the height changes by up to 2 m on
  a few metres between two level ends, the 20 m pieces lay up to 44 cm off and the bike dived into the asphalt.

Knobs for the frame rate:

| What | Knob | Without it |
|---|---|---|
| houses | `gap` of the three `house_row` in `town_layers` | map build |
| vines | `VINE_ROWS`, `VINE_SECTIONS`, `VINE_CULL_M` in `build_maps.py` | `-wlhidescatter=vine_row` |
| dry stone walls | `WALL_EVERY_M`, `WALL_CULL_M` | `-wlhidescatter=drystone` |
| stone pines, cypresses | spacing in `build_coast` | `-wlhidescatter=umbrella_pine,cypress` |
| verge grass | `coastal_grass(1.0, (0, 14))` | `-wlhidescatter=ground` |
| people | `WLCoast::BeachPeople`, `GroupsAwayM`, cull distance of the crowd | liveliness off |
| cars | `MaxCars` in `AddTownCars` | liveliness off |
| paving and furniture | 320 m in `WLCoast::TownStrips`, 600 m in `AddPropLayers` | – |
| boats | share of the berths in `MoorBoats`, `k % 3` in `AddSeaBoats` | – |
| salt basins | `Columns`, `Rows` in `AddNetworkSaltPans` | – |
| lamps | `WLStreetLights::PoolSize` | `-wlnolamps` |
| ribbons | `NetworkCullM` | `-wlnoribboncull` (longer) |
| sea mist | `WLLook::SeaMistDensity` | 0 |
| crowns of the island trees | `EDGE_LIMIT` in `setup_materials.py` (Jungle too) | materials |

Log lines: `WL place boards`, `WL towns`, `WL salt pans`, `WL beach life`, `WL beach people`, `WL town cars`, `WL sea boats`,
`WL scatter: N pieces left out in towns`; at the map build `WL coast square`, `WL coast lay-by`, `WL coast walls`.

Measurement runs (`-wlshot=…`) write `WL fps` to the log and report a missed target frame rate as a warning
("WL Budget verfehlt"). For a long ride instead of a screenshot, `-wlperf=60` writes the same
numbers plus used memory and the number of live objects once per minute — so a
stutter after an hour can be read in the log line instead of just felt. Also in the log are the longest frame
of the minute (real time between two frames, not the world time capped at 0.4 s), the number of
frames over 100 ms, and each of them as its own line with game minute and thread times.
`Scripts/perf_long_ride.sh` rides the 90 minutes and prints the lines as a table
(`--analyse <log>` evaluates an existing run). Expensive are area in front of the
camera, light and shadows: shortening the view distance of the trees gains nothing (300 m instead of 6 km:
29.4 instead of 28.8 fps, measured before 23.1), and thinning the trees from 60 m on does not either (2.0 → 2.8 m
spacing, from 250 m 3.0 → 4.5 m: 42.5 → 43.2 ms), because the haze hides them anyway.

Many riders (`-wlriders=200`, measured 24.10.2026, city, 250 W): 210 riders amount to
1,680 rider draw calls (8 material slots per rider) and 1.02 million rider triangles — the player high
(327,642), at that time all bots low (3,330; since 38.14 medium near the camera). On the GPU this costs almost nothing (level 2, 1280×720: 11.9 →
11.2 ms, 82.6 → 45.2 fps; level 4, 1280×720: 40.3 → 41.3 ms, 24.6 → 24.0 fps), while the game time rises
from 2.2 to 22.2 ms — the riding logic and the pose per rider are the next item for very
large fields. At 1920×1080 and level 4, 210 riders are no longer enough (12.6 fps, game 24.2 ms,
GPU 78.9 ms, budget warning) — the item there is the resolution, not the riders.

In network mode (Apple M4 Pro, city, 1600×900, 250 W, detail level 3) the game was GPU-bound: 45 fps at
21.2 ms GPU and 3.0 ms game time, around 2,900 draw calls, no CPU limit. Since 2.11.2026 it is
**54.6 fps** (median of three runs, 18.3 ms render, 17.5 ms GPU; single runs 54.2/54.6/54.8), detail level 4
instead of 18 fps now **47 fps**; scenario B (race with 20 bots) 44.6 → 53.4 fps, scenario A (field with
200 riders, level 2, 1280×720) unchanged at 46.6 fps, because it is bound by the game thread there (21.4 ms).

`Config/DefaultScalability.ini` overrides five values of the engine preset "Epic" (and for
"Maximum" the Lumen and shadow chapter from "Cinematic"): ScreenProbeGather at 32× instead of 16×, mesh SDF tracing
off, the probe result integrated at half resolution, the virtual shadows of the sun one mip
less sharp (0.0 instead of −1.5) and the temporal history at 100 % of the screen area. The Lumen scene
(atlas, cards, radiosity), view distance, sky and post-processing stay as the level sets them — at the same
spot no difference from the full preset can be seen. In detail, measured 2.11.2026
(city, 1600×900, one run each, last 5 s):

| Knob | fps | GPU ms |
|---|---|---|
| before (probe 32×, mesh SDF off) | 45.0 | 21.2 |
| Lumen GI fully off (comparison only) | 64.2 | 14.6 |
| probe 256× instead of 32× (no effect) | 45.2 | 21.0 |
| temporal history at 100 % | 47.0 | 20.4 |
| plus shadows one mip less sharp | 52.8 | 18.1 |
| plus probe integrated at half resolution | 54.2 | 17.5 |

The series ran with the probe at 256×; the final state in the file is 32×, the difference is
0.2 fps.

What gains nothing (0–2 fps above the baseline each): adaptive probes, shorter AO, radiance cache, spatial
filter, Nanite, clouds, fog, thinner trees, volumetric fog grid. One Lumen level lower ("High") gains
1 fps (46.0); disabled virtual shadows 3.2 fps (48.2), but they remove the cast shadows entirely. The
render resolution remains the second lever (menu row Display → Render resolution, takes effect immediately):
85 % 49 fps, 67 % 61 fps (measured 28.10.2026).

**UE 5.9 against 5.8** (116.3, 28.12.2026, Apple M4 Pro, 1600×900, 250 W from km 2.5, `-wlshot=30`; median of two
runs, fps 5.8 → 5.9; the frame rate is capped at 120):

| World | Level 0 | Level 1 | Level 2 | Level 3 | Level 4 |
|---|---|---|---|---|---|
| City | 120 → 120 | 76.1 → 79.4 | 57.7 → 58.3 | 46.5 → 47.4 | 42.0 → 42.2 |
| Sella | 120 → 120 | 76.6 → 81.6 | 61.5 → 62.8 | 51.0 → 52.0 | 42.5 → 42.7 |
| Jungle | 57.5 → 57.7 | 40.9 → 42.6 | 33.9 → 34.1 | 29.6 → 29.9 | 26.4 → 26.4 |
| Coast | 82.2 → 83.8 | 48.9 → 51.0 | 41.2 → 41.4 | 34.9 → 35.0 | 28.1 → 27.9 |

The 5.9 side of City (levels 1 to 4), Sella and Jungle was measured again two hours after the 5.8 side, with the material fix below; one control run per world on 5.8
at level 3 differed by at most 1.3 %. `perf_riders.sh`, median of three: A (200 riders) 43.6 → 45.2 fps, B (race with
20 bots) 44.2 → 45.4, C (normal ride) 69.4 → 70.4. The 5.8 numbers above (54.6 fps in the city and so on) are from the world of
2.11.2026, which has grown since; compare only within this table.

After the content rebuild (116.4, new rider on the 5.9 side), all worlds at level 3, same conditions, fps 5.8 → 5.9: Alps 39.7 → 40.3, City 46.7 → 47.4,
Coast 35.0 → 34.9, Desert 51.0 → 51.6, Ice 42.0 → 42.2, Jungle 29.4 → 30.1, Neon 42.0 → 43.0, Sella 50.4 → 50.4, Station 57.6 → 58.4,
Stelvio 34.2 → 34.5, Villages 44.5 → 44.9. Packaged app on the Coast (km 2.5, dynamic camera): 28.6 (release 1.4) → 28.8 fps, two runs each.

What 5.9 changes: level 1 is faster, probably because the engine now filters the sun's shadows there more cheaply
(`r.Shadow.Virtual.ProjectionMethodDirectional=1`; no disturbing difference in the pictures). Level 0 loses the volumetric clouds; the sky of
the Coast stood empty, so `DefaultScalability.ini` turns them on again (98.5 → 83.8 fps there, still not below 5.8). All other cvars in our
two config files exist unchanged.

**Imported glTF materials need their usage flags** (116.3): they are instances of `/InterchangeAssets/gltf/M_Default`, an asset of the engine.
Without the flags for instanced meshes and Nanite the game draws the grey default material. Up to 5.8 `import_space_kit.py` had saved the flags
into the engine folder; a fresh engine lacked them, and the palms of the Coast were grey. `Scripts/set_material_usage.py` now sets them on our
own instances after the last import (run it by hand after a single import); `check.sh` fails on "missing usage flag" in the game log of a map.

**Material scripts need a renderer** (116.4): in 5.9 `recompile_material` stops with an error under `-nullrhi`. `setup_materials.py` and
`setup_space.py` therefore run with `-RenderOffScreen` in `build_all.sh`; the import and map stages stay with `-nullrhi`. Warnings such as "No inputs to
Single Layer Water Material" in `setup-materials.log` come from half-built graphs and are harmless as long as the game log has none.

**Editor plugins and the package** (116.3): `AllToolsets` is on by default in 5.9 and pulled Movie Render Pipeline and OpenColorIO into the game
binary, while the cook runs without it (`-DisablePlugins`): the packaged app stopped at start with "Missing global shader
FOpenColorIOInvalidPixelShader". `Wattlands.uproject` therefore names it for the editor target only; the `EditorOnly` of the plugin itself is
not enough. Any other toolset enabled by hand needs the same `TargetAllowList`.

### 4. Riding with a smart trainer

Start the bridge in the terminal first, then the game. It connects the trainer via Bluetooth (FTMS),
sends watts and cadence to the game and sets the trainer's resistance to match the gradient.

```sh
python3 -m venv Scripts/.venv && Scripts/.venv/bin/pip install bleak   # once
Scripts/.venv/bin/python Scripts/trainer_bridge.py                      # search for and connect the trainer
Scripts/.venv/bin/python Scripts/trainer_bridge.py --name KICKR         # only devices with this name
Scripts/.venv/bin/python Scripts/trainer_bridge.py --simulate           # test without a trainer
```

It also works directly without a terminal: `-wlble` at startup lets the game itself search, connect and
control via Bluetooth (FTMS). A plain power meter (Cycling Power 0x1818) is taken after 5 s
if no trainer shows up; it then delivers only power and cadence, no control. Besides that,
a heart rate strap (0x180D) or cadence sensor (0x1816) connects as a second device. The
bridge remains the fallback for other platforms and for testing.

The native path runs on the Mac via CoreBluetooth (`Mac/WLBleMac.mm`) and on Windows via WinRT
(`Windows/WLBleWin.cpp`, since 12.8, `WindowsApp.lib`). Both make the same decisions and read
the same packet formats (`WLBleParse.h`); the Windows path has not yet run on any Windows machine
(`Docs/aufbau-windows.md`, section 9).

Measurements are distributed by connection after connecting (98.4): the second connection (heart rate strap, cadence sensor)
delivers only heart rate and sensor cadence, power and control point come solely from the power source;
each connection counts the crank separately for Cycling Power and Speed/Cadence. Heart rate 0 in the trainer field
(0x2AD2) counts as "no heart rate" and does not overwrite the strap. Like the UDP path, the parser caps power at
3000 W and heart rate at 250 bpm, so a broken packet does not become a personal best.

Battery level (101.1): trainers and straps that offer the Battery Service (0x180F, battery level 0x2A19)
are read for it when connecting (Mac and Windows). The device list and device page show
"· Battery 84 %"; if a connected device falls below 10 %, the message
"Battery low: …" appears once per device. Unconnected devices have no value — the service is only readable
during the connection.

Connection problems (101.1): If a connection attempt to the sensor stays without success and without error for 12 s,
the game aborts it and searches again instead of holding the slot until the end of the session. If CoreBluetooth reports
`Peer removed pairing information`, macOS holds a pairing that the device no longer has (after a firmware
update, battery change or "remove device" in a vendor app); every further
attempt then fails right away. The device list marks the device with "stale pairing – remove the device in macOS", and
the search no longer connects to it on its own; only a new device choice in the game or reopening
the device page (which clears the mark) tries it once more. Remedy: System Settings →
Bluetooth → remove device (for the H10 it also helps to take the battery out briefly), then
choose it again in the game.

Devices are chosen in the game: main menu, row Devices, Enter. The screen searches
and shows, per channel power, cadence and heart rate, the devices found with signal strength; left/right
switches between Automatic, Off or a device, the choice is then stored in the profile and reconnected at startup.
A channel that currently has a device attached turns green ("connected"); on "Automatic" it shows behind it
what the search found ("Automatic · KICKR CORE"). Without its own sensor, cadence shows the
power source, because trainers and power meters deliver it too (56.2). In the device list of a channel (Enter on power, cadence or heart rate)
the D key disconnects the device and switches autoconnect off, so the search does not immediately
connect it again; the choice stays stored, Enter on the device connects it again. If the channel is set to
Automatic, D sets it to Off. The Control row shows whether the device has a control point (ERG and gradient); without a
choice the game connects by itself as before. The ride uses Bluetooth for power as soon as
a power source is chosen, even without `-wlble`; a chosen heart rate strap or cadence sensor
alone leaves the power with the bridge. "Off" ends the search for this channel.

The Calibrate row starts the FTMS spindown on a trainer with a control point (Enter): pedal briskly
up to about 30 km/h and let it coast; the screen shows the status (running, done,
failed/not supported, do not pedal). A plain power meter cannot be calibrated.

The game reads Zwift Click remotes with `-wlbuttons` (or if Bluetooth is running anyway), plain text without
bonding (`Docs/research-zwift-click.md`). A Click v1 (service `19ca…0001`, frames `0x37`) opens its buttons
after the handshake text "RideOn"; its Plus acts like arrow right, minus like arrow left, i.e. lane change
and turn-off. A Click v2 pair (two pods, service `FC82`, frames `0x23` with a 32-bit button mask) connects
both pods (left and right told apart by the manufacturer byte `0x0A`/`0x0B`), opens the plain session
("RideOn" 02 03, then 00 08 00 and 00 08 10, FF 04 00), sends a bare "RideOn" every 3 s and resets a pod
(`0x18`) after 55 s of silence or when it announces that it stopped (the left pod locks without a recent
Zwift app unlock), so it reboots and reconnects before it falls asleep. Both pods mirror each press, so a
button fires only once. Left/right steer like the arrow keys, up/down and + / - shift the gears unless ERG
holds the watts (a running workout in ERG mode), Z switches the camera, A uses a power-up, B opens the
pause menu and Y gives a thumbs up (the first gesture). While a menu is open the arrows navigate, A
confirms like Enter and B goes back like Escape.
Older encrypted remotes (Zwift Play, some Click v1 units, ECDH/AES) are not supported.
After five failed connection attempts the search gives up; heart rate and cadence sensors
still connect automatically.

The remote is recognized by the Bluetooth device name "Zwift Click". Zwift and Zwift Click are trademarks
of Zwift, Inc.; Strava is a trademark of Strava, Inc.; Garmin, Wahoo, Tacx and Elite are trademarks of their
owners. Wattlands is not affiliated with any of these companies.

- Wake the trainer (pedal briefly) and disconnect it from other training apps or the vendor app.
- On first start macOS asks for Bluetooth for the terminal: allow it.
- The trainer difficulty (0–100 %, default 50 %) is set in the game: pause menu (M) or in the Trainer tab of the settings. It
  only scales the gradient at the trainer (10 % feels like 5 % at 50 %), descents are additionally halved,
  so the trainer does not go wild downhill. Speed and physics in the game continue to use the real gradient.
  The bridge passes the gradient through unchanged; its former option `--difficulty` no longer exists.
- Virtual shifting: Page up/down selects gear 1–12 (shown in the HUD, only with a trainer). A gear does not change the
  track physics; the bridge scales the resistance at the trainer (gradient, rolling resistance and CdA by
  0.70x to 1.25x), so shifting is noticeable even on the flat. Some trainers only evaluate the gradient.
- ERG: During a workout the trainer holds the target watts (FTMS "Set Target Power"). E switches in the HUD between
  ERG and SIM; SIM sends gradient and gear to the trainer again, the target watts remain display only.
  Some trainers only accept ERG after connecting; the bridge requests control at startup.
- The HUD shows the active source at the top left. If no trainer data arrives for 3 s, the keyboard takes over.
- Heart rate: If the trainer passes a paired chest strap through in the FTMS data, the bridge sends it along
  (`<watt> <cadence> <hr>` via UDP) and the HUD shows it. A separate heart rate strap only works via the direct
  BLE path with `-wlble` (0x180D) or via the ANT+ bridge; the Bluetooth bridge does not know it.

#### ANT+ via USB stick

With an ANT+ USB stick, `ant_bridge.py` takes over the role of the bridge. It speaks the same
UDP protocol as `trainer_bridge.py`, nothing needs to be changed in the game.

```sh
python3 -m venv Scripts/.venv                               # if not yet present
Scripts/.venv/bin/pip install openant                       # once, plus libusb (macOS: brew install libusb)
Scripts/.venv/bin/python Scripts/ant_bridge.py              # FE-C trainer, power meter and heart rate strap
Scripts/.venv/bin/python Scripts/ant_bridge.py --no-power   # power only from the FE-C trainer
Scripts/.venv/bin/python Scripts/ant_bridge.py --no-hr      # without heart rate strap
```

The FE-C channel controls the trainer via page 51 (gradient and rolling resistance) and for ERG via
page 49 (target watts); power and cadence come from the trainer or, if present, from the
ANT+ power meter, heart rate from the heart rate strap. The stick may only be occupied by one application, and
only one bridge runs at a time; do not start `-wlble` in parallel.

Since phase 83 the game also talks to the stick itself on the Mac (`Mac/WLAntMac.mm`, IOUSBHost):
with `-wlant` or as soon as an `ant:` device is in the device selection. The network key comes from
`Saved/ant_network_key` (16 hex digits; if it is missing, the stick stays closed and the device page reports
"network key missing"). Each chosen device opens its own channel; `-wlant` without a selection first searches
FE-C, after 5 s a power meter, plus heart rate strap and cadence. ANT devices appear in the
same list as Bluetooth devices ("ANT+ Trainer 4711", RSSI, `ant:<type>:<number>` in the profile);
per channel exactly one radio path applies, an `ant:` choice switches Bluetooth off for the channel and vice versa.
FE-C gets gradient (page 51), ERG (49) and rider/bike weight once (55); Calibrate starts the
spindown at the trainer (page 1, bit 7) or the zero offset at the power meter (page 1, 0xAA), the response is
page 1 again (FE-C: bit set; power meter: 0xAC/0xAF).
`ant_bridge.py` remains for Windows and as a fallback.

### 5. Rider profile

Weight, height, FTP and maximum heart rate are in `Saved/Config/<platform>/GameUserSettings.ini` in the section
`[/Script/Wattlands.WLProfile]` (`WeightKg`, `HeightCm`, `FtpW`; default 75 kg, 178 cm, 200 W),
there also the trainer difficulty (`TrainerDifficultyPct`, default 50), the experience (`Xp`, default 115,740,
i.e. level 99), the watt points, the
garage (`OwnedGear`, `EquippedBike`, `EquippedWheels`, `EquippedKit`, `EquippedHelmet`, `EquippedGlasses`,
`EquippedShoes`; `BikeKg` and `Aero` result from frame plus wheels), the badge progress
(`TotalKm`, `Koms`, `RidesDone`, `Badges`) and the state of the training plan (`PlanDone`; the lists with one
entry per line).
Until there is a profile menu, set them with a start option (see developer options below) or in the file.
Values outside sensible ranges are clamped on load. After every save of the profile, a copy
of the ini lies next to it as `GameUserSettings.ini.bak` (only if the ini contains the profile section); if the ini lacks
the profile section at startup (crash while writing), the game reads the profile from the copy and writes it back, log
`WL profile: … restored from …` (98.5). To reset the profile, therefore delete ini and `.bak`. The physics computes with rider plus bike as mass,
the air resistance (CdA) grows with height and weight, the HUD shows W/kg with the real weight.
Without power the bike coasts freely.
Zones: The big power number is shown in the color of its zone (Z1 gray to Z6 red, from the profile's FTP); the heart rate
has its own row in the color of its heart rate zone (Z1–Z5 from 60/70/80/90 % of the maximum heart rate, Settings → Profile, default 190).
The bike collects the riding time per power zone and heart rate zone; the pause menu and summary show it.
Experience: 20 XP per full kilometer and 10 XP per workout minute. Advancing from level n needs 200 + 20·(n−1) XP,
level 100 is the end (116,820 XP in total). A fresh profile starts at level 99 (115,740 XP), so that
all worlds are open and the HUD shows level 99 from the start; an existing profile keeps its state. The
HUD shows `Level n · a/b XP`, on level-up the message appears briefly. Worlds unlock with the level:
City from level 3, Alps from 6, Coast from 9, Desert from 12, Ice from 15, Neon from 18, Board game from 21, Villages from 24;
the Jungle is open from the start. Only unlocked worlds appear in the main menu.
Watt points: Per kilometer there are 10 to 50 watt points by the FTP share of the power (10 + 20 × power/FTP, at most
twice the FTP) plus 1 per meter of elevation. In the garage (main menu, a tab of the settings) you buy frames, wheels, jerseys, helmets,
glasses and shoes. Frames and wheels each have a weight and an aero value (factor on the CdA, 100 % =
standard; together they give bike weight and air resistance), the other items a color, the jerseys additionally
a dot pattern: nine designs, five solid and four patterned (polka dots, fine dots, checks, neon), drawn by
`M_Jersey` from base color, dot color, grid spacing and dot size. The list shows the
values of frames and wheels; purchases are equipped immediately, a new frame also swaps the model on the
rider (see below). A segment jersey won during the ride stays until the
world changes. Above the items are five rows for your own figure (Figure Male/Female, Skin tone 1–10
as measured skin albedo of type I to VI (100.2), Hairstyle Short/Ponytail, Hair colour Black/Brown/Blond/Red, Glasses on/off); every change lands immediately in the profile
(`RiderFigure`, `SkinTone`, `Hairstyle`, `HairColor`, `GlassesOn`) and in the image next to it. The preview on the right shows every change immediately: The camera orbits the bike at knee height (15°/s,
world paused), the menu scrolls with the selection, because not all 31 items fit at once. On the five rows of the
own figure it moves to a medium-close view of head and upper body (arm 2.6 m) and swings ±35° around the front view, so that face
and hair are visible (100.5); the demo clip opens the garage on the first items row (`settings1:5`), and
while `-wlgaragesteps` runs, it stays on the whole bike. In the garage and on the
start card the bike stands in studio light (101.1): It leaves lighting channel 0, so the sun of the world does not
tint it, three rect lights on channel 1 (key light top left, cool fill bottom right, rim from behind)
orbit with the camera, and the exposure is fixed (white point luminance 1.5, without the world's exposure bias), so that evening and
night do not overexpose the rider; the world behind keeps its time of day.
In corners the lateral acceleration (4.5 m/s²) limits the speed: at radius 50 m about 54 km/h, at 100 m
about 76 km/h. Above 60 km/h downhill the rider automatically assumes the descent position (supertuck, CdA 0.75x),
below 58 km/h he sits up again; the HUD then shows `Tuck`.
Male and female rider are separate, rigged figures from `Scripts/make_rider_model.py` (Blender, headless): 1.79 m
(leg length 0.84 m) in three levels of detail with roughly 6,280, 19,360 and 119,580 triangles (`--lod low|mid|high`,
`--body male|female`), which share bones, material slots and UVs and are imported as
`/Game/Rider/rider_male_low|mid|high` and `rider_female_low|mid|high`. The game picks the level by
camera distance: under 12 m high, under 29 m medium, beyond that low, with one meter of hysteresis; bots ride
low, but switch to the medium level near the camera (in under 22 m, out over 26 m, never high), so that
helmet, glasses and face are legible on them too. The female rider is 1.9 cm smaller at equal leg length (high 1.766 instead of 1.785 m); her jersey cut
bridges the chest instead of tracing it, and her shoulder chain (clavicle plus upper arm) is a good 2.5 cm shorter with the
shorter bones of the female base mesh; the arm itself only 2 mm. The concept assumed 4–5 cm (`Docs/konzept-fahrer.md` 3.3); the pair from
the CC0 bundle does not give more, and the saddle heights stay the same for both, because the leg length is
equal. Under the road helmet she wears a ponytail that swings backward in the wind; under the time trial helmet it stays tucked in.
It is one skinned mesh with ten material slots for skin, jersey, shorts, socks, helmet, glasses, shoes,
trim (collar band, cuffs, sock stripes, zipper), hair and the Christmas hat; nine are visible,
because helmet and hat exclude each other. The dark parts — gloves, straps, soles,
helmet lining and the panels of the road helmet — share the shorts slot. Without these contrasting areas the jersey reads
like a T-shirt. The body comes as a CC0 base mesh from Blender Studio (`RawAssets/HumanBaseMeshes/`, the script
downloads it on the first run); everything else the script cuts in: jersey with sleeves, shorts, socks and
fingerless gloves as material zones, plus cuffs, collar, zipper, three back pockets, helmet with
panels and chin strap, sport glasses and cycling shoes. Blender weights the skin to the skeleton, the added parts
inherit the weight of the nearest body point, in the end four influences per vertex remain.
The skeleton has 70 bones (38.3): clavicles, two neck vertebrae, forearm twist, 30 finger bones,
helper bones for saddle, grips and accessories, two ponytail bones and three bones of the Christmas hat
(`acc_hat` and two tip bones); both figures share it along with slots and UVs.
From December 22 to 31 (local time) every rider wears a red Christmas hat with a
white brim and pom-pom instead of either helmet; the glasses stay, on the time trial bike they take the place of the visor, and the
ponytail hangs loose. Two tip bones let the hat flutter slightly in the wind; in the helmet selection of the
garage the equipped helmet stays visible. `-wlxmas=0|1` forces the state regardless of the date.
If `/Game/Rider` is missing, the bike rides without a rider. The pose is set by
`AWLBike::UpdatePose` via `WLPose::Solve` every frame with IK, without an animation blueprint: sit bone (`ik_sit`) on the
saddle, torso at the bike's angle, hands on the grips (palm on `ik_grip`, finger posture per
handlebar type, the grips turn along with the steering), ball of the foot on the pedals next to the crank with the real
cadence. Each bike is fitted to the rider as in a bike fitting (`Scripts/bike_contacts.py`, 38.4): saddle height for
38° knee flexion at the bottom, torso from the time trial bike (32°) and road bike (40°) to the women's bike (65°, upright), stem and
handlebars where the arms reach. The same numbers build the bike models and are used for the posture in
`WLBikeContacts.h`; `Wattlands.Pose.Fit` checks them with the real figure. In the garage the rider sits, crank
at front right. Seat, hands and, since 38.14, also the head (helmet, glasses, face) sit as measured. The female rider has
her own figure and her own render sheet. In the packaged game (`Dist/Mac/Wattlands.app` from
4.11.2026) scenario A with 210 riders needs 12.9 ms of game thread (median of three runs, detail level 2,
1280×720; limit 21.6 ms after 38.1 + 5 %) and the normal ride at detail level 3 runs at 66.6 fps without a
budget warning (both 1280×720, raw logs `Saved/Perf/packaged-city-field-38.15*.out` and `-free-38.15*.out`). In addition, the bike leans
minimally right and left with every pedal stroke — pedaled right it leans right, pedaled left it leans left, more
pronounced in sprint and out-of-the-saddle than at a calm ride, slightly stronger with rising cadence
(`WLPhysics::PedalLeanDeg`). The torso follows the power
(upright at a calm ride, flatter at threshold), a slight swaying pull and a soft blend into
supertuck and out-of-the-saddle take the robotic look from the model. Jersey, helmet, glasses and shoes take the garage colors; the
jersey has a collar, a zipper and three back pockets, the figure chin straps with a buckle and
fingerless gloves. Since 100.6 the road helmet follows an aero road helmet: a closed shell that reaches a good 1 cm further
back (3 cm tail, of which the Kamm cut takes 14 mm) and ends in a flat Kamm tail, plus dark
panels 2 mm above the shell (4 mm on Mid) —
roof field, one channel each next to the nose shield, a long channel that rises backward on each side, and the diffuser
under the tail; a dark inner lining. Real openings were cut by the booleans (EXACT like MANIFOLD) in steps along
the shell grid, hence panels. The preview renders hide the time trial helmet, which previously lay over the
road helmet.
The textures are drawn by `Scripts/make_rider_textures.py` itself (Pillow, no third-party images): a knit weave as
normal map and roughness for the jersey, a print with a chevron over the chest and two stripes at the hem, pores for
the skin and strands for the hair (100.4). They lie seamlessly on the figure's cylindrical UV (U around the body axis, V = 1 − height / 1.8 m) and are imported
to `/Game/Rider/Textures`; `M_Jersey` and `M_RiderSkin` sample them.
Since 38.14 the head carries its own face: a UV1 mask (`T_RiderFace_M`, one texture for all figures) puts
brows and stubble in the red channel (in the iris since 89.2 pupil and iris rim), the lips in the green, sclera in the blue and the iris in the alpha; the
scalp is projected frontally into the left two thirds, the eyes sit in the disc atlas; the ears lie in the
frontal strip and get the projection along (the mask is neutral there), nape and neck fall onto the
neutral texel. `M_RiderSkin` blends the channels via skin color, hair color, skin color × `LipTint` (89.2) and the
sclera and takes the hair color per rider. Since 100.3 the skin is subsurface (own profile
`SSP_RiderSkin`, specular 0.35, half the scatter amount): `setup_materials.py` sets the profile on every run to a quarter of the
factory range (mean free path 0.65 mm) and a less red scatter color (1 / 0.45 / 0.35), otherwise
the red channel bleeds into every contact shadow (red fringe under glasses and helmet rim). `r.SSS.Burley.Quality=0` in
`DefaultEngine.ini` takes the separable filter, because Burley's samples show red noise in the static garage image.
Blender bakes ambient occlusion (24 rays, only against body and eyes, each leg against its own side) and redness at
ears, nose, cheeks, knees, ankles and elbows as vertex color `SkinShade` (R occlusion, G 1 − redness, B hairline
in the hair slot), because UV0 overlaps; all other slots carry white, since the importer materials multiply the
vertex color. `rider_lods_check.py` checks both, the eyes shine wet (roughness 0.08).
The hair carries `M_RiderHair` (100.4): strand normal and shading (`T_RiderHair_N`/`_M`) run along the
height, so the highlight stretches in hair direction; the hair color comes as with `M_Color` via `BaseColorFactor`.
The road helmet sits to target values (rim 20–21 mm above the brow,
neck strap 10 mm below the ear line), the glasses temples end above the ear and run 4 mm in front of the skin over the
straps; `Scripts/rider_lods_check.py` checks the UV1 direction (brow at low V, chin at high V) and the neutral spots.
On climbs from 7 % and 90 % FTP as well as in sprints from 160 % FTP he goes out of the saddle (pelvis forward and up,
swaying in the stroke). *Contact in every posture (128.1):* `WLPose::Riding` builds the whole pose of a hold (seated, working, tucked, out of the
saddle, stopped); off the saddle the torso is not a fixed angle but the one at which the arms just reach this bike's hold (`ReachPitch`), so the
palms stay on every bar. At a stop the shoe is placed on the road and turned back into the bike that leans 7°, the hips stand over the top tube.
On the time trial bike the hands go to the base bar before the rider stands up or below 11 km/h. In the supertuck they hold the tops.
*Time trial position (128.3):* the elbow rests on a pad over the base bar (`PAD_AT` in `Scripts/bike_bars.py`), the extensions end 23 cm past the
bar and the torso rides at 19°; that bends the elbow about 80°. With 8° and 37 cm the arms were nearly straight (39°).
*Little finger and gloves (128.2):* the base mesh spreads the little finger; `finger_joints` puts its bones inside it and `Solve` turns it in beside the
ring finger before it curls. The gloves end at each finger's own plane (`Zones.finger_cuts`) with a hem, the cuff sits 3.6 cm behind the wrist joint.
`Wattlands.Pose.Contact` checks palms, feet, elbows, knees and the sole on every bike and hold with both figures. After a segment best time the jersey color changes (see Segments).
The road bike, like the rest of the world, is built from primitives (frame tubes, disc wheels with spokes, fork,
stem, brake hoods, chain, chainring, cranks). The frame follows the geometry of a Canyon Aeroad CFR in size M
(reach 393, head angle 73.3°, seat angle 73.5°, chainstay 410, wheelbase 990 mm), with flat aero tubes instead of
round tubes, dropped seat stays, a continuous aero seatpost and an integrated cockpit; stack and
bottom bracket drop are adapted to the rider figure (580 instead of 560, 40 instead of 70 mm), so that hands, saddle and
pedal axle stay where the IK expects them. Wheels and cranks turn with speed and cadence; in corners
bike and rider lean into the corner together (up to 14°, depending on radius and speed), the handlebars steer slightly
in. The camera stays level throughout.
Besides the Aeroad there are six more models: steel classic, aluminum racer, time trial bike, BMX, women's bike and
trekking bike. All keep the dimensions of the Aeroad and consist of the same four parts (frame, steered part with
fork and cockpit, two wheels), they are distinguished by tubes, cockpit (classic drop bar, aerobars,
riser, flat bar), rim profile and add-on parts (fenders and rear rack on the trekking bike, step-through on the
women's bike). `WLGear::BikeModel` assigns each frame of the garage its model; if it is missing under `/Game/Bikes`, the
primitive bike remains. The frame carries the color of the equipped frame, a frame change in the garage immediately loads the
new model.
From detail level 3 (Epic) frame, fork, seatpost, wheels and saddle carry drawn textures instead of flat
colors: clear coat with fine orange peel including roughness, a 2×2 twill weave on carbon fork and seatpost, rims with
lettering, turning marks and a lighter flank, tire sidewalls with "WATTLANDS 700x28C" and fine rubber, and a
saddle seam with stitch notches. The tiles are drawn by `Scripts/make_bike_textures.py`; `M_Bike` samples them and
`AWLBike::LoadBikeMeshes` sets texture, tile size and roughness per slot. The levels below keep `M_Color` with
flat colors, so that the frame rate stays up near and far (the LODs of the part share the material, so the texture
also acts on the more distant levels); the Blender build lays out the UVs for all levels
(meters on frame and cockpit, U as one revolution on the wheels, saddle planar), because one material serves all LODs
of a part.
With arrow left/right you change lanes: The distance to the road center follows smoothly and stops 1 m before the
road edge. The bike does not only slide sideways, it also turns into the new direction: The angle comes
from the lateral movement itself — 2 m/s sideways are 11.5° at 35 km/h — and is tracked in 0.15 s, at most
3° per frame; once the new lane is reached, the angle runs back to 0 in a good half second. At the
road edge the limit takes the angle back, so that front and rear wheel stay on the road
(front axle 58 cm ahead of, rear axle 41 cm behind the bottom bracket) and the bike does not point over the edge — there
faster than 3° per frame, at full steering lock up to 3.8°.
Below walking pace no angle is needed: It runs out to 0 down to 0.5 m/s. Bots and the riders of the other side
turn the same way; `-wllane=<m>` sets a lane for screenshots that the bike then moves to (with `-wllaneat` at
a game time).

Three pacer groups ride along: 2.0, 3.0 and 4.0 W/kg, each a pacer with two riders drafting behind. All of them
follow the same road network and the same physics as the player, with their own jersey and their own lane. Each bot
picks frame and wheels from the catalog by its name (`WLGear::BotItem`): the same bot always rides the same bike
(the name counted is the one in the display language; in another language the pick is rolled anew), weight and
drag come from these two parts instead of the player's garage. The racers likewise pick their jersey by name from
the nine designs; the three pacer groups wear blue, red and white in a fixed order (so they stay
distinguishable), the group leader yellow, and the group riders always the jersey of the rider in front. Since
38.11 every bot also gets its own look from the same name (`WLGear::BotLook`): one of four skin tones, helmet,
glasses and shoe colors from the catalog, a body height from 0.94 to 1.05 (bike and rider together via
`LeanPivot`, so the fit stays right) and a torso posture with ±4° spread. The two riders behind a pacer
carry the same group name, so their position goes into the seed — for frame and wheels too. The player
keeps the gear, figure and posture from their profile. The
group riders hold their gap through power (`WLPhysics::PaceFactor`: too far away more watts, too close fewer,
clamped to 70–130 %) so the group stays together. When you catch up to a pacer, the HUD reports name and W/kg once, and you can hang on
behind. The riders collect no best times, power-ups or badges and write neither kilometers nor
experience into the profile; the player's power sources stay untouched as well. The draft
(`WLPhysics::DraftFactor`, up to 30 % less drag directly behind a rider, decreasing with distance and
lateral offset) applies to all bikes, also inside the groups.
Bots steer around riders ahead: anyone 6 m ahead and at most 1.2 m laterally offset in the way is passed with a
1.6 m offset (`WLPhysics::AvoidSide`/`AvoidLane` pick the side with more room). If the room on that side does not
reach to the edge of the road, the other side is taken — but only if at least 1 m of clearance to the obstacle
remains there; otherwise the bot stays in its lane. The lane is held until 2.5 m behind the obstacle, so the bot does not
swing back while passing; if the other lane is occupied too, it brakes behind the obstacle instead of driving through. The player
does not steer around automatically and can still pass through bots — collision resolution on the player's side needs a
reaction from the rider and is therefore deliberately not part of this version. The rider list follows.

**Race** in the main menu first opens a page with the field (you and five bots at 2.7 to 3.9 W/kg), the route
(one lap) and the countdown; "Start race" begins the ride. The pacer groups leave the world for it;
player and bots stand side by side at one-meter spacing on the start line, a countdown (5 s) holds the field in place.
The bots ride 2.7 to 3.9 W/kg and attack every 20–35 s for 8 s at 120 %; on the last 300 m they sprint at
145 %. Whoever finishes the lap first is at the top of the results list (`FWLRace` in `WLRace.h`, rank by time, equal
times in order of arrival). When the player finishes, the race is over; four seconds later the
summary opens with rank, all finishes and the gap of those still riding. The pacer groups do not
come back afterwards, the racers stay on the lap; a new race sets up a fresh field. `-wlrace` starts
it directly, `-wlracedist=km` shortens the lap (screenshots).

**Group ride** in the main menu first shows a page with the leader (yellow jersey, 2.5 W/kg), three riders and
the waiting; "Start group ride" lines them up side by side on the start line. The leader rides in front; if the player is more than 40 m behind, the leader pedals at half power until
the gap has fallen below 15 m (the group stays together). The riders hold their gap with a more widely clamped
variant of the same factor (`WLPhysics::GroupPaceFactor`, 0.5–1.8 instead of 0.7–1.3), so a rider who has fallen back
catches up again. `-wlgroup` starts the group ride directly (screenshots).

Every ride is recorded: one point per second with power, heart rate, cadence, speed, elevation and position, at
the end of the ride (also on a world change) as JSON under `Saved/Rides/<map>-<start>.json`. Next to it the same
ride is created as `.fit` (Garmin FIT activity, `Source/Wattlands/WLFit.h`): timestamp, elevation, speed, power, heart rate,
cadence, plus lap, session and activity with distance and averages — ready for Garmin Connect, Strava or
intervals.icu. The ride is marked as a virtual ride (`sub_sport` 58, Strava shows "Virtual Ride"), a
`device_info` names "Wattlands" as the device, and it carries no position: a ride on a trainer has none, and
an invented course would draw a map on Strava (58.2). The distance comes from the speed, so that a
route change does not distort the distance; likewise elevation jumps from route changes or race lineup
do not count as meters climbed (98.3, only in lap and session, the elevation profile of the points keeps the jump). Without a
cadence sensor the cadence is "no value" (0xFF) in the FIT, not the 80 rpm of the animation. Rides from before 58.2 keep their old `.fit` (ordinary ride with
map); what is uploaded is always the file that lies next to the ride. The same file also lands in `Saved/Export`:
TrainingPeaks or intervals.icu can watch this folder directly, without the app needing access to `Saved/Rides`.
During the ride the game saves the recording every 15 s into the same file with the extension `.part`;
if it crashes, the next start takes over this state as a normal ride including its history row — at most
the last 15 s are missing. The text is only extended by the new section; the file itself is still
written completely — for 90 minutes that costs 1 ms instead of 7 ms (54.8). Ride, `.part`, FIT and export copy are created
as `.tmp` alongside and only moved over the target file when complete (`WLSaveFile.h`, 98.5); leftover
`.tmp` files in `Saved/Rides` are deleted by the next start. Measurement runs with dev flags write
nothing.

Every ride adds a line to `Saved/Rides/history.tsv` (start time, world, duration, distance, average power). The
main menu shows it under **Rides**: totals for the last 7 days, the last 30 days and overall (rides,
distance, time), below that the last eleven rides with date, world, duration, distance and average power. Week and
month are rolling windows, not a calendar week — so there is no special case at the turn of the month. `-wlhistory`
opens the page directly (screenshots).

The Strava upload is switched off in the release: the row in the profile and the upload in "Rides" only appear if the file
`Saved/private_services` exists (`WLSettings::PrivateServices`).

Enter on a ride uploads its FIT file to **Strava** (`Source/Wattlands/WLStrava.h`): the game exchanges
the refresh token stored in the keychain for an access token and sends the file to the
upload API v3; the result appears as a message in the HUD. Login is done once in the game under
**Settings → Profile → Strava** (58.3): each player creates their own API application at strava.com/settings/api
(callback domain `localhost`), enters client ID and secret and presses "Log in". The game
opens the authorization page in the browser, receives Strava's answer on `localhost:8721` (only this login, with a
random `state`, five minutes at most) and stores client ID, secret, refresh token and the athlete's name
under the service `Wattlands-Strava` in the macOS keychain — nowhere in plain text. The row then shows
"connected as …", "Log out" deletes the entries again. A terminal counterpart for the emergency exit exists only in the
private repo. Without a login the upload says where to log in.
Strava processes an upload in the background; the game therefore polls the status (58.1: after 1, 2, 4 and then
every 8 s, for about a minute) and only then reports "is online" with the activity number, "was on Strava already"
(duplicate) or Strava's own error text (e.g. a broken file). Upload and activity number are stored next to the
FIT file in `<ride>.strava`: a second Enter reports "already uploaded" instead of sending the ride again,
a still-open processing it keeps polling, and the row in "Rides" carries "on Strava".
Anyone who deletes the activity on Strava and wants to upload the ride again deletes the `.strava` file next to the FIT.
If Strava rejects the file or no longer knows the upload, the marker is deleted and Enter sends it again.


**Riders nearby** is at the right under the map: the five nearest bots with name, distance in meters (negative =
behind you) and their ridden power in W/kg (3-s average, so live even during attacks and while the leader waits), sorted by distance. The list only appears with the HUD switched on (main switch on).

### 6. Release for macOS

```sh
./Scripts/package_mac.sh
```

Builds the game, cooks the start map and the ten built-in worlds including materials and figures and puts the result into
`Dist`: the package `Dist/Mac` with `Wattlands.app` (the contents are inside the bundle, the workout library as
loose `.zwo` under `Contents/UE/Wattlands/Workouts`), next to it `Wattlands-start.command` (double-click) and
`trainer_bridge.py`, the installer `Dist/wattlands-<version>-mac.dmg` (version from `ProjectVersion` in
`Config/DefaultGame.ini`) and the content packs in `Dist/Content` (since 130.4, below). The DMG is a ULFO image
with the volume `Wattlands`: `Wattlands.app`, a link to `Applications`, `CREDITS.md` and `NOTICES.txt`. It is built
from a staging copy via `cp -cR` (a clone, no second copy on the disk), and every run mounts it and checks app,
link, credits, version and signature (`codesign --verify --deep --strict`) and that the app carries chunk 0
(`pakchunk0-Mac.{pak,ucas,utoc}`, `global.{ucas,utoc}`) and no chunk pak of the content packs. `--dmg-only`
builds and checks the image from an existing `Dist/Mac`, without building or cooking again. Signing is ad hoc;
`CODESIGN_IDENTITY` (Developer ID) and `NOTARY_PROFILE` (notarytool keychain profile) switch on signing with
hardened runtime, notarization and stapling, with `get-task-allow` dropped from the entitlements.
**Start crash (fixed in 1.4):** one to three starts in forty of the packaged app died at once in `FLLMTracker::PopTag`
(1.3 as well): the engine clears its memory tracker on the game thread while AppKit allocates on the main thread.
`Mac/WLStartMac.mm` switches the tracker off before the game thread exists; the log says `WL start: memory tracker off`.
A single good start proves nothing here: start a new package some 100 times and look for new
`~/Library/Logs/DiagnosticReports/Wattlands-*.ips`.
Every package is also the base release of this version (`-createreleaseversion`, data in
`Releases/<version>/Mac`, against which world paks are cooked, `Docs/konzept-welt-download.md`). If
`Releases/<version>` already exists, the script aborts: either bump `ProjectVersion` or use
`./Scripts/package_mac.sh --rebuild-base` (puts the old data aside as `Releases/<version>.old-<time>`;
world paks against the old base then have to be rebuilt). After the cook it checks the staging manifests
(`Scripts/world_package.py check-base`, 69.3; replaces the 1 GB lower bound from 98.1): every map from `MapsToCook`
must be present as `Wattlands/Content/Maps/<Map>.umap` and every folder from `DirectoriesToAlwaysCook` with
at least one file — a cook against leftover release data otherwise packs only the difference, and the app
starts without worlds or shared assets —, the Coast's road network `Scripts/coast_network.json`, which the game reads at
runtime (127.3; 1.4 shipped without it and rode a fallback lap), and no file under `Plugins/Worlds/`, because download worlds do not
belong in the base.

**Content packs** (130.4, `Docs/konzept-inhalt-download.md`): since 1.5 the assets no longer travel inside the
app. The base cook is chunked (`bGenerateChunks=True` in `Config/DefaultGame.ini` plus
`+PackageChunkListFiles=(ChunkId=N,File="Saved/ContentPacks/<Id>.txt")`, written by
`Scripts/content_package.py chunk-mode on` and taken back by `chunk-mode off`; `package_mac.sh` and
`windows.ps1 package` (130.7) switch it on only around their cook, a trap (Mac) or `finally` (Windows) restores
the file on any exit, and `package_world.sh` refuses to start while
`bGenerateChunks=True` is in the ini because a chunked DLC cook would put `pakchunk0` into the plugin's pak
name). Chunk 0 stays in the app and is called Core: `Maps/Menu`, `Materials`, `Bikes`, `Rider`, `Music`, `UI`,
`WorldShots`, `Trainer`, `Ads`, `PolyHaven/Textures/asphalt_02` and `asphalt_track` (referenced by `M_Road`,
the Menu floor) and the engine content — everything the Menu map loads before a pack is mounted (`AWLBike`
spawns on the Menu map and loads rider, bike and music by text path in `BeginPlay`; `AWLBike::LoadRiderLod`
remembers a failed load for the session (`bTried`), and bike and music would fall back for good, so those
folders must not be packs). Every other package goes to
one of 14 packs, chunk id = position in `PACKS` in `Scripts/content_package.py` (do not reorder, only append):
`Nature` (PolyHaven without the two asphalt folders, Palms, Pine_Imposter_Pack, German_Forest, Fab), `Roads`
(SM_Roads_05, SM_Concrete_07, AmbientCG), `Props` (People, Vehicles, Quaternius, Sketchfab), `Audio` (Ambience)
and one per built-in world: City, Coast, Desert, Ice, Jungle, Station (Space, SpaceKit), Villages (Villages,
Sella houses); Alps, Neon and Stelvio are the map only. An asset in no list stays in Core; an asset a world
uses in a shared folder (moon rocks in PolyHaven, for example) stays in the shared pack.
Since 130.6 only the base installation is required: the four shared packs plus City and Jungle. The other
eight world packs are marked `"optional": true` in `PACKS` in `Scripts/content_package.py` and in the index
and `pack.json`; the gate skips them until they are installed, and the world page downloads them on demand
(`WLWorlds::NeedsPackDownload` in `WLWorlds.h`: packaged Mac and Windows builds only (Windows since 130.7),
`bOptionalPack && !bPackMounted`; editor builds carry all ten worlds and never report it). `AWLHud::OpenWorld` (also F1–F9) refuses an
optional world without its pack with "{0}: im Weltmenü laden".
`package_mac.sh` runs `content_package.py lists` before the cook (scans the loose `Content/` tree, checks that
no package is listed twice and that every `MapsToCook` map except `Menu` is in a pack), copies each non-zero
chunk pak set with `content_package.py dist <version> <staging> Dist/Content` to
`Dist/Content/<Id>/<version>/pakchunk<N>-Mac.{pak,ucas,utoc}` plus a `pack.json` and writes `index.json`
(130.7: `windows.ps1 package` does the same on Windows — `dist` reads the platform token `Windows` from the
staging tree's `pakchunk0-<Platform>.pak` and writes `Dist\Content\windows\`, which is uploaded as
`content/windows/` on `https://wattlands.fun`; cooked pak sets differ per platform, so the two sets never share
a folder; only chunk 0 stays in `Dist\Windows` and the installer)
(`{"packs": [...]}`, one entry per pack in pack order with the newest version, `id`, `version`, `baseRelease`,
`optional` (only on the eight optional world packs, 130.6) and `files` with `name`, `size`, `sha256`), then
deletes `pakchunk1..N` from `Dist/Mac/Wattlands.app` so the app boots to the loading screen without any pack.
The version is a counter: `dist` bumps it only when a file's bytes change and otherwise reuses the folder
(and refuses a newest version whose files are missing; when only the metadata changed, e.g. the optional
flag, it rewrites `pack.json` in place); a pack version never changes its content. Published packs are
uploaded from `Dist/Content/` as `content/` on
`https://wattlands.fun` (pak sets first, `index.json` last, keep older versions for clients with an old cached
index), just like `Dist/Worlds/` goes to `worlds/`. The 1.5 base measures (MiB as `du -h` or the gate log prints
them, MB in brackets decimal): app 759 MiB [~800 MB], chunk 0 `pakchunk0-Mac.ucas` 226 MiB, DMG 350 MiB [367 MB]
(1.4: 2.15 GiB / 2.31 GB), `Dist/Content` 14 packs 1908 MiB [2001 MB], per pack in MB decimal: Nature 1432,
Props 124, Coast 90, Desert 74, Audio 66, Villages 53, Stelvio 31, Jungle 26, City 24, Ice 23, Alps 20,
Roads 18, Station 16, Neon 6. Of that the base installation (required: Nature, Roads, Props, Audio, City,
Jungle) is 1690 MB [1611 MiB] and the optional world packs 311 MB [296 MiB] (130.6). The
runtime `AssetRegistry.bin` of chunk 0 lists the packages of all chunks, so the packs need no registry merge.
**Content gate in the game** (`UWLContentStore`, `WLContentStore.h/.cpp`; `AWLHud::TickContentGate`): the app
starts on `Menu` (chunk 0); at GameInstance start the store reads the cached index
`Saved/Content/index-<ProjectVersion>.json`, mounts the newest installed version of each installed pack
(`Saved/Content/<Id>/<version>/`, `FCoreDelegates::MountPak`) and prunes older ones after an update. The gate
runs only in a packaged Mac or Windows build with `[Wattlands.Content] bContentPacks=True` in
`Config/DefaultGame.ini` (130.4; Windows since 130.7: `GateEnabled()` is `PLATFORM_MAC || PLATFORM_WINDOWS`,
only an explicit `-wlcontentgate` forces the gate in the editor); `-wlcontentgate`
and `-wlnocontentgate` override it for tests (in the editor only with the flag and `-UsePaks`). While it is
active the HUD draws its loading panel over the Menu map and swallows input: it fetches
`https://wattlands.fun/content/index.json` on the Mac and `https://wattlands.fun/content/windows/index.json` on
Windows (`WLContentStore::ContentPath()`, 130.7; the pack files lie under the same folder), falls back to the
cached index when the fetch fails, compares versions (a pack is installed when its newest `pack.json` has the
offered version or a newer one), and downloads missing or newer packs one after another in index order into
`Saved/Content/<Id>/<version>/` (`*.tmp`, size and `sha256` per file, `pack.json` last, then mount) with
"x / y MB" on the panel. A failed pack does not block the others; Enter retries (and refetches the index when it
came from the cache), Esc/M quits from the error screen. A start with complete packs and a cached index skips
the gate at once and works offline; a newer index that arrives in that background fetch is cached, and the next
start runs the gate and downloads only the changed packs (a pack replaced while it is mounted runs the new
version from the start after that, and its old version is pruned then). Log: `WL content: …`. A new asset that
the Menu map loads before the gate
must stay in Core (unlisted) or be added to `DirectoriesToAlwaysCook` without a pack; changing a pack's bytes
needs a new version, which `dist` gives it. The clean-profile run (130.5) is in `Saved/PacksProof/`.
Since 130.6 the gate (`TickContentGate`) and `MissingBytes` take only packs with
`WLContentStore::AutoDownload(Offer, Installed)`: required packs always, optional ones only when installed
(then a newer offer is an update in the gate). An optional world without its pack is downloaded in the world
page: the row shows the pack size or "nicht erreichbar", the stage pill says "Enter: laden" / "Lädt … x %"
/ "Enter: erneut laden" / "nicht erreichbar", Enter runs `UWLContentStore::Download(<Map>)`; the store mounts
the finished pack at once so the world loads in the same session. Proof: `Saved/PacksProof/` (130.6 files).

**Size of the base** (69.8): a GitHub release file may have at most 2 GiB; since 1.5 the DMG holds only the app
(350 MiB), the 2 GB of assets are content packs on the website, so the limit only concerns the app and a GitHub
release can carry it. `Scripts/share_textures.py` (a stage of
`build_all.sh` after the last import, run it by hand after a single import) points the material instances of
`/Game/Fab`, `/Game/PolyHaven` and `/Game/Palms` at one copy of every texture that several models bring along, compared by source
pixels and settings, and keeps Fab models at 2K. The copies stay in `Content/`, but nothing references them, so they are not
cooked. The engine plugin `NNEDenoiser` (103 MB, only for the path tracer) is off in `Wattlands.uproject`. Since 120.2 the Alps use about 17 houses, small props and the backdrop
of `/Game/Sella/Houses`; since 130.4 they are in the `Villages` pack, not in the app. What is large in a
chunk or pack shows `UnrealPak -ListContainer=<…>/pakchunk<N>-Mac.utoc -csv=<file>` (in `Releases/<ver>/Mac/` or
`Dist/Content/<Id>/<version>/`).

**Packing a download world** (69.3, `Docs/konzept-welt-download.md`):

```sh
./Scripts/package_world.sh <Id> [<Release>]   # Release: base from Releases/<Release>, otherwise ProjectVersion
./Scripts/package_world.sh --cook-only <Id>   # only re-cook an existing map in the plugin
./Scripts/package_world.sh --replace <Id>     # overwrite this version in Dist/Worlds (nobody has it yet)
```

A world with a plugin under `Plugins/Worlds/<Id>/` is a download world, the others are part of the base. The Sella Ronda
is the first one (69.6); its descriptor, `world.json` and config are in git, its content is not, like all of `Content/`.
If it is missing, the script creates it from `Scripts/templates/world_plugin/` (enter display name, accent and unlock level
afterwards in `world.json`, bump `version` on every rebuild). Then it registers the plugin for the run in
`Wattlands.uproject` and sets `ExplicitlyLoaded` to `false` (`world_package.py cook-mode on`, targeted
text replacement; a trap reverts both even after an error or Ctrl-C/`SIGTERM`/`SIGHUP`), builds the map with `build_maps.py` (builder
named after the Id; `map_path()` puts it into the plugin as `/<Id>/Maps/<Id>` as soon as `Plugins/Worlds/<Id>/<Id>.uplugin`
exists; log `Saved/Logs/package_world-<Id>-map.log`), cooks it as DLC against `Releases/<Release>/Mac`
(`-DLCName=<Id> -BasedOnReleaseVersion=<Release>`, staging in `Plugins/Worlds/<Id>/Saved/StagedBuilds`) and
puts the pak set `<Id>Wattlands-Mac.{pak,ucas,utoc}` into `Dist/Worlds/<Id>/<version>/`. Alongside,
`world_package.py dist` writes the `world.json`: the plugin's manifest, `baseRelease` = the base of the cook, plus
`files` with `name`, `size` and `sha256` per file; if this version is already in `Dist/Worlds`,
it aborts before the cook (bump `version`; `--replace` only helps against the same base). Prerequisites: `Content/`, a current editor build (`check.sh --fast`) and
`Releases/<Release>/Mac/AssetRegistry.bin` from `package_mac.sh` (`WL_RELEASES=<folder>` reads it from
`<folder>/<Release>/Mac`). What the world refers to and the base does not
have (`/Game/Sella`, for instance) goes into the world's own pak (`-DLCIncludeEngineContent`, 69.6). A full run of `build_maps.py`
(`build_all.sh`) builds the maps of the download worlds too. An Id like a built-in world is only good for testing, the game
ignores the download; reserved mount points (`Game`, `Engine` …) are rejected by the script. The world image
(`/<Id>/WorldShot`) comes from `worldshots.sh` and `import_worldshots.py`, like the others.

**Versions of worlds and base** (69.6). Two numbers, independent of each other: `version` in the world's `world.json`
and `ProjectVersion` of the game, which the cook writes into the world as `baseRelease`.

| What changes | What to do | What the player sees |
|---|---|---|
| only the world | bump `version`, `package_world.sh <Id>` | "download update", only the world is loaded again |
| the base | bump `ProjectVersion`, `package_mac.sh`, bump `version` of every download world and pack it against the new base | the old pak is not mounted ("Update needed") until the new one is loaded |
| nothing on the player's side | keep the older versions in the website's `worlds/` folder | the game takes the newest version for its own base |

The match with the base is exact: a world pak shares materials and models with the base, so even a small new base needs
new world paks. A version that has been handed out never changes its content; installed games only compare the number.
Online the road counts, not the version: if road edges differ from the server's, the game shows "Road differs from the
server's: update world or game".

**Download worlds in the game** (69.4, `UWLWorldStore` in `WLWorldStore.h`): the game asks the website,
`https://wattlands.fun/worlds/index.json` and `…/worlds/<Id>/<version>/<file>`, plain files without account.
`-wlworldsource=<url>` names another source with the same layout as `Dist/Worlds`. Only TLS
or loopback is accepted, because the index carries the `sha256` against which every file is checked. The index is fetched when
the world page opens, never at game start; without an answer the page shows "More worlds: not reachable".
For each world the store
takes the newest version whose `baseRelease` equals the running game's `ProjectVersion`; if there are only others,
the state is `NeedsUpdate` (69.5 shows "Update needed"). The download writes each file to
`Saved/Worlds/<Id>/<version>/<file>.tmp` (on the HTTP thread directly into file and hash), checks size and
`sha256` and only then renames; `world.json` comes last, so a half set is never installed, an
error deletes the version folder. Then the store mounts the pak set (`FCoreDelegates::MountPak`, order
0 below the base; the pak keeps its cooked mount point `../../../`, the IoStore container comes along) and
registers `/<Id>/` to `Plugins/Worlds/<Id>/Content/` — the base does not know the plugin. It deletes older versions
of the same world, unless the world is currently loaded. At startup it mounts all installed worlds of the
running base. The world list (`WLWorldList()`) contains only mounted worlds and is rebuilt only between two
levels (`FWorldDelegates::OnPreWorldInitialization`), because HUD and photo cache hold indices into it.
An editor build has the pak file system only with `-UsePaks`; without it an installed world stays unmounted
(`WL store: … not mounted`), and even with it the editor does not load a cooked map. Instead an editor build mounts
the loose files of every `Plugins/Worlds/<Id>/` with a built map at module start (`Wattlands.cpp`, 69.6) and lists them like
installed ones, so `/Sella/Maps/Sella` opens in the editor, in `-game` runs and in scripts; the cook does not see them.
In the package the store also opens the shader library of the pak, which the engine does only for enabled plugins. Removing unmounts and deletes `Saved/Worlds/<Id>`, not while the world is loaded. Log:
`WL store: …`; `-wlworldtest=<Id>` checks the path once (index, download, mounting, removing) and quits the
game.

The world page (69.5) shows the index's offers below stage and strips: one row per world with size and
"Enter: download", for a newer version "Enter: download update", for a foreign `baseRelease` "Update needed · base …"
(locked), during the download "Downloading … N %" with a progress bar in the row field and after an error
"failed · Enter: try again". A world installed in the same session appears as
"installed · Enter: load" and loads immediately; the world list follows only with the level change. Del (on the
Mac keyboard Backspace) removes an installed download world – on the stage or in a row that the
index lists as installed (also "not mounted") –, unless it is currently loaded; it disappears from the
stage and immediately shows up again as an offer, as long as the index is loaded; the world list follows with the next
level. The store fetches the
index when the page is opened, and again after a failed try.

Protocol version 8 (86.4: steering angle relative to the road in `State` and `Snapshot`; 7 since 98.6: seat key instead of
account token in `Hello`, cookie in `State` and `Ping`, see the private planning) locks out older clients — version
1.0.2 speaks version 4, 1.1 version 6, 1.2 version 7, the version after 1.2 version 8.
From version 8 on `POST /seat` reports
the relay's protocol version; if it differs or is missing (relay 7), the game shows "Server is older than the
game" or "Game is older than the server" and asks again only after 30 s (86.5), a relay before 98.6 (without `/seat`) likewise shows the first. Game and server are switched over together.
The app is built in the *Development* configuration: dev flags like `-wlshot=` and `-wldetail=` therefore also apply in the package.
To start, a double-click on `Wattlands.app` after dragging it to `Applications` is enough; anyone who wants the bridge
takes `Wattlands-start.command` from `Dist/Mac`. The DMG contains app, link to `Applications`, `CREDITS.md`
and `NOTICES.txt`, but no start script and no bridge. Without the start script the game starts without `-wlble`;
so choose the trainer under Devices, then it connects itself via Bluetooth. The app is ad hoc
signed and not notarized by Apple: anyone who downloads the DMG gets "… cannot be opened because the developer
cannot be verified" on the first double-click. Then System Settings → "Privacy & Security" → "Open Anyway" → "Open"
(right-click → "Open" no longer works since macOS 15; or once
`xattr -dr com.apple.quarantine Wattlands.app`).
The version is shown in Finder under "Get Info"; the bundle ID has been `de.wattlands.Wattlands` since 77.1
(`BundleIdentifier` and `CodeSigningPrefix` in `Config/DefaultEngine.ini`, before that the default value
`com.YourCompany.Wattlands`). A new ID changes the container — the profile of an older package stays in the old one.

The start script in `Dist/Mac` (not in the DMG) takes the first Python that can import `bleak`
(system `python3`, otherwise the repo's `Scripts/.venv/bin/python`), starts the bridge with it and then the game;
if it finds none, it starts the game with `-wlble`, which connects the trainer itself via Bluetooth.
The package runs in Apple's sandbox; profile, rides and logs therefore live in the container
`~/Library/Containers/de.wattlands.Wattlands/Data/Library/`: profile and rides under
`Application Support/Epic/Wattlands/Saved`, logs under `Logs/Wattlands`. The editor in the repo
writes to `<Repo>/Saved` instead — they are two separate profiles.
Bluetooth reaches the package only with the entitlement `com.apple.security.device.bluetooth` and a
usage text in the `Info.plist`; `Scripts/package_mac.sh` sets both when signing
(`Config/Mac/Wattlands.entitlements`). If it is missing, the log says `WL BLE state Bluetooth nicht verfügbar`
and the game finds no trainer.

Every start puts the previous log file aside as `Wattlands-backup-<date>.log`. `Config/DefaultEngine.ini`
(`[LogFiles]`) keeps at most 20 backups and deletes those older than 7 days at startup. The editor writes
its logs to `~/Library/Logs/Unreal Engine/WattlandsEditor/`. On a crash macOS writes
`~/Library/Logs/DiagnosticReports/Wattlands-<date>.ips`; an error report should include this file and
`Wattlands.log`. A half-ridden ride is recovered by the game at the next start
(9.5: crash state every 15 s).

Assets loaded by path (materials, figures) and the worlds are listed in `Config/DefaultGame.ini`, otherwise the
cooker cooks only the default map or leaves out files that no asset references directly.

**Windows.** `Scripts/windows.ps1 check` (build without warnings, selftests, automation tests) and
`Scripts/windows.ps1 package` (game, chunked cook as in `package_mac.sh`, staging, content packs to
`Dist\Content\windows` for `https://wattlands.fun/content/windows/`, `Dist/Windows` with chunk 0 only and
the installer `Dist/wattlands-<version>-win64-setup.exe`, `Scripts/windows_installer.iss`, Inno Setup) are the counterpart to `check.sh` and `package_mac.sh` (content packs on
Windows since 130.7; `make release` runs the whole package in one command). The
instructions with archive, engine and Visual Studio prerequisites, content layout and the limits (native
Bluetooth not yet tried with a real device, `trainer_bridge.py` as fallback) are in `Docs/aufbau-windows.md`; the
first package was built with them on 29.12.2026, published as an installer on 30.12.2026 after a short test by the user.

## Troubleshooting

### Trainer

The HUD at the top left shows the active source: "Trainer" as soon as data arrives, otherwise "Keyboard". On a change
of the power source the game log names it too (`WL Leistungsquelle: UDP-Brücke` or
`Bluetooth (Gerätewahl)`); the log paths are under "Mac package without editor".

| Symptom | Cause | Remedy |
|---|---|---|
| HUD shows "Keyboard" although you are pedaling | No data arrives: bridge not running, trainer asleep or tied to another app; after 3 s without trainer data the keyboard takes over | Start the bridge and wait for "Verbunden. Daten gehen an das Spiel."; pedal the trainer briefly and log out in other training apps or the manufacturer's app; under Devices leave the power on "Automatic" or "Off" (a chosen power device switches to Bluetooth), with `-wlble` search there instead |
| Bridge: "Kein FTMS-Trainer gefunden" after 20 s | Trainer was asleep, was connected to another app, or `--name` did not match | pedal briefly, disconnect the other app, search once without `--name` |
| Bridge aborts with a Bluetooth error | macOS denied the Terminal Bluetooth access | System Settings → Privacy & Security → Bluetooth → allow Terminal, then restart the bridge |
| Bridge: `ModuleNotFoundError: No module named 'bleak'` | A Python without `bleak` is running | use `Scripts/.venv/bin/python Scripts/trainer_bridge.py` (setup see above) |
| Bridge: "Verbindung verloren." | The trainer fell asleep or is out of range; the bridge exits | Wake the trainer, restart the bridge; or let the game search itself with `-wlble` |
| Watts and cadence arrive, the resistance does not change | A pure power meter has no control point; some trainers evaluate only the gradient; in ERG the trainer holds the target watts instead of the gradient | in the workout switch to SIM with E; check gear (Page Up/Down) and trainer difficulty; only one app may hold the trainer |
| Bridge: "Trainer lehnt Befehl 0x.. ab" | The firmware does not know this FTMS command | try ERG in the workout; if it stays that way, the trainer cannot be controlled |
| "Address already in use" at bridge start | A bridge is already running on port 47811 | only one bridge at a time: not `trainer_bridge.py` and `ant_bridge.py` in parallel, and with `-wlble` none at all |

### Start, build and frame rate

| Symptom | Cause | Remedy |
|---|---|---|
| The game does not start, the log mentions Metal | The Metal Toolchain is missing | `xcodebuild -downloadComponent MetalToolchain` |
| `Build.sh` aborts or `libUnrealEditor-Wattlands-0001.dylib` appears | The editor is running and holds the module | Close the editor and rebuild |
| The first start takes several minutes | Shaders are being compiled | Wait once; after that the shader cache is used |
| Log: "WL Budget verfehlt" (only in measurement runs with `-wlshot`) | The detail level is too high for the scene | In the pause menu (M) under Graphics, go one level lower; target values and measurements are in section 3 |
| Profile, rides or logs are missing from the expected place in the package | The package runs in the sandbox | Look in the container `~/Library/Containers/de.wattlands.Wattlands/Data/Library/` |

## Building content (headless)

> Overview of every script, in pipeline order: [`Scripts/README.md`](../Scripts/README.md).

Models and maps are produced by script, not by hand in the editor:

```sh
./Scripts/build_all.sh                # everything
./Scripts/build_all.sh shots          # plus one screenshot per route
WL_MAPS=City ./Scripts/build_all.sh   # rebuild only the city (comma list possible)
```

An editor step counts as done only when its log of this run (`Saved/Build/<step>.log`) holds the closing marker and
no `LogPython: Error`; otherwise the build stops there and names the log. Only the mini maps and the optional
screenshots do not stop it: the build goes on, lists them and exits with 1. A complete run ends with
`WL build_all: everything built` (106.26; `build_all.sh --selftest` checks the rules on fake editors).

### Props on the terrain: Runtime Virtual Textures (94.3)

Two Runtime Virtual Textures record what the ground shows: `/Game/Materials/RVT_Ground` (base color) and
`RVT_Height` (world height), created in `setup_materials.py`. `M_Ground`, `M_Road`, `M_Trail*`,
`M_Shoulder_*` and `M_Stone_Slabs`(`_Coast`) write into them; masonry and wooden planks stay out, otherwise their top edge
would be in the texture instead of the ground below. When a map is built, every landscape gets two
`RuntimeVirtualTextureVolume` actors above the landscape bounds (`build_maps.py`, `ground_rvt()`).

The props grow into the page: `M_Gltf` (all imported models, trees, houses), `M_Foliage`
(grass, leaves, shrubs) and the three materials for masonry and planks read both textures and
blend their base color, in the lower band, into the ground the piece stands on: `RVTBlendCm` = 25 cm,
`RVTBlendStrength` = 0.6; from `RVTFadeM` = 250 m the blend fades out (the pages are no longer
resident there). The mask is the height difference between a pixel and the terrain beneath it, so it works
per instance of an instanced mesh without knowing the object bounds. `RVTBlendStrength` = 0 switches the
blend off; for maps without a landscape (station) C++ sets `MPC_RVT.Blend` to 0, otherwise the deck at
Z ≈ 0 would sit in the band and the rocks would be blended against the texture's black fallback color.

What the texture does **not** do: a flat transition from road to shoulder — both lie at the
same height there, and the mask measures only height. The base color is blended, not the normal.

Rule for the page graph: nothing may depend on the camera — the pages are rendered from a synthetic
camera per page, so a camera distance would give each page a different color and leave seams.
The distance effect of `M_Ground` (`FarStartM`) therefore stays out; in the main pass it runs unchanged.
`RVT_Ground` follows season and weather (`continuous_update`), `RVT_Height` is captured once.
Cost in the Alps (1600×900, detail level 4, `-wlperf=5`, median of eight samples): 38.6 instead of 37.9 fps,
GPU 25.0 instead of 25.7 ms — within the noise.

### Megascans via Fab (94.2)

The road decals (patches, cracks, oil stains, graffiti, leaves, snow) come from Fab, are currently free
there and fall under the **Fab Standard License**: use and shipping in the game is allowed, redistribution
of the raw files is not. They cannot be downloaded like the CC0 packs — the route is manual work:

1. On <https://www.fab.com/category/decal> pick a decal (the categories "Concrete Damage", "Asphalt
   Damage", "Graffiti", "Road Lines", "Manhole Covers", "Stains", "Snow" fit the worlds).
2. Choose **resolution 2K**, file type **PNG** (TGA works too). 4K only pays off for one or two decals that are
   large on screen — 20 decals in 4K would otherwise cost over a GB of video memory.
3. Download. Fab delivers a ZIP with one image file per channel:
   `…_BaseColor.png` (or `…_Albedo.png`), `…_Normal.png`, `…_Roughness.png`, usually `…_Opacity.png`.
   `_AO`, `_Displacement`, `_Metalness`, `_Cavity` are ignored.
   Today's Fab download (glTF format, file name `…_2k_ue_mid.zip`, 94.4) packs the channels differently:
   `T_<id>_2K_B-O.png` (base color, opacity in the alpha channel), `T_<id>_2K_N.png` (normal, OpenGL like any
   glTF) and `T_<id>_2K_ORM.png`, from whose green channel the script writes `<Name>_Roughness.png`. The glTF,
   `.bin` and `.json` next to them stay unused.
4. Put the ZIP **unchanged** into `RawAssets/Fab/` — or unpack it there; both work. The name of the ZIP
   or folder is the asset id in the game, so keep it descriptive (`AsphaltDamage01`). A ZIP is unpacked only
   once; to replace it with a newer version, first delete the folder of the same name.
5. `./Scripts/build_all.sh` calls `Scripts/prepare_fab_assets.py` on its own; it can also be run alone
   (`python3 Scripts/prepare_fab_assets.py`). It unpacks the ZIPs into their own folders, assigns the channels by
   file name and writes `RawAssets/Fab/fab.json`. If an opacity is missing, it takes the alpha channel of the
   base color; if both are missing, it reports the decal as skipped. **Only base color and
   opacity are required**; normal and roughness may be missing. If an already unpacked folder with a subfolder per
   resolution is present (`Foo/2K/…`), it searches one level deeper. At the end it prints
   `WL fab: N decal(s) in …`.
6. Continue in the same run (or only the worlds: `WL_MAPS=City ./Scripts/build_all.sh`). `import_assets.py`
   puts the textures into `/Game/Fab/Decals/<Id>`, `setup_materials.py` builds `M_Decal` and one
   instance `MI_Decal_<Id>` per download.
   Normals are treated like the Poly Haven scans as OpenGL (Y+) and flipped on import; if a
   decal shows inverted relief after the first download, it is a DirectX normal — then switch off
   `flip_green_channel` for `_Normal` files in `fix_textures`.
7. In the game, `AWLRoad::AddDecals` places a random one of the available decals on the roadway every 35 m
   (log `WL road decals: N placed`), in all road worlds except the station. Since 113.1 every patch lies wholly
   between the white edge lines (`WLDecalRoomCm` takes its size, its turn and the bend of the road into account),
   none on the verge, the kerb or a house wall; so pick road damage, no graffiti. Without downloads
   nothing happens, the worlds stay as they are; a decal that disappears from the folder loses
   its instance on the next material run.

**Alpine meadow from Megascans plants (94.5).** The plant ZIPs (Fab, glTF format, `…_ue_mid.zip`) live in
`RawAssets/FabPlants/`, not in `RawAssets/Fab/` — there the decal script would take every plant for a decal.
`prepare_fab_assets.py` unpacks them with their subfolders into `<name without _ue_mid>/`; a ZIP without
`standard/*_nonUE.gltf` is not a Megascans plant and is skipped (`WL fab plants: …`).
`import_assets.py` imports the glTF without Unreal's own material default (masked, base color with alpha)
into `/Game/Fab/Plants/<Name>`, `setup_materials.py` attaches the materials to `M_Foliage` with
`MaskFromAlpha` and enables Nanite. `build_maps.py` uses `fab_plant()` in Alps, Stelvio and Sella to pick
selected variants (the packs mix tufts with a few thousand triangles and bushes with 800,000):
tall tufts of tundra, meadow and cocksfoot grass in the grass layer, cocksfoot grass and toad rush, creeping willow and
spindle, field poppy. The spacings along the road stay, and so does the instance count; but the grass and
herb layers move into a 6 m or 8 m strip along the road instead of 20 m or 15 m — with one tuft per
16 m² the edge read as bare lawn, the old grass just like the new. Low grass (tundra and
wild grass under 0.5 m) rendered but had the hue of the grass photo on the ground and was indistinguishable
in the image; hence only the tall tufts. Grass layer and meadow each fall back to Poly Haven on their own
if one of their plants is missing. The plant materials do not blend into the ground
(`RVTBlendStrength` 0), and their base color keeps the alpha coverage across the mip levels, otherwise the
narrow blades vanish a few meters in front of the camera.
Measurement (1600×900, detail level 4, summer, `-wlperf=5`, mean of four samples after start), before → after:
Alps 40.1 → 38.8 fps, Stelvio 28.5 → 30.3 fps, Sella 48.0 → 45.8 fps. One tuft per 0.35 m instead of 0.8 m
cost 5.5 % in the Alps and still read as thin; a dense meadow needs grass that is only
scattered around the camera.
The packs used are "Tundra Grass", "Rough Meadow Grass", "Cocksfoot Grass", "Toad Rush", "Downy Willow",
"European Spindle" and "Field Poppy"; "Wild Grass" is in the folder too, is imported, but not scattered.

**Fab kit with .uasset (94.9/5b).** The German Forest trees of the "European Forest Environment" (Fab, CC BY)
exist only in UE format: Fab does not deliver them as a ZIP on the website but via the Epic Games Launcher,
and that needs a project too. On this machine the package cache lives at the custom location
`/Users/Shared/UnrealEngine/Launcher/VaultCache/<Name>V…/data/Content/<Folder>`; the folders were moved
into `Content/` with `mv` (same disk, takes no space). **The folder name must stay that of the package**
(`Content/German_Forest` → `/Game/German_Forest`): the kit's materials look for their textures
under this path, under `/Game/Fab/German_Forest` nothing is found. The meshes themselves come with
**empty material slots** — `setup_materials.py` (`setup_fab_trees`) assigns the matching kit material per slot name (Trunk, Leaves, Grass,
Rocks, Road) and enables Nanite with `PRESERVE_AREA` for the tree meshes, as with
the Poly Haven trees. That setting grows what is left of a simplified tree, and on `pine_tree_01` it grew the bark into
slabs metres wide, which stood on the far slopes of the Stelvio like pyramid rocks; `EDGE_LIMIT` (107.4) therefore keeps
the edges of the pine under 16 pixels (`max_edge_length_factor`). In the Alps, `build_maps.py` scatters six tree variants via `fab_forest()`, one per 9 m
of road and 8–80 m beside it (`WL missing: …` and unchanged Alps if the package is missing).
The pine billboards from the same purchase ("Pine Tree Pack (Imposter)", `Content/Pine_Imposter_Pack`) are
**not** scattered: the 6.3 m cards align to the road instead of the camera, and seen from the side
they render as a black sliver (A/B run without them). In the villages the same kit stands at a wider spacing
(`fab_forest(14, (10, 200))`). Measured with `-wlperf=2` at km 1.0 of the Alps, median of six samples: GPU time
25.4 ms without and 25.9 ms with the 7,850 trees; the frame rates of both runs (34.5 vs. 37.8 fps) scatter
more than the difference, so the trees cost nothing measurable.

**Fab palms and loose scans (94.9/5b).** Two palms from Fab ("Realistic Palm Model", "Livistona Chinensis",
both CC BY) come as FBX with loose atlases; `make_palm_models.py` builds the materials in the converter
(trunk opaque, fronds masked and two-sided), scales both to the 2.1 m of the CC0 palms and writes them as
GLB to `RawAssets/Models/Palms` — the coast layer in `build_maps.py` collects everything from `/Game/Palms`, so the
Fab palms come along without a line of their own. The FBX import already brings a 0.01 scale, the factor
**multiplies** it; replacing it made the cluster palm 210 m tall.
`make_fab_models.py` does the same for the loose scans (Pyrenees rocks, high-poly tree) to
`RawAssets/Models/Fab`; it shrinks the 8K maps to 4K when packing, because otherwise the rock
arrives as a 151 MB GLB. Both converters need Blender; if the sources are missing, they skip the step with
`WL …: no Fab palm`/`WL fab: … missing`, and `import_assets.py` imports the GLBs to `/Game/Palms` and
`/Game/Fab/Models`. Palms and the Fab trees get Nanite in `setup_materials.py`.

**Smart trainer in the devices menu (94.10).** `make_trainer_model.py` builds in Blender a
Kickr Core replica from primitives (base with feet, housing, clamp, axle bolts at 34 cm, flywheel
on the non-drive side, cassette) to `RawAssets/Models/Trainer/smart_trainer.glb`; `import_assets.py`
puts it into `/Game/Trainer/smart_trainer`.
While the devices page is open ("Step 1 · Devices", `EMenu::Pairing`) and the camera shows the bike in the studio
(start map or a menu on a map without a road, not the photo camera), `AWLBike::ShowTrainer`
attaches the trainer to the rear axle and hides everything attached to the rear wheel (tire, hub, spokes); it
keeps the materials of its GLB and is therefore a mesh of its own instead of an entry in `Parts`, which all
take on the frame color. Every ride, the "Garage" tab of the settings and the photo camera
keep showing the rear wheel. On the start map (`Menu`) the page ends at x = 900; to the right of it, the garage camera
orbits the bike — the trainer *is* the product video; an earlier pre-rendered loop was dropped.
`-wltrainer` forces the trainer everywhere (screenshots on other maps).

Individual steps in `Scripts/`: `fetch_assets.py` → `make_ads.py` → `make_placards.py` → `make_race_boards.py` → `make_neon_signs.py` → `make_city_buildings.py` → `make_shop_signs.py` → `make_rider_textures.py` → `make_bike_textures.py` →
`make_sketchfab_models.py` (87.8, only if `RawAssets/Sketchfab/` contains the Sketchfab package downloaded by hand) →
`make_sketchfab_cars.py` (87.9, only the car zips downloaded there by hand) →
`people_mocap.py` → `make_people_models.py` → `make_sketchfab_people.py` (87.10, only the people downloaded there by hand) →
`make_rocketbox_people.py` (110.1) →
`import_assets.py` → `setup_materials.py` → `build_maps.py` → `worldshots.sh` → `import_worldshots.py`.
The photos of the worlds in the route menu (55.1) need the finished maps: `Scripts/worldshots.sh` takes, per world,
a 4K image without rider and without HUD (`-wlpostcard`, `RawAssets/WorldShots/<World>.png`); location, view and extra
flags (route, hour, weather, season: `EXTRA`) per world are in the tables at the top of the script; `import_worldshots.py` shrinks them to 1024 × 576 and puts
them into `/Game/WorldShots`. `build_all.sh` takes only the images that are missing and whose map is built — new
images after a change to a world: `WL_WORLDS="Coast" ./Scripts/worldshots.sh`, then the import.
Bicycle models are built by `Scripts/make_bike_models.py` in Blender (headless, see `Docs/modelle-erzeugen.md`);
the `.glb` files land in `RawAssets/Models/Bikes/`, the rider figure from `Scripts/make_rider_model.py` in
`RawAssets/Models/Rider/` (`rider_{male,female}_{low,mid,high}.glb`, without them the bike rides empty); the rider needs Blender and the
CC0 bundle "Human Base Meshes" (49 MB, `RawAssets/HumanBaseMeshes/`, the script downloads it on the first run).
The script builds all seven types (`--type bmx` only one, `--render Saved/BikePreviews` writes the previews);
`import_assets.py` imports every existing `bike_*_{frame,steered,rear_wheel,front_wheel,crank}.glb` and attaches
`..._lod1.glb` (mid) and `..._lod2.glb` (low) as LODs (41.1: high up to 5 m, mid up to 15 m, low beyond).
The roadside figures (Phase 42) are built by `Scripts/make_people_models.py` from the same CC0 bundle as the rider:
male and female in six poses (standing, waving, cheering, walking, holding a sign, since 96.3 the sign above
the head), street clothing as
material zones, two detail levels each to `RawAssets/Models/People/people_<figure>_<pose>_<level>.glb` (near
at most 6,400 triangles, far 1,600, `--render DIR` writes previews of all poses). Each figure carries three
head accessories in the same mesh — cap with visor, beanie with cuff, long hair — which the game draws by lot
per instance; the material slot `Person_Cap` hides the two that were not chosen (vertex color `Wear` against
instance value). `--anim` additionally builds, per figure, the same shape with a skeleton and sixteen loops (waving, cheering,
clapping, talking, walking, holding a sign, pointing, fist pump, bouncing, since 96.2 waiting and looking out, since
96.3 raising the sign, since 110.1 a second cheer, taking a photo, dancing and laughing) to
`RawAssets/Models/People/people_<figure>_anim.glb`, which the game plays to spectators close to the rider. Since 96.2
every loop is a phrase of 4 s: the standing loops lift the gesture out of the standing pose, play it and let it
sink again; their first frame is exactly the standing pose and from 0.84 to the end they rest completely. Beneath, in
all of them, runs the same body layer — weight first onto one leg, then onto the other, with hip and loose knee, two
breaths, the shoulders rising with them —, with a different strength per figure via `crc32` of the name; it rests at
0.42–0.5 and from 0.84 on. The game starts a figure where the loop shows its baked pose
(`WLCrowd::StartPhase`, in the script `REST`, `ARMS_UP`, `LISTEN`): ones baked standing at rest (0.86–0.99), ones baked waving
or cheering at the middle of the loop, the frame the pose is taken from (110.1; before that a zero crossing of a 2 Hz swing), walkers on the baked step
(left leg forward), sign holders at the zero crossing of their sway; a talking pair speaks in turns — talking
speaks in the first half and then listens, the second partner starts at 0.43–0.49. Which loop a
standing spectator plays is drawn by `WLCrowd::StandLoop` from the hash of their spot (waiting 26 %, clapping 16 %, looking out 12 %, waving and taking a photo 9 % each, pointing 8 %, fist pump 6 %,
bouncing and laughing 5 % each, dancing 4 %), without touching the random stream and thereby the layout. Walking is four steps per loop.
Since 96.4 the standing figures in the pool react to the rider (`WLCrowd::ReactLoop`, distance along their
direction of travel): from 25 m ahead of him to 6 m behind, three of four switch to a loud gesture (lap course: both cheers,
fist pump, bouncing, waving, dancing, photo; climb: both cheers, waving, clapping, fist pump, photo) and a sign in front of the chest goes up;
up to 20 m behind, half clap; farther than 25 m ahead, a third look out. Since 110.2
the switch happens at once: `UWLCrowdAnim` (`WLCrowdAnim.h`, an anim instance without a blueprint, one per pool figure)
samples both loops and cross-fades within 0.4 s, before that it waited for the loop's shared rest frame, up to 4 s. A
figure with raised arms enters the next gesture inside it (`WLCrowd::EnterPhase`), so the arms do not drop in between, and
every place reacts up to 4 m earlier or later (`ReactJitterCm`). They also turn toward the rider up to ±35° (at most 120°/s), faded in with
the same ramp as the gait (`CrowdWalkFade`), so that nothing jumps at the edge of the pool; like a walker, the
pool gives a turned figure back only when it stands in its baked direction again. The map turns with it. Since 110.2 neck and
head go on where the body stops, by up to 55° more (at most 240°/s, `WLCrowd::LookMaxDeg`): only 20° when looking out
under the hand, not at all when taking a photo. The photo loop holds a phone, one hidden box per pool figure that shows
only while both hands are up and less than 17 cm apart (`WLCrowd::PhoneShown`).
A loop that an older import lacks is played by an older one (`WL spectators: loop photo missing, peer stands in`).
Talking pairs and walkers (also those across the road) stay as they are. The 5 s line counts the switches:
`WL crowd: n taken, n re-taken, n switched in 5 s`.
`Scripts/people_lods_check.py` checks triangle budget, material slots, UVs, footprint, the three head codes and
that the cheering and walking poses differ from the standing pose — for every skeleton figure (`people_*_anim.glb`, also the
Sketchfab people) that every loop lasts 4 s, meets its start again, really moves, the
motions can be told apart, the standing loops begin with the same frame and the grip points `ik_grip_l/r`
are exported. While building, `make_people_models.py` itself checks per loop the distance of the hands from the trunk axis
(> 10 cm), for the standing loops frame 0, the rest from 0.86 and for talking 0.43–0.49 against the standing pose per bone,
for waving and cheering hands and head at the `ARMS_UP` start points against the baked pose (< 8 cm), except for
walking the feet (at most 3 cm lift, 1.5 cm sinking, 1.5 cm height difference, 2 cm sliding) and the gestures
in the middle of the phrase (clapping opens 0.22–0.4 m, palms, hand to the forehead at "peer" with the forearm above
the eyes — the script searches per figure for the opening of the clapping and the angles of "peer", because the
Sketchfab skeletons have shorter arms); the hand-made loops
key only rotations, the captured ones (110.1) also the place of the pelvis over planted feet. `import_assets.py` puts the near file into `/Game/People`, the far one
in as the second level and the skeleton figure with its sixteen animations next to it.
Since 87.10, nine low-poly people from Sketchfab (CC BY 4.0, zips and one GLB
by hand to `RawAssets/Sketchfab/`, list `PEOPLE` in `Scripts/make_sketchfab_people.py`) stand in place of the two own figures. Each package has a
different skeleton; the script transfers each figure to the skeleton of the own roadside figures: it aligns them by
head and feet (the files lie on their back or upside down), turns arms and legs into the rest posture
of the base body, builds the skeleton on the figure's joints (`make_rider_model.build_rig`) and renames the
weights of the package to its bones (fingers, face and helper bones go to the nearest retained
ancestor, so the hand carries the fingers). After that poses, loops, their checks and the export of
`make_people_models.py` run unchanged; the packages' own animations are dropped. Near is the original
(2,000–3,500 triangles), far thinned to 1,100. The material slots keep the look of the package:
`Atlas_<Texture>` (texture in `/Game/People/Textures`, palettes up to 64 px unfiltered and without mipmaps) or
`Color_RRGGBB`; the game puts `M_PersonAtlas` with the texture or color on it, with the same bounce and the same
brightness spread. If one of the nine figures is missing, the own two stand in (log
`WL spectators: Sketchfab figures incomplete (...)`, then `WL spectators: own figures (2)`); to that end `import_assets.py` deletes figures whose
file is gone. The head accessories do not exist for the Sketchfab people.
Since 110.1 fourteen avatars of the Microsoft Rocketbox library (MIT, text in `CREDITS.md`) come first
(`Scripts/make_rocketbox_people.py`, `people_rb_*`), then the Sketchfab people, then the own two; each set counts only
when it is complete (log `WL spectators: Rocketbox figures (14)`). None of the last
seven figures placed comes again among its neighbours (`WLCrowd::UnlikeNeighbours`, no extra random draw). Cost against
the Sketchfab set (23.12.2026, 1600×900, detail level 4, `-wlcrowdset=`, two alternating runs each): City km 1.0 41.3 →
40.8 fps, Alps km 1.46 29.2 → 29.4 fps. They stand at their own heights (1.35 to 1.85 m); the
two children are drawn a quarter as often as an adult and never hold a card, which costs no extra random draw, so the
layout is the same as with the Sketchfab people (the own two draw a head shape as well, which moves it). Slots: `Atlas_T_RB_<id>_body` and `_head` on `M_PersonAtlas` with a normal map
(`<texture>_N`, green channel flipped on import) and `Hair_T_RB_<id>_opacity` on `M_PersonHair`, masked and one-sided
because every hair card exists once per side. The game measures the lift of a raised card and the phone's height limit
against the figure's height. Since 110.3 they also stand on
the Sella pass squares (`pass_cast()` in `build_maps.py`, the own two figures without them;
`dress()` saves their materials as `/Game/Materials/People/MI_<slot>` with the values of `PackMaterial` in `WLRoadLife.cpp`:
change both and rebuild Sella), a chest card ends below the
chin (`SIGN_ARMS`) and the hands of `dance` (`arms_in`) and `bounce` stay within 0.48 m
to the side while the gesture runs; `make_people_models.py` checks both.
The own models of the Jungle (119: lianas, leaf, pyramid, fire bowl, stone bridge, waterfall sheet, cave ring, giant trunk, banana,
elephant ear, dugout, jetty and the animals) are drawn by `Scripts/make_jungle_models.py` in Blender (`blender -b --python
Scripts/make_jungle_models.py -- --out RawAssets/Models/Jungle`; `-- --selftest` checks size, triangles and slots of every model
against `LIMITS`, and that the cave leaves the road free). They have plain colours per material slot; `import_assets.py` puts them
into `/Game/Jungle/<name>` on every run, `jungle_materials()` in `setup_materials.py` gives Stone, Moss, Rock, Bark, wood, Water and
Fire their materials (log `WL jungle materials done`). `Scripts/jungle_giant.py` holds the plan of the giant tree, which the Blender
script (trunk) and `build_maps.py` (crown) share.
The cars are downloaded by `fetch_assets.py` as FBX to `RawAssets/Vehicles/`; `Scripts/make_car_models.py` turns
them in Blender into one `.glb` per vehicle in `RawAssets/Models/Vehicles/` (body and wheels in one mesh, front toward +X,
scale 0.85, material slots with fixed names; every vehicle is checked for dimensions and slots), `build_all.sh` calls it
if `blender` is in the path; `import_assets.py` puts them into `/Game/Vehicles`. Without them no cars drive or park.
Since 87.9, `Scripts/make_sketchfab_cars.py` likewise makes one GLB per vehicle (unscaled, already in meters with front toward +X) from nine low-poly vehicles by Daniel Zhabotinsky (Sketchfab,
CC BY 4.0, to be downloaded by hand as a zip to `RawAssets/Sketchfab/`; it skips missing zips): `vehicle_sf_<name>.glb`
without interior, license plates and emblems, slots `Paint`, `Window` and `Atlas_<Texture>`; the atlases, identical in content,
lie only once in `RawAssets/Models/Vehicles/Textures` and go to `/Game/Vehicles/Textures`. `import_assets.py` re-imports
the Sketchfab cars on every run.
`make_ads.py` draws the advertising texture with Pillow, `make_placards.py` (96.3) the sign atlas of the spectators,
`make_race_boards.py` (113.1) the race boards of the City,
`make_rider_textures.py` the fabric, jersey print and skin textures
of the rider, `make_bike_textures.py` the paint, carbon, rim, tire and saddle textures of the bike (47.1)
(Homebrew Python has Pillow and numpy; otherwise `python3 -m pip install pillow numpy` into the same
interpreter), `build_all.sh` calls them before the import.
Every editor step runs in its own process (the glTF import is asynchronous).
The first import takes a long time: the trees have millions of polygons and become Nanite meshes.
The routes (seed, length, hills, river, decoration per section) are in `Scripts/build_maps.py`.
Jungle: 8.4 km loop (58 m of climbing) with river, stepped pyramid, creek bridge and a cave; three side paths as forest trails (0.6–0.8, plus
0.44–0.54 before the bridge and 0.84–0.96 after the tunnel) yield their routes including goals and tours. The river stretch 0.08–0.42 stays clear.
Alps (`pass_road`): instead of the hill loop, a pass road leads up in 23 hairpins, 960 m of climbing at 8 %, to a mountain in the middle
and down again on the mirror side, a short valley path closes the loop (25.9 km; with a different height/gradient it may lead around behind the mountain, the log warns). The terrain gets the same
radius-height profile as the road, so the legs lie on the slope. Snow from `SnowStartM` (M_Ground), conifer forest from Poly Haven. Along the valley path (fraction 0.94–1.0) a wooden-pole power line runs to the right of the road since 87.5 (poles from `modular_electricity_poles` every 40 m, 8.4 m high; distribution boxes `utility_box_01/02` at the edge; since 120.2 `power_line_placed()` with wires, the Villages keep the scattered poles of `power_line()`). Since 87.7 five herds (cows, bulls, deer) graze beside the road, since 120.2 two at km 0.2 and 1.3 and three at the alpine farms (fractions 0.170, 0.263, 0.310): `place_pastures()` sets `Clearings` around each herd before scattering, then places the animals on a sunflower spiral on the ground and has them chew in the `Eating` or `Idle` loop of the Quaternius pack (`Scripts/import_animals.py`; the GLB brings a 100× armature scale and a large root transform in the animation, hence 2.0e-5 to 3.5e-5 and, per animal, a measured lift height of 1.1–1.6 m that brings the hooves to the ground).

**The Alps since phase 120.** The tables `ALPS_*` in `build_maps.py` hold every place; `route_of()` turns the built spline into a
route like the recorded ones, so the Sella helpers (`place`, `park`, `place_lift`, `road_sign`) work on it. Side +1 is the right of the rider there.
Kilometres of the tables count along the ground, fractions along the spline (`km_at()` converts; the kilometre in the game is the spline's and up to 85 m ahead).
- *Height zones:* dense conifers to 480 m, thin ones to 720–760 m, German Forest trees to 380 m, its trunks and bushes to 600 m; rock faces from 650 m,
  boulders and stones from 680 m, alpine roses from 500 m.
- *Places:* the village Oberwatt on the left of the last kilometre (18 buildings with the church and two barns; `manhole_sections` makes the stretch a place without boards and rails), the pass square
  Wattjoch on the plateau at km 12.1 (gravel, car park, hut, cross, lift), three farms, 13 rock faces in the uphill bank (`ALPS_ROCKS`).
  `ALPS_SUMMIT` is the fraction of the highest point; the build stops with an error if pass height or grade move it.
- *Ground:* `Terraces` (fraction, m to the right, radius) are level shelves with a 26 m edge at the height of the pass there, at most 9 m below the road; `SlopeWaveM` and
  `SlopeWaveScaleM` put bumps on the slope from the edge of the road corridor on. Both default to off and change nothing in other worlds.
  `BareRock` is a static switch of `M_Ground` (on in `MI_Ground_Alps`): steep ground is grey with vertical streaks and takes no forest or season colour.
- *Skyline:* the mountain ring starts at 700 m and is 700 m high; behind it stands `alps_backdrop`, the basin of Zermatt from real heights (`dem.py`, zoom 12), its
  valley at the map's zero, scaled to 2,400 m, 24 x 24 km in an 80 m grid, 180,000 triangles.
- *Roadside:* `BuildPass` numbers its bends (`PassHairpins`, signs read "12 / 23"); `WallsNearBendsM` limits the stone walls to 35 m along the road round each bend; `SpectatorPeaks` makes the
  crowd dense at the finish of the climb, on the pass and in the village and thins it between; `RaptorFractions` lets a bird of prey circle.
- *Mist:* `WLLook::ValleyMist` drives the second fog layer from 4:30 to 10:00, thickest from 6:00 to 8:30; it is 0 in every other world.
- Log lines: `WL Alps places:`, `WL Alps backdrop:`, `WL pastures:` while building; `WL terraces: 4`, `WL pass furniture:`, `WL guard rail:` in the game.

Coast (since 104.8 a road network, no longer a loop): `AWLRoad` reads `Scripts/coast_network.json`
(`network_json`), built by `Scripts/coast_plan.py` from the design — nodes, 21 roads (four of them bridges),
land and island polygons, 13 shore sections (eight sand, one shingle, one lava and three cliff sections since 105.1),
ten named places (five settlements, two capes, the lighthouse, the pass and the summit) and twelve
routes as edge sequences.
Each road is a spline (edge 0 is `Spline`, the rest `BranchSplines`), each route rides an
edge sequence with direction, so figure-eights and edges ridden twice are possible (104.5). The heights come
from the script (hill zones, at most 12 % gradient, bridge decks 4 m above the water), land and
sea from a 40 m signed distance field (104.7), baked at a 4 m grid (104.8). The network measures
205.1 km on 42.9 × 45.1 km (since 125); the twelve routes range from 20.0 km (Scogliere) to 135.2 km (Gran Fondo,
1,112 m of climbing; Hügelacht climbs most with 1,620 m), plus "Explore" (205.1 km, 2,140 m). Four bridges,
four harbors, two lighthouses, six salt pans, five town zones and a 17.2 km promenade are described above in sections
104.10–104.14; the 36 sea boats, 177 lidos and the sand island under *Holiday coast (Phase 105)*.
All formats and numbers are there; the old loop fields (`sea_clearance_m`, `coast_offset_m`,
`loop_aspect`, `branch_*`) still apply unchanged to the other coasts of the loop worlds.
Desert (rebuilt in 123; `build_desert()`, `desert_pieces()`, code in `WLDesert.h` and `WLRoadDesert.cpp`, every property off in the other worlds):
- *Climb:* a hill like the Stadtberg: `climb_height_m` 80, radius 1,400 m, top at 0.541 of the spline (km 6.4). "Mesa-KOM" is 0.45 to 0.5627: 1.28 km
  with 89 m, 6.9 % on average and 9.3 % at most, the descent the same; 85 m of height would already give 9.8 %. Lap 11.4 km with 125 m of
  climbing (`WL climb hill:` says what was built). Lap and climb have revision 2, "Wüsten-Sprint" keeps its best times.
  `branch_max_grade_pct` 10 keeps the two side paths as gentle.
- *Open land:* `DuneBaseM` 7 sinks the 14 m dunes by half, so one looks over them; `blend_width_m` 60, crests 180 m apart, background hills of 180 m from
  600 m on. Table mountains are models (`DESERT_MESAS`, two more in the middle of the lap). No guard rails, stones line the climb.
- *Four lands* by section of the lap: sand sea (0 to 0.20, marram grass), quiver valley (to 0.45), red rock (to 0.72), open plain. The baked layer "Lawn" is the
  share of red soil here (`bSoilLayer`, `SoilSections`, `SoilAt`; log `WL soil layer:`).
- *Places:* `OasisSites` sets three oases with pond, reeds, date palms and name boards (Dattelgrund 0.14, Kamelrast 0.449, Palmenhain 0.775);
  `FlatSpots` levels salt pan (0.826), camp (0.437) and fort (0.965, 220 m off the road); `FireSites` are their fires at night. Rock arch at 0.4745, then the canyon
  0.478 to 0.522 (`CanyonHeightM` 20 lifts the land behind the walls; the walls are a closed row, setback 4.6 m).
- *Life:* `Caravans` walk along the lap as one instanced mesh; `M_Creature` swings the legs (custom data 3 = phase, 4 = swings per second, the stride
  `CamelStrideCm` fits the swing so no hoof slides). Vultures glide at `RaptorFractions`, `Tumbleweeds` roll across the road, lizards cross it, `SandDriftPerKm` lays tongues of sand
  on the asphalt (`M_SandDrift`). `OwnSignMesh` is the camel sign every 2.2 km, `AdEveryM` 1000 thins the billboards.
- *Colours:* `desert_sand()` (beige, about linear 0.45, 0.33, 0.24) serves ground, verge, sandy track and drifts; sandstone is `cliff_side`. `M_Road_Desert` is `M_Road` with a
  mirage from 120 m on (dry days only). Nothing in this world is yellow.
- *Weather and night:* fog is a sandstorm here (`WLWeather::IsSandstorm`, menu name "Sandsturm", `MI_Particle_SandStreak`), calm days have thin veils of sand near the ground; clear nights
  show stars and the Milky Way (`WLLook::HasStars`, `M_NightSky`, log `WL stars: on`) and no fair-weather clouds.
- Models: `make_desert_models.py`, slots dressed by `desert_materials()`. Tests `Wattlands.Desert.Ground`, `.Life` and `.Road`.
Ice: snow and conifer forest, frozen lakes instead of sea (`water_material` `M_Ice`, water level 3 m below the road, coast
moved back 60 m), `MI_Ground_Ice` as base material. Since 118.1 ground, verge and snowy road share the bright `snow_010a`
with `ICE_SNOW_TINT` (snow_02 of the other worlds is grey), and the lake is `ice_003`, dark plates with white cracks, about half under drifted snow
(`lake_ice_material`); road decals are patches of snow (`MI_SnowPatch`). Lap of 14.4 km with 123 m of climbing (`length_km` 16; the route over the lake 14.6 km, 131 m)
with "Eis-Sprint" (exactly the first bare ice, 2.5 to 5.5 %), "Gletscher-KOM" (37 to 47.3 %) and "Runde", all of revision 2; three side paths.
Course and places of Ice (118.2, `build_ice()` and `place_ice()`):
- The climb is a hill like the Stadtberg: 100 m high, radius 1,650 m, top at km 6.8, 6.3 % on average and about 10 % at the steepest.
  No conifer stands above 85 m, so the top is open. Along it runs the front of the glacier on the inside of the lap: two layers of rock
  scans in `M_Ice_Glacier` (dark layers, snow on what looks upwards).
- `view_sections`: in these shares of the lap nothing taller than 1.5 m and no ad board stands on the sea side. Ice opens four windows
  over the lake, with 21 icebergs frozen into it (`ICE_BERGS`; the builder stops if one lies on land or within 40 m of a road).
- "Seeweg" (`branch_snow`): 1.6 km under packed snow, three quarters of it over the lake. `BuildBranches` keeps every side path of
  a lap with a coast at least 1.17 m above the water, and the terrain corridor makes a low causeway of it. `branch_max_grade_pct` 9
  keeps its ramps at the shore rideable. Test `Wattlands.Road.IceCauseway`.
- `guard_rails` off; the edge is a closed run of snow banks (`run`, `follow_slope`: the piece tilts with the ground, `SNOW_BANK_STEP_M`)
  and orange poles every 50 m (`snow_poles` with `pass_furniture`), on the Seeweg the poles alone.
- `sea_side` works on a lap too: only the pieces nearer the water than the road. It carries the flat floes on the shore.
- `WLLapShoreCm` lifts the limit of beach and cliff between 300 and 900 m inland; before, it cut the mountains inside the lap into steps.
- Placed by hand: two huts of the Sella set with lit windows (km 0.12 and 7.5), two herds of stags, a frozen waterfall at km 9.65 and a
  fishing camp on the ice at km 13.3, 150 m out. The models come from `make_ice_models.py`, their materials from `ice_model_materials()`.
- One material per mesh and map: `rock_face_01/02`, `moon_rock_*` and `namaqualand_boulder_05/06` may appear in Ice only in glacier ice.
- `check_placement.py` takes the lake at Z = 0 of Ice as ground for placed actors.
Neon (`neon_world`): city at night, loop of 15.3 km with 9 m of climbing, two side paths. Since 117.1 it is always 10 p.m. there
(`WLDayNight::WorldHour`; the menu row "Tageszeit" shows "Nacht (fest)" and the profile keeps its value for the other
worlds; only `-wlhour` and `-wlcycle` still win). Haze and moon of a night come from `WLLook::Night`: violet haze and 0.6 lux of
moon in Neon, the old numbers everywhere else. The road stays wet in any weather (`WLLook::RoadWet` 0.7, only the parameter
`Wet` of `MPC_Weather`; light, haze and rain keep the weather; half of it at detail Low, `-wldry` to measure). The light pool of
the City (`WLStreetLights.h`) serves the arches and signs, each in its own colour (`LampColors`). Order for tuning the
brightness: moon, light pool, wet road, exposure (`WLLook::Exposure`), glow.
Quarters along the lap (`WLNeon.h`, `neon_quarters`): canyon to 0.18, market to 0.40, railway to 0.56, canal to 0.76, then
the harbour; from 0.93 on the light canyon leads to the finish. They decide which parking spots are taken (`ParkedShare`), the shape
of the arches (hoop, lantern string, none under the railway, gate, double beam) and in `build_neon` the houses: glass towers on
lit podiums, shops wall to wall, works, towers on the left only (`left_only`), works with yards. `build_neon` reads the
borders from the class default, so they stand only in `WLRoad.h`.
Signs (117.2): `make_neon_signs.py` draws 24 motifs as a mask (red the coloured tube, green the white one, blue the panel),
`M_NeonSign` picks tile, colour and flicker per instance. They hang at right angles to the road, on poles every 45 m and on every second
house (`AddNeonWallSigns`). The palette (`WLNeon::Palette`) has no yellow, a test guards it.
The glowing line of both road edges lies on the kerb and is open where the kerb is open (`HasSidewalk`). Pulses run along it
(`M_NeonLine`, `MPC_Neon`, `AWLRoad::TickNeon`): 8 to 24 m/s with power / FTP, twice that on the sprint and in the tunnel.
Windows: the three glass cubes light every window for itself (`LightMix`, `WarmLight`, `CoolLight`), `Facade017` and `Facade025B` show
the lit rooms of their photo (static switch `LightMap`). `M_NeonLine`, `M_NeonSign` and the cubes of `AddNeon` need no map rebuild.
Railway (117.3): km 6.2 to 8.5, the one of the City; no support in a cross street, no station within 45 m of one, strip lamps under it.
Canal (`canal`, `AddCanal`): the river of the Jungle as still water on the right, km 8.7 to 11.6, between paved quays with a railing. The
bank lies on the landscape grid, the quays cover it by 2 m and more, a slab two grid cells thick each end.
Tower (`neon_tower_site`, `AddNeonTower`): 395 m, across the canal; its 24 rings light up from below over the lap (`MPC_Neon.Lap`).
Tunnel (`tunnel_hill` false): 300 m before the finish between towers, without the hill, a ring every 10 m.
Market: every group of `crowd_scenes` has a stall behind it, every fourth dances (`WLCrowd::MarketScene`). Light posts replace the
gas lanterns. The side paths "Gassenrunde" and "Werftrunde" have houses close to the road (`branch_only`), signs and lantern strings.
Life (117.4): drones instead of pigeons, an airship to and fro over the middle of the canyon (85 m up; the towers leave no room beside
the road), lights on the cross traffic, the lamps of the bikes (126) always on. Logs: `WL neon`, `WL neon quarters`, `WL neon wall signs`, `WL neon tower`, `WL canal`.
The rims, less the helmet and with a trace every other part of bike and rider glow (117.2: frame and kit on their outline only, `GlowEdge`): `M_Color`, `M_Bike` and `M_Jersey` carry the
parameters `Glow` and `GlowTint` for this, which stay 0 outside the neon world (`AWLBike::ApplyGlow`).
Space station (`bStation`, `WLRoadStation.cpp`, pure logic and all places in `WLStation.h`; reworked in phase 124): a lap of 12.1 km
with 98 m of climbing. Wide deck (30 m outside, 14 m inside the road) at km 2.22 to 2.83, 5.07 to 6.42 and 8.70 to 9.79; between them
three dives on a bridge of 2.5 m either side, at the end the ramp tower. Everything on the wide deck stands at a share of it
(`WLStation::SpanDistance`), which the test `Wattlands.Station.Places` keeps clear of tapers and glass. Everything is built in
`BeginPlay`; only light, sky dome and exposure lie in the map (`space_environment` in `build_maps.py`).
- By km: 0 portal, 0 to 2.19 ring frames every 25 m (none where the passes cross 17 m apart), 2.28 base with corridor and house,
  2.78 reactor, 2.86 to 5.04 glass tube with plants inside, 5.25 garden dome, 5.31 reactor, 5.65 freighter of 160 m with two astronauts,
  6.45 to 8.67 floating freight, 8.88 hangar, 9.70 reactor, from 9.8 the ramp and the tower with its shaft and three lifts.
- Edges: parapet, edge light, hull walls and pipes run from cross-section to cross-section with shared end points (`EdgeBox`), so they
  have no gap where the deck narrows. Bulkheads close the hull at its six ends. No road wear and no drains (`AddRoadWear` returns).
- Hull (`M_StationHull`, `hull_wall.png`, 88 x 22 m): the place on the lap comes as custom data 0, the windows from alpha (0 = window,
  because the PNG import repaints the colour under alpha 0); the shader darkens 45 % of them. `RoundM` wraps it round a cylinder.
- Deck (`M_Deck`): `deck_detail.png` holds slope and roughness of the same seams as `deck_panels.png`. `BOX_UV` picks the side plane by
  the world normal; before, walls along world Y were stretched.
- Sky (`M_Sky`): everything from the view direction. Stars are drawn in the shader. The planet is a disc of 75 degrees around azimuth -85,
  elevation -69 (`PlanetDir`, `PlanetRadiusDeg`): its limb rises 6 degrees over the horizon straight ahead at km 5.1 to 5.9, and it fills the
  view down. It turns once an hour; `StarDir` in `MPC_Station` lights it. `planet_day.png` is NASA's Blue Marble with toned down deserts and
  drawn clouds; without the picture (`fetch_assets.py`) the script draws a planet.
- Star: with the time of day on "Echtzeit" it goes round once in 25 minutes (`WLDayNight::StationStar`), 15 % of that dark. Every fixed
  mode and `-wlhour` keep a fixed light. `-wlstar=1200` starts in the dark phase.
- `unreal.Color` takes b, g, r, a by position: the lights of this map were orange until they were set by name.
- Models: `make_station_models.py`, imported and dressed by `setup_space.py` into `/Game/Space/Models` (Nanite off, one of them is glass). A
  missing model falls back to the old boxes. Of the space kit only the folders the code loads are cooked (11 of 54 MB); the selftest of
  `make_station_models.py` compares code and `DefaultGame.ini`.
- Moving (`PoseStationMoving`, by the clock and the distance to the player): the ship that lands on the first lap and leaves on the next
  (starts 400 m before the hangar, 40 s, 32 m and more over the road), floating freight that gives way within 20 m
  (`DriftPose`), repair drones, lifts, rovers, ships. Chevrons before each dive and the ramp: `Run` in `MPC_Station` is twice the rider's
  way, so the light leaves him at his own speed (`TickStation`).
- Sound: hum at the reactors, thrusters during a flight, the bed at 60 % and muffled in the glass tube (`IsUnderRoof`).
- Nothing yellow: the kit's plant with yellow balls, its orange grass and orange crate are not used, the droids are painted grey.
- Logs: `WL station` (deck, ramp, dives, decor, crew, dock). Tests: `Wattlands.Station.*`, `Wattlands.DayNight`, `Wattlands.Audio`.
Game board (`board_loop`, `board_fields`): the loop is a rounded square (superellipse) on which 40 fields lie in
color bands; corner fields carry golden markings, houses and hotels stand behind the sidewalk, in the middle
two dice and four game pieces roll. Own design without Hasbro marks, because Monopoly is a protected trademark.
Loop 8.9 km (one loop, no side paths).
Villages (`build_villages`): the loop leads through open farmland, at three places a ring branches off into a village
(Dorfrunde, Mühlenrunde, Bergrunde); the ring is ridden around once completely, then it goes back to the loop. Unlike
the other worlds, `scatter_branches` scatters trees along the side paths too; the houses of a ring are rows of their own
(121.4, below). Since 107.4 `OnBranchRoad` measures every piece against the side paths' splines, with its own size;
before, the path being dressed was only checked at its 10 m samples, and shrubs stood on the asphalt. The village loop climbed up to 24.9 %; since 103.2 `branch_max_grade_pct` 15 keeps all three rings at
15 % at most. Between the villages (0.14–0.35 and 0.64–0.74) stands the same power pole line as in the Alpine valley (87.5). Since 87.7 three herds (cows, horses, donkeys, alpacas) graze in the fields at 0.05, 0.32 and 0.70 of the loop (`place_pastures()` as in the Alps). Lap 12.6 km with 74 m of climbing since the hill of 121.4. The tours "Dorfrunde and Mühlenrunde" (123 m of climbing) and "Mühlenrunde and
Bergrunde" (117 m) visit two villages in a row, "Explore" (163 m) all three.
The animation of the animals turns them upside down about their hooves; `place_pastures()` rolls them back by 180° (127.2).

**Villages, card 121.** Three places with a style each, on the lap and on their ring: Lehmdorf (clay, lap 0.045–0.135, Dorfrunde),
Oberried (Bavarian, 0.38–0.50, Mühlenrunde), Longshan (Chinese, 0.79–0.90, Bergrunde). The table `VILLAGE_SITES` in
`build_maps.py` holds the squares with well, market, church, inn and maypole, the gate, the pavilion, the animals and their clearings;
`prepare_villages()` sets clearings and town boards before the landscape is baked (`road(prepare=…)`), `place_village()` stands the pieces
and asserts 4.5 m from the middle of every road.
- *Fields* (`fields=True`): `WLFields.h` divides the land into estates of 220 m, strips of 34–58 m and plots of 90–160 m: meadow, ploughed soil,
  young crop, stubble, maize. The ground material draws the same pattern (static switch `Fields` of `MI_Ground_Villages`, HLSL and a Python
  port in `Scripts/ground_fields.py`); the hash is integer only, and `Wattlands.Fields.HlslTwin` and the selftest compare 20 fixed points. **Change
  both or grass grows on the furrows.** `LawnAt` keeps roads, places, clearings and ponds as meadow and is baked as layer `Lawn`. The meadow ring
  leaves tufts out on soil and sows young crop in rows; from autumn on it is harvested. `AddFieldLife` stands maize (`maize_mesh`), lays bales
  (`bale_mesh`) and finds the plot for the tractor with its plough. Trees and shrubs keep off the crops, which thins them by about half.
- *Rows of houses*: `front_yaw_deg` turns models with their front on -Y (180), `only_branch` puts a layer on one side path, `houses_keep_out` lays the
  rows first and one after the other, no house stands in another and every other piece keeps up to 1.5 m from the walls.
- *Streets* (`street_zones`): cobbles or earth over the asphalt and gravel yards at both sides (`M_Village_Cobble`, `M_Village_Earth`, `M_Village_Yard`); the
  physics stays asphalt. A lap zone also marks a square where villagers always stand (`WLCrowd::VillageSpots`, at most 80 people).
- *Hill*: `climb_height_m=30` with the top at 0.82. The climb segment is now 0.72–0.82; climb and lap count from revision 1.
- *Ponds* (`pond_sites`): basins at given places instead of spread oases, 1 m deep with a rim of 15 m, reeds, willows and ducks. The mill of the
  Mühlenrunde stands at one, its wheel (`mill_wheel_mesh`, `mill_site`) turns once in 14 s.
- *Wires*: `power_wires=True` hangs three wires between poles 30–50 m apart; the layer of the poles needs `front_yaw=90`.
- *Sounds*: `sound_sites` with kind 0 church bell, 1 poultry yard, 2 market; at night only the bell stays, softly.
- Log: `WL climb`, `WL ponds: 2`, `WL houses`, `WL road signs: 6 of 6 boards`, `WL field life`, `WL power line`, `WL mill`, `WL villagers: N in M groups`,
  and `WL villages: N pieces` from the map build. Tests: `Wattlands.Fields`, `Wattlands.HouseRow.Footprint`, `Wattlands.Road.HousesKeepOut`,
  `Wattlands.Road.PondSites`, `Wattlands.Crowd.VillageSpots`, `Wattlands.Audio.Places`.
- Houses and props come from `make_village_models.py` and `village_props.py` without textures; `village_materials()` in `setup_materials.py` lays
  those named in `SKIN`. It has to run after every import, which resets the instances.

*Lit windows (121):* `house_glow_materials()` in `setup_materials.py`: the slot `WL_glass` of every self-built house (Villages, Sella set,
Coast) gets `M_House_Pane`, one storey of one house lit or dark at night in peach, the paper lanterns `M_House_Lantern`. Knobs: `HOUSE_GLOW`,
the share of dark storeys in `HOUSE_LIGHT`.

Tight curves (Stelvio and Sella): the recordings cut their hairpins, whose legs lie only 5–8 m
apart there, and a hairpin cannot be tighter than its legs — the 6.5 m band kinked in 2 m tight hooks.
`gpx_route.py` and `gpx_loop.py` therefore push the legs of every hairpin apart to 13 m (`spread_legs`),
then round every corner and abort if the finished line bends tighter than 5 m anywhere or two of its
sections come closer than 8 m or cross (`check_bends`, `MIN_BEND_M`, `LEG_GAP_M`, with the list of
kilometers). Since 107.4 `straighten` (102.1, until then the Sella's alone) also takes the receiver's wobble out of the Stelvio
line after the hairpins are opened: 722 changes of direction of more than 3° between neighbouring points became 9,
which had kinked every dash of the centre line.
The Stelvio climb becomes 0.5 km shorter as a result (24.8 instead of 25.3 km on the map, 24.9 km along the slope) and at the steepest point
somewhat steeper (12.0 % over 50 m at km 9.2); the Sella loop shifts by at most 21 m, the kilometers at
the Pordoi in `build_maps.py` are adjusted accordingly by 20 m. `check_placement.py` measures the radius once more on the built
spline and reports an error below 4 m; at Stelvio only on the way up, the turnaround at the summit does not count.
Sella Ronda (`build_sella`): the loop leads over the four passes of the real Sella Ronda — Sella, Gardena
(Gröden Pass), Campolongo and Pordoi — and closes like the original. The recording
(`Assets/Sella_Ronda/sella_ronda.gpx`, 75.71 km, not in the public release) rides the stem Mazzin–Canazei–fork (12.41 km) out
and back again; a closed spline cannot carry a road twice, so it is not built,
and the world is the circuit from the fork: 51.64 km on the track, 1,627 m of climbing raw, 1,516–2,205 m, four climbs
and four descents. The built point list (cleaned up since 74.5: no knots, 4 m step, hairpins rounded as far
as their legs allow (target 6.5 m), the height from the hairpins laid back into the legs; since 102.1
`straighten` takes the receiver's 30–100 m wander out of the straight stretches: it lays the line whose
curvature changes least within a corridor around the smoothed recording, ±3 m on a straight and ±0.5 m in a bend,
and no spot becomes a kink that was none before. Where the heading changes by less than 10° over 96 m the RMS
heading change per 4 m step drops from 0.50° to 0.27°, on a set of points picked once on the line before
(1,294 of 12,767, about 5 km). The plan card asked for at most 0.5° against 0.91°. Its definition is not recorded;
under 10° over 200 m with no step above 4° reproduces the 0.91° on the old route file, and there the result is
0.67°: that target is missed (accepted by the user on 22.12.2026), and pushing further straightened gentle real bends or brought kinks back. The kilometre
marks of `build_maps.py` still count along the lap of 74.5; `lap_km_of` carries them over)
measures 49.64 km and 1,613 m of climbing; the spline runs 0.3 % longer at 49.8 km because it rounds the corners. The loop
begins at the fork at 1,789 m, at the Pordoi descent it meets the return ride of the recording 8.8 m
beside the fork point. At every pass there is a square with a hotel or hut, at the Sella and the Pordoi also a
souvenir shop, at the Sella and the Campolongo a parking lot; the photographers on the Sella square look toward
the Sella group, and at the passes Sella, Gardena and Pordoi
lifts run up the slope. In the towns along the route — Plan de Gralba, Colfosco, Corvara, Arabba —
stand town signs. Conifer forest from the Poly Haven scan reaches up to the tree line at 1,900 m, single firs to 2,060 m (122), above it
scree and Dolomite walls (73.2, 73.3), snow only in single patches above 2,150 m (122); the light is that of the Alps and the Stelvio. The
horizon is formed since 76.4 by the real relief around the loop, 29 × 27 km at the real place and real height: Sella group,
Sassolungo, Pordoi and Marmolada from the free Terrarium tiles (AWS Open Data "Terrain Tiles", zoom 13, about 13 m
per pixel; `Scripts/dem.py --fetch` downloads the 132 tiles, about 17 MB, to `RawAssets/DEM/`). `make_sella_models.py`
builds from them `sella_backdrop_near` (25 m grid, landscape plus 1 km) and `sella_backdrop` (100 m grid, 8 km
all around, lowered 400 m under the near part), both with Nanite and at the origin of the map. The height is shifted by the
median offset to the GPX height (26 m); near the road the relief lies 20 m below it and may rise only from
150 m distance, at 1.5 m per meter. The color (forest, alp, scree, light and dark rock, snow) is stored
linearly in the vertex colors by height, slope and noise; `M_Backdrop` undoes the sRGB encoding of the mesh build with power 2.2 and lays a
desaturated rock texture with normal map over it. Since 107.4 it follows `MPC_Season`: in winter snow covers slopes
below 37° and thins out up to 50° (before, the hills stayed summer green behind the white verge). Limit: the 30 m grid of the data rounds vertical Dolomite walls to
steep ridges. Four
mountain segments (Sella, Gardena, Campolongo, Pordoi) and the loop are segments, from 25 km there is additionally the
"Große Runde" (two laps). Details and the kilometer table are in the private planning.
`build_maps.py` calls `AWLRoad::BakeLandscape`: the terrain is saved as a real landscape into the level
(grid width `landscape_quad_m`, default 2 m, in the city 5 m because of its size).
In the editor this also works via the "Bake Landscape" button in the details panel of the WLRoad actor, e.g. after changes to seed or hills.
When building, a road network (`WLRoadNetwork.h`) is also created: nodes at the spline points, edges in between,
the default route as a closed loop. `Validate` checks validity and connectivity. A side path is a spline of its own
between two nodes of the loop (Bézier, bulging slightly outward, follows the terrain); in the network it lies as
a chain of edges with one node per spline point. `branch_start_fractions`/`branch_end_fractions`/`branch_bulges_m`
create several side paths at once (empty = the single values `branch_start_fraction` etc. apply to one).
`branch_loop_radii_m` turns a side path into a loop at another place: out to the ring, once all the way
around, back from the same spot onto the loop; a negative deflection puts the ring on the other side,
`branch_names` gives the route its name ("Hinterland-Runde" instead of "Nebenweg 3").
`branch_max_grade_pct` (103.1, 0 = off) limits the gradient of the side paths as in road building with cut and
fill (`WLLimitGrade`): the height line becomes the middle between the lowest and the highest line that keep
the limit; connections to the loop and junction areas keep their height, the terrain follows across the
corridor. Points of a path that come closer than 8 m (the gate of a ring ridden through twice, a
ring above its own feeder) get a centerline height. The points aim at 2/3 of the limit, because the
spline between them overshoots up to 1.5 times the point-to-point gradient. Forest trails stay exempt. `check_placement.py` reports the steepest spot of the side paths every 5 m.
From 60 m before, the HUD shows the hint, left/right takes the turn or stays on the route. Named routes
arise from the network (names as the game shows them, not translated): "Lap" (the default loop), for loops of 25 km and more additionally "Große Runde" (the same loop
twice, in the city above 60 km), one "Nebenweg N" each (side path plus the rest of the loop, with the piece up to the
branch as feeder; with only one side path the route is still called "Nebenweg-Runde"), per direction a "Schleife N+M" at
each crossing of two side paths (the one up to the crossing, there onto the other and back over the loop), per
two adjacent side paths a tour ("Nebenweg 1 and Hinterland-Runde": to the first town, there the loop, on to the
second town and back over the rest of the loop; if both overlap on the loop, the tour is dropped with a
warning in the log, because the rider would otherwise ride in circles), per side path a point-to-point route
"Ziel <Nebenweg>" (start like its route, goal in the middle of the path; the HUD reports
"Finish: …" there with time and then sends the rider back onto the loop, the best time applies per route and
not per lap) as well as "Explore". The tours are assembled by
`FWLRoadNetwork::ComposeWaypointRoute` from waypoints, the way in between is found by
`FindPath` as the shortest path in the direction of travel (Dijkstra); a waypoint on the side path holds the search there, otherwise
it would take the shorter loop. Every route knows
length and climbing; in the main and pause menu the
Route row shows name, length and climbing, left/right selects it and puts the rider at the start of its feeder.
For multi-lap routes the HUD reports "Lap 1/2" after each lap; only the last lap counts the route as
ridden and sets a best time over all laps.
"Explore" (last route, only with a side path) has no feeder and counts all paths; at the branch the HUD asks
"Straight" or "Turn", without a choice it goes straight. Map of all paths (north up, gravel brown, active route
bold, other paths pale, start green and goal white, rider orange): small at the top right of the HUD, above it the name of the
world, large to the right of the main and pause menu. It follows the course of the selected route including its feeder; the
gradient profile of the next 1 km also runs along the route instead of only the current spline.
Segments (`segments` in `build_maps.py`, fractions of the loop): sprint, mountain segment (KOM) and the whole loop. At start and
finish stands an arch in the segment color (green, red, orange); the start gate is at the same time start and finish of the loop.
At the top left under the power, the HUD shows name, running time, best time and the deviation from the best-time pace (green
faster, red slower); on the map, sprint and climb are colored. Measuring takes place on the loop and on the
"Große Runde" (same marks, time per lap), not on the side-path and loop-N+M laps (their lap begins at the
branch) and not when exploring; whoever
leaves the loop loses the running sprint or climb time. Best times
per map and segment are kept with the routes and the power curve in `Saved/SaveGames/WLBestTimes.sav` (see below).
Jerseys: whoever rides a segment best time in the session wears the matching jersey afterwards — green after the sprint,
white with red dots after the mountain segment (climber's jersey), orange after the loop. The jersey changes on the suit
(own material `M_Jersey`, the dots come from the UVs of the mesh) and on the helmet; each world
starts with its own session.
Words on the arches (113.7, `AWLRoad::AddArch`): "Start / Ziel" at the start, "Start" and "Ziel" with the name of the segment, the power-up's name; white on a dark
plate on both faces, in the language of the settings, written when the world is built. The Station has its own start portal.
Power-ups: four colored arches per loop (at 20, 40, 60 and 80 %), one for each kind. Riding through collects the power-up
into the single slot (a full slot skips further arches), the space bar activates it; one that is running is not
overwritten. Feather makes you 20 % lighter for 20 s, aero helmet lowers the air drag by a quarter for 20 s,
draft boost by 40 % for 30 s, invisibility hides the rider for 10 s (without other riders only visually).
Under the watt dots at the left, the HUD shows the running power-up with remaining time or the stored one (`-wlpw=` starts with it).
Badges: five achievements land in the profile (`Badges`): 100 and 1000 km in total (`TotalKm`), one and ten finished
mountain segments (`Koms`) as well as all routes of a world (`RidesDone`, entry `Map/Route`; a whole lap on the
route counts it, "Explore" does not, because it rides the same loop). In addition there is a route badge per ridden route
(`route:Map/Route`). On unlocking, a message appears, the HUD counts `n badges` under the watt dots. The
main menu shows in the "World & route" row the route progress of the loaded world, e.g. `Jungle · 1/4 routes`.
Best times and power curve: `UWLRecords` stores locally in `Saved/SaveGames/WLBestTimes.sav` the best times of the
segments and routes as well as the best average power over 5 s, 1 min, 5 min and 20 min; everything persists across
restarts. Old segment best times from the profile ini are taken over on the first start, which then empties the old list.
The file is written via a `.tmp`; an unreadable file is no longer silently replaced by the game but put aside
as `WLBestTimes.sav.<date>.broken` (log `WL best times: … unreadable`, 98.5).
A whole lap on a route is stopped from the start gate, a new best time reports itself in the HUD panel with the
time. The power curve computes one value per second and checks the all-time bests after every full second;
a new best power reports itself once per window length in the panel. Runs with `-wlshot`, `-wlwatts` or `-wlstartkm` (check runs,
screenshots) write neither best times nor kilometers, mountain segments, rides or badges into the profile, so that
measurement rides do not falsify the real values.
A segment whose road was rebuilt gets a higher `revision` in `build_maps.py` (113.5, `FWLSegmentDef::Revision`): its best times stand under a key of their own
(`City/Stadtberg v2`), that of the lap segment also applies to the route times. The old entries stay in the file but no longer show; badges
and ridden marks keep the plain key. Raise it again when the climb changes once more after somebody has ridden it.
Road construction (`BuildRoadFurniture`): gravel shoulder on both sides, lighter lanes and patches in the asphalt (from detail level High), in the city
sidewalks with curbs and drains (`sidewalks`; in city and neon since 87.4 cast-iron manhole covers `water_manhole_cover` every 60 m in the right lane, parameter `drain_mesh`).
The asphalt itself (`M_Road`, 91.1) blends in patches of ~50 m a fresh, darker surface (Poly Haven
`asphalt_track`, parameters `BlendTileM`, `BlendGain`, `BlendAmount`) into the gray `asphalt_02` and varies in brightness over
a few hundred meters, so that the 4 m tile does not visibly recur; lanes and patches
are instances of the same material and inherit it.
From detail level High there are also sealed cracks on the asphalt (91.2): black, slightly glossy bitumen strips,
5–10 cm wide, as chains of three to five links with a wandering angle, every 12–40 m, mostly across or diagonal,
every fifth lengthwise at the edge; instances of a single component, not on soft ground, bridges or in the station
(`WL road wear: … sealed crack link(s)` in the log).
Also from High, a darker paver seam 45 cm beside the center line (91.3, not in the station). The
manhole covers (`drain_mesh`) lie, without sidewalks, only in the sections `manhole_sections` (Villages: the three
villages), every 60–120 m, only on bare asphalt, not on bridges and not within 15 m of the junction of a branch
(`WL road furniture: … manhole cover(s)` in the log).
Markings on the surface (91.4, `AddRoadMarkings`, not in the station): shark's teeth across the lane that leads
from a paved side path onto the loop, at the first spot where it lies road width plus 1 m beside
the loop; bicycle pictograms in the middle of the right lane in the city, every 150–300 m, not at cross streets,
manhole covers and junctions; chalk lettering
on every KOM climb ("1 KM", "500 M" before the summit, in between "ALLEZ", "HOP HOP", "VAI" …, stretched
in the direction of travel). Teeth and pictograms are thin cubes with `M_RoadPaint` (masked, parameter `Shape`: 0 triangle,
1 bicycle, drawn in the UVs of the top face), the lettering is `UTextRenderComponent` (`WL road markings: …` in the log).
Since 87.8 real traffic signs stand at the edge every 220 m (no entry, yield, keep left, roundabout, always in rotation; `AWLRoad::AddTrafficSigns`, log `WL traffic signs: …`): models from the Sketchfab pack, the plate carries `M_Sign` with its atlas texture, the pole a gray `M_Color`. They avoid bridges, tunnels, crossings, guardrails and the keep-out of the other road furniture.
Guardrails arise automatically at the river and where the ground beside the road really drops (112.2, see "Guard rails and hairpin signs"). Optional per route: a bridge over a creek across the road (`river_crossing`)
and a lit tunnel in a cutting (`tunnel`): roadway between concrete walls under a ceiling, portals at
both ends, a lamp on the ceiling every 20 m; street lamps and hydrants stay away inside. Position and length in `build_maps.py`.
Jungle, landmarks (119, all in `WLRoadJungle.cpp`; the models are loaded by path from `/Game/Jungle`, a missing one is left out):

- **Waterfall** (`AddWaterfall`) at the end of the river: a wall of wet rock (`waterfall_rock` and the `wild_props`), in front of it
  `waterfall_sheet` with three ribbons (`M_Waterfall`, noise on UVs in metres) and five quads of spray (`M_WaterMist`). The
  ground behind it rises (`waterfall_hill_m`), so the water comes out of a hill. A stone bridge (`AddRiverBridge`) spans the river
  7 m before the wall, and a clearing keeps trees and tall shrubs off the bank strip.
- **Pyramid** (`AddPyramid`, `ruins`, `ruins_fraction`): 34 m wide, 15.5 m to the platform, on a level pad of 24 m radius
  (`FindPyramidSite` sets it before the terrain is asked for). Two fire bowls at the foot of the stairs burn at night (point lights
  that flicker with the street lamps' switch). If the river lies between, a second stone bridge leads across.
- **Cave** (`cave_tunnel`, `AddCave`): rings of rock inside the tunnel, rocks and lianas round its portals, warm lamps.
- **Single pieces** (`lap_pieces`, `FWLLapPiece`, `jungle_pieces()` in `build_maps.py`): giant tree at 0.475, jetty and boats, resting
  capybaras, parrots, toucans and a coiled snake. Share of the lap and metres to the right give the anchor (ground, road or water),
  `shift_m` moves the part from there, so all parts of one thing share a height.

River bank (`natural_bank`): `WLRiverBankCm` shifts each bank by up to 3 m, along the water lies mud (landscape layer `Sand`, which
is `brown_mud_leaves_01` here), and the ground beside the water rises to 15 cm below the road. Without `river_rail` no rail stands
there; `timber_rail` puts wooden beams where the ground falls away.

Canopy (`WLCanopy.h`): scatter layers with `overhang` hold their crown over the road. Only the trunk keeps clear of it, the wide side
of the crown turns to the road, and lianas hang from them (`liana_mesh`, dense inside `liana_section`), always 4.2 m or more above
the asphalt. `view_sections` with `view_depth_m` keep views to the right free of everything taller than 1.5 m.
`build_jungle()` leads the lap through four forests: palms and flowers at the village (0–0.08, 0.94–1), the river (0.08–0.42),
the old forest without flowers and ad boards (0.42–0.72), rock and flowers (0.72–0.94).

Colour (119.1): no green filter any more. The map's grading is neutral, `WLLook::ColorGain` leaves a trace of green
(0.94/0.98/0.91), the haze is thin and grey-green (density 0.012). The floor is earth with moss under dark leaf litter (`MI_Ground_Jungle`: the
tints are the wanted mean colour divided by the mean of the photo). `WLLook::Mist` adds a low second fog layer in the morning.
No snow falls or lies here (`WLSeason::Snow(Mode, Map)`). Leaves lie in drifts on the edges of the asphalt (`canopy_litter`).
Ground cover ends at 200 m, has 75 % of its density, and small pieces cast no shadow (`cheap_ground_cover`): the time goes into the canopy.

Life (119.4): monkeys, macaws and snakes are models (`AnimalModels` in `WLRoadLife.cpp`), without the models the old boxes. Flocks
of green parrots fly up from the verge when the rider comes, butterflies flutter around them (`WLAnimals.h`, `AddFlutter`).

The landscapes of the other worlds got a bit more
saturation in 43.3 (city 1.05, Alps, coast and villages 1.10, desert 0.98, ice 0.88) and a slight tint toward green or
warm (the ice stays cool); the leaves in autumn are a stronger orange, in winter a lighter gray.
Name, unlock tier and accent color of the built-in maps are in `WLWorlds.cpp`, those of a download world in its `world.json`; character, route, light and
color values are set by `Scripts/build_maps.py` (`environment`, `grading`). Stelvio and the Sella Ronda have their own
concepts in the private planning.
Cost of the Jungle before phase 119 (power adapter, 1600×900, start at 2.5 km, after 30 s of riding; raw logs `Saved/Perf/jungle-d3-43.2.log` and
`Saved/Perf/jungle-d4-43.5.log`): level 3 runs at 28.4 fps (GPU 32.3 ms), level 4 at 25.2 fps (GPU 36.8 ms) —
both above their target frame rate (24 and 15 fps); the game thread stays at 2.6–2.8 ms, so the denser planting
costs it nothing. The built package (`Dist/Mac/Wattlands.app`, Development, same spot, level 4, three runs from
3 Nov 2026, raw logs `Saved/Perf/packaged-jungle-43.5*.out`) reaches a median of 25.0 fps (GPU 40.8 ms);
the first (cold) run had a hitch of 99.7 ms, the two warm runs none (p99 42.6 and 45.4 ms).
The table above measures the same levels on the MacBook at 1280×720 and on battery, hence lower
values.
City: the loop is 30 km long (five times the former city), climbs about 35 m (12 m before 113.5) and has six additional routes via
`branch_start_fractions`/`branch_end_fractions`/`branch_bulges_m`; the longest route is the "Große Runde" with
two laps (over 60 km). The city is a race course (`race_course`): along the whole circuit spectators stand
on the sidewalk and an advertising banner at both edges, start and finish are marked by the start-gate arch at kilometer 0.
Two of the side paths are cross connections through the city center (negative deflection bends inward); they cross
in the middle. The intersection point is contained in both splines and is a shared node in the road network, at which
on the side-path routes one turns onto the other road with the branch key; an asphalt area covers the seam.
The two routes "Loop 5+6" and "Loop 6+5" ride exactly this switch and return over the loop.
The area extends as far as the two roads overlap (length from the crossing angle), the center line
stops before and after it, on all four approaches there is a zebra crossing, at the edges a curb, at the
four corners a traffic light each (without switching, green for the rider on both roads).
When exploring, one stays on one's road at the crossing (the branch key has no effect there).
In the inner city, `cross_streets` cross side streets with zebra crossings, traffic lights at all four corners and gaps in the
sidewalk; at both edges of each side street lies a 2 m wide walkway. They are only backdrop, one cannot turn off,
and the lights do not switch: green towards the rider, red towards the side street, the other lamps dark (113.1,
`AddTrafficLights`, glowing through `M_Neon`). Slabs, stripes and lights of all crossings are one instanced component
per material and cull distance (seven) instead of 520 single boxes. The benches along the sidewalks (`modular_street_seating_merged`)
are assembled by `merge_gltf_parts.py`: the kit file shows them exploded, so the script moves legs and arm rests to the seat.
On the left, at `plaza_fraction`, lies a
square with fountain and benches (`plaza_props`); on the pedestal in the fountain stands since 87.4 the statue `gothic_statue` (`plaza_statue`, 1.5×). On the right, at `harbor_fraction`, lies a harbor basin with quay walls, bollards and
two sailing ships (Poly Haven `dutch_ship_medium`, parameter `harbor_boats`). Between `rail_start_fraction` and `rail_end_fraction`
an elevated railway runs above the left half of the roadway, on pillars at the sidewalk.
Elevated railway and bus stops (113.4 / 113.3, models of `make_transit_models.py`, `AddElevatedRail`, `PoseTrain`, `AddBusStops`, timetable and places in
`WLTransit.h`, tests `Wattlands.Transit`): steel supports stand where the concrete ones stood (a shaft in the mouth of a side road is left out), open girders
carry one track, so that sky and train show from the road below; the concrete bed hid both. One station (`Werkviertel`) with canopy and two flights of
stairs stands where the track is straightest in the middle third. One train of three cars shuttles between the buffer stops at 43 km/h and waits
20 s at each end and at the station, about 12 minutes for the round trip. Its place follows from the time alone; it is posed only while the rider is
within 1 km and hidden beyond. Windows and light strips glow at night (`transit_materials`), no lights, no sound (none of ours is a train). Cost: four
instanced components (148 supports of 2,900, about as many spans of 5,500 triangles, one station of 12,600) and three car meshes in place of about 1,200 components.
Knobs: `SpeedCm`, `DwellS`, `TRAIN_WINDOW_GLOW`. Bus stops: `bus_stop_every_m` (1.5 km) gives about 19 shelters on the right behind the sidewalk (one
component, 9,400 triangles each); every stop moves up to 250 m to keep off tunnel, finish, cross streets, side roads, gates, harbour and roadworks. Two or
three of the standing figures wait there; crowd, race boards and parked cars leave a gap (`NearTransit`). Logs `WL elevated rail:` and `WL bus stops:`.
Colours and textures (`SKIN`) come from the Poly Haven textures already there. After a change: the Blender script, `import_assets.py`, `setup_materials.py`, map rebuild.
Houses (87.1): real townhouses from the Poly Haven facade kits (seven apartment blocks, three brick factories, `make_city_buildings.py`); the
glass towers are cubes with ambientCG facades. Where they stand is the matter of the districts:
Districts and closed rows of the City (113.2, `scatter_layers` of `build_city()`): 0-0.12 financial district (glass towers in the first row, 17 m from
the middle of the road), 0.12-0.27 old town (brick and plaster), 0.27-0.33 plaza, 0.33-0.5 boulevard (light plaster, fronts at 21 m, two rows of trees), 0.5-0.62 park,
0.62-0.74 works (brick factories, 3 m yards, crates), 0.74-0.95 residential (coloured houses, 5 m gaps, front gardens), 0.95-1.0 finish.
`house_row()` sets a layer to `closed_row`: `Scatter` puts house beside house by the real width of both (`WLHouseRow.h`, along the front line, so bends
neither overlap nor gape), the front (+Y) to the road, never the same model twice in a row. Side roads, cross streets, plaza, basin and tunnel
pause the row; keep-outs centred in front of the fronts (crowd, boards) do not. The second row is thin, it shows only through the gaps.
Computed for the lap: 3,900 houses and towers as before (first row 2,800 instead of 1,790, second and third row 1,110 instead of 2,130) and 1.58 instead of
1.50 billion source triangles (Nanite). Knobs: `gap` of `house_row`, the spacing of the second-row layers. `keep_out` lets an avenue tree keep only
its trunk clear of crowd and boards. A change needs a map rebuild.
Colours of the City (113.1, all in `setup_materials.py`, no map rebuild): `MI_Ground_City` tints its three straw and beige photos to
grey paving, green lawn and grey-green slopes. The seven apartment blocks share five plaster colours (`CITY_PLASTER`: cream, sage, light grey,
brick red, slate blue), the texture `painted_plaster_wall` times `BaseColorFactor` on the kit's 3 m unwrap; frames, doors and crown
have texture sheets of their own and stay dark. At night each window of the blocks is dark, warm or cool (`M_WindowGlow`, a hash of module, storey and house,
no texture; brightness `WINDOW_GLOW`). `share_kit_textures()` points the ten blocks at the textures of the two kit imports and
deletes their copies (about 245 MB); after a new import of the blocks, run `setup_materials.py` again, as always.
The road-damage decal is tinted to worn asphalt (`DECAL_TINT`, in every world).
Shops, roofs and fire escapes of the City (113.3, `make_city_buildings.py`): eight blocks exist a second time as `city_…_shops_merged`, the front rows
from 0.12 to 0.5 and from 0.95 on use them. `"shops"` in `BLOCKS` lists the street front from left to right: shop windows, recessed doors,
shutters (two with graffiti), a name sign, frame colour, awning, and the house's own door at ground level. All pictures and
surfaces lie in one atlas (`make_shop_signs.py`, `RawAssets/Ads/city_shops.png`, 4096 px, layout `TILES`); `setup_materials.py` puts it on
the slots `city_shop_sheet` and `city_shop_glass`. The shop windows are pictures on `M_WindowGlow` (`SHOP_GLOW`) and light up by module like the flats.
Every block has a roof of slabs (`CITY_ROOF`, `asphalt_02`) with stair heads, cooling units, chimneys or water tanks (`"roof"`), the brick blocks carry fire
escapes on front and back, the shop blocks on the back. Awnings and fire escapes reach 1.08 m out on both sides, so the pivot stays in the middle; `wall_inset`
of `house_row()` tells `AddWallArt` where the wall behind them is, and its boards hang at 5.35 m now, over the signs.
`flatten()` takes the grid out of the plain walls (every vertex whose removal changes no plane, outline, normal or texture place): `city_apartments_d` 1.07 million →
113,000 triangles, `_f` 1.15 million → 125,000, the others keep between a twelfth and two fifths. Cost: no more houses, eight more instanced components,
2,000 to 5,000 triangles per shop front, one texture, no light. Knob: the lists `centre`, `old_town` and `boulevard` in `build_city()` (the names without
`_shops` are the plain blocks). After a change: run both scripts, `import_assets.py`, `setup_materials.py`; new lists need a map rebuild.
Ground of the City (113.2): `lawn_section` (the park, 0.5 to 0.62) makes `BakeLandscape` paint a layer `Lawn`
(`WLMeadow::LawnWeight`): 1 in the park up to 350 m beside the road, 0 in the `paved_sections` up to 60 m, 0.25 elsewhere. `M_Ground`
reads it only with the static switch `LawnLayer` (City), where it replaces `BAmount`; no extra ground texture is sampled. So the slabs
from the kerb to the houses are the landscape itself: no second surface that could flicker or cover a side road. The sidewalk ribbon and those of
the cross streets carry the same slabs (`M_City_Slabs`, `sidewalk_material`), joints along the kerb (`PAVING_UV`). The meadow ring grows
only in the park, in the colour of the lawn (`BTint`), and is hidden elsewhere; knobs: `WLMeadow::RadiusM`, `-wlnomeadow` to measure.
A change of the sections needs a map rebuild.
Harbour of the City (113.2, `AddHarbor` and `AddHarborQuay`): it moved from 0.8 to 0.59 (km 18.1), so the Hafen-Sprint passes it. The road falls
14 cm over the 180 m round the basin and the ground is flat up to 82 m from its middle. The log line `WL harbor:` names the distance to the
tunnel (1.1 km) and to the nearest side path (1.9 km). The quay has the slabs of the sidewalk from the kerb to the water, a coping, railing,
bollards, lamps, benches, lifebuoys, crates, a café (kiosk of cubes, tables of the plaza) and 39 containers on the far side. The models come from
`harbor_props`, found by name. All cubes are one instanced component per material (`WL harbor quay:`, about 11). Knobs: `Heights` in
`AddHarborQuay` (containers), `harbor_props`. The ships now lie along the road; before, both lay across it, the first one through the quay wall.
A move needs a map rebuild, because the basin is dug into the landscape.
Landmarks of the City (113.4, `AddCityLandmarks`, models from `make_landmarks.py` in `/Game/City/Landmarks`): a stepped tower with a spire, 400 m, at km 1.7
right of the road; a big wheel (54 m, 20 cabins) beside the promenade at km 18.0; a brick water tower (41 m) in the works district at km 19.9. `tower_site`,
`wheel_site` and `water_tower_site` in `build_city()` give fraction of the lap and metres to the right of the road. Each registers its keep-out before crowd
and scatter; the log lines `WL landmark …` name the clearance to road edge, side path, harbour and tunnel. The wheel turns in four minutes (`WheelTurnS`,
`PoseWheel`): one component plus one instanced one for the cabins, only while the rider is within 1.5 km. Cost: 22,000 triangles in all, no texture,
no light; at night the bulbs glow with `MPC_Night` (`LANDMARK_GLOW`). Brick and stone are the material instances of the city blocks.
Tower types (113.4, `CITY_TOWERS` in `setup_materials.py`): next to the three glass cubes four stepped shapes that fill the same 1 m cube, so
`Scatter` and `M_Facade` treat them alike: three tiers in brick or grey stone, a podium with two slabs in glass or dark brick. The number of towers is unchanged; four
more components. `M_Facade` has four new parameters whose defaults leave Neon and the Sella as they were: `Shift`, `PaneW` and `PaneH` lay the
night glow onto the windows of the photo, `LightMix` 1 lights every window on its own (dark, peach, cool). A move or another list needs a map rebuild.
Light colours in `build_maps.py`: `unreal.Color` takes positional values as b, g, r, a (the memory order of `FColor`); name the channels
(`r=`, `g=`, `b=`). Fixed for the City in 113.2, the other worlds still have red and blue swapped (finding G2).
Lights on the bikes (126, `WLBikeLight.h`, `WLBikeLamps.cpp`, tests `Wattlands.Bike.Light` and `Wattlands.Bike.Shade`): every rider has a front and a rear lamp
that come on by themselves in the dark; in the light the whole lamp is hidden (user decision 26.12.2026). Dark is night, a roof (`IsUnderRoof`, at once) or continuous
shade: four of five points from 10 m behind to 10 m ahead of the bike must lie in the shade, so a single tree switches nothing. The brightness follows sun and
weather (`WLDayNight::CurrentDay`, `WLWeather::SunDim`, `SkyGain`); rain or clouds alone are bright enough. On after 0.3 s (2 s when they
just went out), off after 4 s of light, faded.
Only the own bike throws light, a beam (with shadows from detail level High) and a weak red one backwards; the lenses of all others just glow. Log `WL bike light: on (shade) at … km`.
Shade (`WLShade.h`, `WLRoadShade.cpp`): nothing the road builds has a collision, so at the end of `Build()` the hulls of trees (ellipsoid) and buildings (box) go into a
grid of 32 m cells, and a ray towards the sun is tested against them (8 m of crown on its way make shade, a wall does at once); a line trace against the landscape finds the mountains. Log `WL shade: … casters`.
On the Coast these are 500,000 hulls in 0.1 s, a look costs 1 to 7 µs. Left out: ground cover, moving things, ribbons and backdrops.
The two lamps are models of their own (`make_bike_models.py --lamps`), their place on each bike comes from `bike_contacts.lamps()` through `WLBikeContacts.h`.

Night of the City (113.4, `lamp_lights` of `build_city()`): eight point lights without shadows (`WLStreetLights.h`, test
`Wattlands.City.StreetLights`) stand in the street lamps nearest to the rider, up to 70 m ahead and 18 m behind, chosen four times a second. A
light changes its lamp only while it is dark and fades over 0.8 s, so none pops or jumps. Strength follows the same night level as the windows
(`WLDayNight::CurrentNight`); off by day and at detail Low (0). The lamps are found by name among the scatter instances and the quay props (`LightLamps`) (`street_lamp…`), the bulb by the
mesh bounds; other lamp models need that name. The lantern panes glow by `MI_LampPane` in the same colour (they are opaque and hid the bulb).
Log `WL lamp lights: 8 lights for N lamps`. Knobs: `PoolSize`, `Candela`, `RadiusCm`, `LAMP_PANE_GLOW`; `-wlnolamps` to measure. The wall lanterns `street_lamp_02`, which
stood on the pavement without a post, are gone; one lamp every 20 m instead.
Scenes (113.3, `crowd_scenes` of `build_city()`): at seven places on plaza and boulevard eight people do something of their own in place of the row of
spectators: four dance, two clap, two take pictures at the kerb (`WLCrowd::Scene`, test `Wattlands.Crowd.Scene`). They keep their loop when
the rider passes (`bKeepLoop`), from the same pool of 48 animated figures. Each stands half way between two race boards; a blocked place moves to the other
side or up to 100 m on. Log `WL scenes: … placed, km …`. No seated guests: the figures have no sitting pose. Both need a map rebuild.
At `tunnel_fraction` (0.55) the road disappears for 120 m into a tunnel in a cutting in the park.
The Stadtberg (113.5, `climb_height_m`, `climb_radius_m`, `climb_top_fraction` of `build_city()`, test `Wattlands.Road.ClimbHill`): one round hill of 25 m,
radius 1,300 m, its top on point 243 of the 300 spline points in the residential district. `BuildSpline` lifts the points (X and Y stay),
`TerrainHeight` adds the same `ClimbCm` to the natural ground, so the road stands on a hill and not on a dam, and bake, houses and
scatter follow. The profile is a smooth step: no kink in the grade. Computed from the seed: the segment runs from km 23.6 to 24.9 (0.77 to 0.811), gains 25.2 m in
1,257 m, 2.0 % on average and 2.9 % at most; the descent stays under 2.8 % and ends at km 26.2 (0.854). Before 0.76 and after 0.86 every height is as before, also both ends
of all six side paths. The next one leaves 1,542 m from the top; radius + 232 m (flat strip and blend band) has to stay below that. Everything
placed by fraction of the lap shifts by up to half a metre along the road, because the lap became 55 cm longer. Houses stand level at their lowest corner,
so on the steepest part the uphill end is 63 cm in the ground for the widest front (21.7 m). A change needs a map rebuild
(online, game and server have to agree on it).
Living world (`WLRoadLife.cpp`):
- Spectators stand in groups on the verge where the road climbs at least `spectator_grade_pct` over 50 m (jungle 2.5 %,
  Alps 6 %). They only stand on the side without a guard rail. Since 42.2 the figures are the street figures from
  phase 42.1 (`/Game/People`, `Scripts/make_people_models.py`): male and female in six poses — standing,
  waving, cheering, walking, holding a sign in front of the chest or (96.3) above the head —, one HISM per figure and pose. The pose follows the occasion: in a race
  (`race_course`) two thirds cheer, on a climb a third wave, otherwise they stand; walking happens on the
  sidewalks. The near file carries the far one as its first level of detail, but the import builds the meshes as Nanite:
  only where Nanite does not render does the engine pick that level by screen size.
  Every slot (skin, shirt, trousers, shoes, hair, eye, iris, cap) is tinted; the iris keeps its
  base color, otherwise the faces would look like masks. The cap slot carries the three headgear variants, one is
  drawn per instance — the spectators can be told apart by their heads even without a close-up.
  Skin and cloth carry the rider's textures (pores and weave, `M_PersonSkin` and `M_PersonCloth`),
  on top of that a random brightness per instance of 0.85–1.15 scatters against clones.
  If a figure is missing (import did not run), the eight frozen poses by Quaternius
  ("Posed Background Characters", CC0, `Scripts/fetch_assets.py` and `import_assets.py`) stand in instead, with flat colors
  from `M_Spectator`; the log names the missing file.
  Many bounce (`M_Spectator`, `M_PersonSkin`, `M_PersonCloth`, `M_PersonAtlas` and `M_PersonHair`, World Position Offset up
  to 60 m), since 110.2 by 2–6 cm for about half of every 7 s instead of 10–30 cm without a pause, and all but the walkers and
  sign holders shift their weight by up to 2.5 cm at the head; shadows do not follow this. Every sixth group waves a flag. In about half of the standing groups two
  neighbors turn to each other and talk (talk loop); anyone holding a sign stays out of it. Since 46.4
  these figures hold their card with the inscription in both hands in front of the chest (hold pose, without
  a post); only the frozen replacement figures still put it on a post. Since 96.3 there are more
  and colorful signs: besides the old, drawn signs (one group slot per 500 m), in every group one member holds a sign
  with a probability of 6 % per liveliness level on the climb, 2.5 % on the circuit, with two members at half the chance from three
  people up (`WLCrowd::SignMembers` from the group's hash, without a draw from the random stream —
  layout, flags and all other numbers in the log stay the same). Half hold their sign in front of the chest, the
  other half above the head (`WLCrowd::SignKind`, pose and loop `signup`: raise within 0.6 s, pump about three
  times, lower again; its first frame is the hold pose, as with `hold`). The card is 62 × 44 cm and
  shows a tile from `RawAssets/Ads/placards.png` (`Scripts/make_placards.py`, 4 × 4 tiles: ALLEZ!, HOPP
  HOPP!, FORZA!, VAMOS!, GIB GAS!, WEITER SO!, KETTE RECHTS!, ATTACKE!, WATT! with a lightning bolt, BERG! with an arrow,
  SPRINT! with a finish flag, heart, star, smiley, polka dots of the climber's jersey, !!!) via `M_Placard` with the parameters
  `TileX`/`TileY` (16 instances). The slogans are part of the world like the place names and stay German.
  `M_Placard` reads the tile from the local position instead of the cube UVs, so the print stands upright and unmirrored
  on both large sides. If the material is missing, the light card with a line of text remains (log
  `WL spectators: M_Placard missing…`). If a sign holder stands in the animated vicinity of the rider, its
  card follows the grip points `ik_grip_l/r` every frame (`WLCrowd::CardPose`), otherwise it hangs on the measured
  grip points of the baked pose (script output `WL people grip …` of the near level, per figure in `CardGrips` in
  `WLRoadLife.cpp`; after a rebuild with different arms, update it there and rebuild Sella: `build_maps.py` reads the table for the snacks and
  cameras on the pass squares). The
  raised card is held by the hands at its lower part: above a grip height of 1.48 m its middle rises gently up to
  14 cm above the hands (`WLCrowd::CardLift`), so it stands above the head instead of in front of the face.
  The cards cast no shadow and disappear beyond 120 m. The log names `… placards (n raised, n chest)` and
  `WL placards: first at … km` (the first eight, for aiming with `-wlstartkm`). On the city circuit
  the groups also stand, they are the only spectators there, and they get pairs too.
  In the built package (`Dist/Mac/Wattlands.app`, detail 4, 250 W, 200 riders, six runs each from
  3 Nov 2026, raw logs `Saved/Perf/packaged-{city,alps}-{field,free}-42.3*.out`) the city needs 25.8 ms GPU,
  the Alps 30.9 ms; the measurement run is capped at 30 fps, below that the GPU time counts. The difference
  made by the figures themselves is measured by scenario A in the editor: 22.00 ms game before 42.2, 21.80 ms after.
- With `race_course` there is no climb: a group of three to six people can stand every 12 m, every twentieth with a flag.
  Since 113.1 the crowd has a rhythm (`WLCrowd::Density`, test `Wattlands.Crowd.Density`): 1.4 times the people from 800 m before
  to 300 m behind the finish line, 300 m either way of the plaza and along every sprint and climb segment, every third
  slot in between, 200 m of transition. The peaks follow `segments` and `plaza_fraction` of `build_city()`. In sum fewer people
  than before.
  In addition, every 24 m a 5 m long advertising banner hangs on both sides (board on two posts). Since 113.1 it is printed:
  `RawAssets/Ads/race_boards.png` (`Scripts/make_race_boards.py`, 2 × 4 tiles: the logo and six invented sponsors in navy,
  orange, white and petrol) via `M_RaceBoard` with `TileX`/`TileY`, one HISM per tile; the UVs come from the local position, so the
  print is upright and unmirrored from both sides. Without the material the boards stay plain (log `WL race banners: M_RaceBoard missing…`).
- Finish of the City (113.1, `WLCrowd::InFinish`: last 800 m, first 300 m): crowd barriers with the same printed cloth on both
  kerbs, built from cubes in `AddRaceBanners`, open at side roads; every fourth group waves a flag; no parked cars. Log
  `WL race banners: … boards at … km, … barriers at the finish`.
- No yellow in car paints, flags, shirts and placards of any world (113.1): petrol instead. The taxi's livery is repainted by
  `make_sketchfab_cars.py` (`repaint_taxi`, `white_roof_sign`), the arch of the draft power-up is orange-red (`WLPowerUp::Color`).
- Wattlands advertising boards stand in every world every 320 m on both sides (5 × 2.5 m on two posts, turned 25° to
  the road): logo, lettering and slogan come from a shared texture (`RawAssets/Ads/wattlands_ad.png`,
  drawn by `Scripts/make_ads.py`), so that not every board renders text. Not in front of a closed row of houses and not at
  the harbour quay (113.2): in the City only the park has them. One HISM per material, no shadow.
- Pedestrians stand on the city sidewalk: 25 m grid, on each side every second spot occupied (avg. 50 m), each time
  one to three people in the outer third of the sidewalk — the same figures, but in the two walking poses and without
  bouncing. Since 46.3 they really walk: the animated figure near the rider walks in the direction of travel (54.2)
  a distance of 7.2 m in eight seconds with a slight lateral sway (0.3 m, `WLCrowd::WalkPose`) and shrinks the
  path to a point where the figure pump gives the spot back, so that the baked pose takes over at the same place
  and in the same viewing direction. Since 87.10 the path only starts when the pump takes over the spot,
  and in its middle, where the baked pose stands; before that a shared clock ran, and entire groups
  shrank away at the end of their path and grew out of the sidewalk at the start. Now a group walks 3 m
  (about 3.4 s) to just before the end of its path, stops there and chats (loop "talk") until
  the pump gives the spot back; no figure is faded out any more.
  The standing spectators of the city stand close to the curb for this, so the walkers do not walk through them.
  On the sidewalks of the side streets three pedestrians stand per side, at the corners a few wait at the
  crosswalk over the main street (without a walking path there, they would otherwise end up in the intersection mouth). At the roadside of the
  city (from 12 m road width) there is a parking space every 11 m, a good three fifths of them occupied (about 3,500 vehicles, `sidewalks`),
  on the right in the direction of travel, on the left against it, every fifth a delivery van; one HISM per model since 113.4, the paint is instance data (`M_CarPaint`): 9 components with 45 mesh sections instead of up to 89 with 445, in the same eleven colours; log `WL parked cars: … in 9 components` (more: the material is missing, run `setup_materials.py`). The vehicles
  are real models from rgsdev's "Free Low Poly Vehicles Pack" (CC0, 1,380–1,750 triangles each): sedan, compact
  car, SUV, sports car, pickup, muscle car, taxi and police car, plus delivery van (5.0 m) and bus (11.6 m).
  The paint varies between eleven colors (mostly white, black, silver, gray), taxi (petrol) and police keep their colors.
  All surfaces get an `M_Color` according to the name of their material slot (`Paint`, `Window`, `Headlight`, …), because
  the imported glTF materials do not run on Nanite and instance meshes.
  Since 87.9 the Sketchfab set drives instead (log `WL vehicles: Sketchfab set, 9 atlas textures`) when all meshes
  and atlases are imported: Ace '11, Asti Stradale '89, Compact '07, Fairheaven SW '84, Kiri '10, Shvan '92, Urban '10
  and the taxi Illinois '90 (11,000–18,000 triangles, Nanite), the transporter LCT 3000 '07 (5.9 m) as delivery van, the bus
  stays from rgsdev. Slots `Atlas_<texture>` get a white `M_Color` with `/Game/Vehicles/Textures/<texture>`, so the taxi
  keeps its own livery. If a part is missing, the whole rgsdev set drives (`WL vehicles: Sketchfab cars incomplete …`).
- `bird_flocks` bird flocks circle 35–60 m high, on the coast white gulls (`bird_color`).
- `animal_set` puts animals on fixed paths (`WLAnimals.h`, made of boxes): in the jungle (1) monkey troops
  running in a circle at the edge, macaw pairs 7–10 m above the road, snakes and single monkeys crossing the road;
  in the desert (2) caravans of three to five camels on a 60 × 30 m loop away from the road and
  monitor lizards crossing the road. Whoever crosses stays beside the asphalt as long as the rider is closer than 60 m, and
  hurries from the carriageway to the nearer edge if it happens to be on it; herds keep a fixed distance on their loop.
  Trees and bushes keep their distance from the paths.
- On the side streets of the city four vehicles drive per direction of travel, evenly spread over the 120 m loop: mostly
  cars, every fifth a delivery van, every tenth a bus. If the rider is closer than 50 m, they wait before the main street
  (bumper 2.3 m before its edge), the ones behind queue up at 2 m distance (`WLTraffic.h`); so no vehicle drives
  into another. Pedestrians only stand on sidewalks, parked vehicles at the edge of the main street.
Water (`M_Water`) uses Single Layer Water: reflection (with Lumen of the trees too), refraction and turbidity by depth.
16 computed waves without a texture, faded out in the distance. Foam forms in shallow spots at the shore.
Parameters for lake and sea: `WaveScale` (wavelength), `WaveStrength`, `Flow` (drift in a fixed world direction, m/s; rivers 0), `FoamDepthM`, `BaseRoughness` (roughness of the open water; sea 0.30, rivers 0.15, ponds 0.2), `Scattering`/`Absorption`
(color and turbidity per centimeter of depth, as the Single Layer Water output module computes it); `RiverColor` and `RiverAbsorption` set them per route, per metre since 109.3. `Current` > 0 makes it a river.
Sea only: `Swell` (1 = long swell, wind patches, ripple and weed fields, rivers 0), see "Sea from afar (109.1)".
Forest trail (`branch_trail`): The side path becomes a 4 m wide dirt track (`M_Trail`), without markings and flush with the terrain.
Every edge of the network has a width and a surface; the bike uses the rolling resistance of the surface (gravel) and the track width of the edge.
Shoulder: The 4 m wide band beside the asphalt (2 m on each side, 8 cm lower) carries in the six
landscape worlds the texture of its foreground — sand in the desert (`M_Shoulder_Sand`), snow in the ice world
(`M_Shoulder_Snow`), meadow in the villages (`M_Shoulder_Grass`), green grass on the coast
(`M_Shoulder_Coast`, 105.4), scree in the Alps (`M_Shoulder_Alps`) and forest floor with leaf litter in the jungle
(`M_Shoulder_Jungle`). `WLRoad.cpp` picks the tile by the map name; where the sidewalk covers the edge
(city, Neon) or the cover plate lies (space station), it stays with the plain gravel gray. In winter
`MPC_Season` lays snow over it as on the terrain; not in Ice, whose verge is snow already (118.1), and not on the coast, which
has no winter snow at all (118: `WLSeason::Snow`), because its ground knows sand instead of snow.
The outer edge of the strip is not a straight line (98.9): the strip material is masked and fades its
edge out over world noise: the outer 0 to 1.1 m are missing (`EdgeWobbleM`), it is fully opaque after another 1.5 m
(`EdgeFadeM`, 0.6/0.8 before 106.3), bulges roughly every 4 m; the side faces of the 7 cm step are dropped, and the strip no longer casts a
shadow. `ShoulderWidthM` sets `AWLRoad::ShoulderMaterial` from the road width; in `RVT_Ground` the
strip only writes where it is visible (`RVT_Height` has no opacity and keeps its top edge, 7 cm above the terrain).

**The tarmac edge is frayed since 106.3** (user: "the border between tarmac and landscape is too angular").
A 0.42 m band of the shoulder texture per side (0.9 m until 112.1) lies 4 mm above the asphalt edge and ends exactly on it; it is solid
at the asphalt edge and dissolves inward toward the road centre over a wobbling dither (`EdgeSide` = ±1 makes
`M_Shoulder_*` fade one side only, the shoulder itself keeps both), so grass and tarmac interlock instead of meeting
on the ribbon's straight cut. (The first build had the fade on the outer side, solid on the road: user, 19.12.2026,
"the frayed shoulder strip is the wrong way round"; fixed by passing `-Band` as `EdgeSide`.) It is built with
the shoulder's runs: not on bridge decks, and not near a node where another road meets (`WLJunctionSpots` — the mouth
would get grass on its tarmac). On a network edge marked as a bridge the deck is limited to its water runs
(`WLOnBridgeWater`, 106.22): shoulder and fringe stop at the abutment, since the 4 m ground strip and the frayed verge
would otherwise lie over the water beside the deck (user report 20.12.2026: "the transition to the terrain sticks out
of the bridge"). The white edge line lies 0.5 m inside the asphalt edge, clear of the band (112.1; before at 0.3 m,
with verge on both sides of it).
City, Neon and the station have no verge texture, only the plain fallback colour, so they get no fringe (a brown
band on the tarmac would read as paint); the two material instances are made once per build.
`AWLRoad::DistanceToLapCm` measures a side path's distance to the lap alone — `FindNearest` answers for every edge in a
network since 104.4, which had left the network's side paths without a shoulder (their 51.4 junction test read 0).
Soft section: sand (`M_Trail_Sand`), snow (`M_Trail_Snow`), meadow (`M_Trail_Grass`) and in the ice world the
ice sheet itself (`M_Trail_Ice`) lie as a 7 m wide
band 1.5 cm above the road and cover markings and surface. Tire tracks (`M_Track`) are unlit and translucent;
their opacity comes as an instance data value (0–1) from the fading.

**The Stelvio and the Sella since phase 122.** Tables `STELVIO_*` and `SELLA_*` in `build_maps.py`; `place_pass()` takes the table set of
one world. Kilometres are those of the recorded track; on the Stelvio they count up to the pass (24.843), the lap is twice that. Side +1 is the
right of the rider, on the way up.

- *Real ground* (`WLRelief.h`): `relief_dm` holds heights in decimetres on a 20 m grid (`relief_columns`, `relief_origin_m`, `relief_step_m`), cut by
  `dem.relief_grid()` from the Terrarium tiles. `TerrainHeight` takes them as the natural ground plus a smoothed correction towards the road,
  gone about 400 m from it (at most about 16 m there), so the road keeps its heights and the kilometres, segments and best times stay valid. Between
  `relief_sink_from_m` (250) and `relief_sink_to_m` (450) the ground sinks by 40 m under the backdrop, which comes up in the same band
  (`make_sella_models.SINK_M`: change both). With `relief_fade_m` the grid is a patch that fades out into the old ground inside its edges.
  Log line `WL relief:`. The whole Stelvio stands on it: before, 57 to 70 % of the roadside fell away on both sides, now 1 % at most.
  Test `Wattlands.Road.Relief`.
- *Test piece on the Sella*: `WL_HILLSIDE_TEST=1 WL_MAPS=Sella ./Scripts/build_all.sh` (or the variable before the editor call of `build_maps.py`)
  lays 2 km of the Pordoi climb, km 40.5 to 42.5, on the real hillside, with `sella_backdrop_near_test` instead of `sella_backdrop_near`. Without
  the variable the map keeps the old ground; build it again without it after the pictures. The user
  saw the comparison on 26 Dec 2026 and keeps the old ground for now.
- *Road bed* (`WLRoadBed.h`): the landscape of the passes is a net of 4 m triangles. On a steep slope the grid point beside the verge lies
  metres above the road, and the triangle from there to the shelf cut through the asphalt (Stelvio km 13.5, Sella km 41.1). Now the corners
  of every triangle that reaches under the asphalt or the flat verge take their height from the road; where two legs share a triangle the
  lower one wins. `TerrainHeight` answers inside these triangles with the baked height itself, so people, rails and trees stand on what is
  drawn. Between two legs the shelf height passes from one to the other (`LegHeight`) instead of jumping at the middle. A recorded course
  without a relief (the Sella) only gets the grid points lowered that came over the road; every other world has no bed. Where the ground
  under the outer edge of the shoulder is more than 40 cm below the road (without a relief 1 m), `AddSupportWalls` stands a stone wall there. The bake measures the result: `WL ground over road:
  N of M samples` (a warning when N > 0) and `WL ground under road edge:`. It measures LOD 0 only: far
  legs are drawn with coarser triangles, which may still cover the road. Before the bed the model gave 72 samples over the Stelvio
  (540 cm at worst) and 9 over the Sella (43 cm); the bakes of 26 Dec 2026 say 0 of 37,401 and 0 of 74,676. Edges more than 1 m above the ground: Stelvio
  121 of 24,934, Sella 4 of 49,784, all with a wall. Tests `Wattlands.Road.RoadBed`.
- *Game thread of long courses*: a pass has 12 400 network edges of 4 m. The minimap drew each as a line of its own and the gradient strips,
  the map marks and every bike walked the whole list for a length or a place: 12 to 14 ms per frame, linear in the edges; now 4 to 5 ms on both passes. The map now joins
  edges on one spline into one line, `FWLRouteTable` holds the lengths and starts of the edges (binary search).
- *Level pads* (`level_pads`, `FWLLevelPad`): level ground under a house, an apron or a car park, footprint plus margin, 6 m of transition,
  at the height of the road beside it or (`ground_height`) of the meadow. Log line `WL level pads:`, test `Wattlands.Road.LevelPad`.
- *Backdrops*: `stelvio_backdrop(_near)` with the Ortler (3,838 m in the model, 3,905 m in reality) and, on the Sella, `sella_backdrop_rock_1/2`:
  Sella group and Sassolungo on a 10 m grid with ledges and steep walls, because the 30 m data round them off. All of them stand at the origin.
- *Signs*: a hairpin sign has a second line (`FWLHairpin.detail`, the height in m); the Stelvio counts 48 to 1, each climb of the Sella down to 1
  (`gpx_route.climb_numbers`). Out and back, signs, arrows and boards stand for both directions. The HUD tells every bend of a climb ("Kehre 12 von
  48 · noch 480 hm", `WLHairpins.h`). `sticker_material` puts club stickers on every third panel. `stone_edge_from_fraction` (Stelvio km 13)
  turns rails into stone parapets, steel stays above a drop of 12 m. On a real hillside the low retaining walls stand only within 60 m of a bend.
- *Life*: `spectator_peaks` gathers the crowd on the last kilometres; `cable_lines` with `cabin_mesh` runs six cabins per cable (log line
  `WL lift cabins:`; the second cable is given backwards); `stream_spots` are places where the brook is heard. The Sella has the car-free day:
  a banner into each place, a food stop on every pass. Cattle come from the Quaternius pack; built sheep, goats and dog are gone.
- *Ground*: `MI_Ground_Stelvio` and `MI_Ground_Sella` use `HighGround` (scree from `HighStartM` on) and `BareRock`; snow begins at 2,650 m
  and 2,900 m, the minimaps use the same lines. `M_Rock_Pale` greys the rock scans; the material belongs to the mesh in the whole world, so
  every layer of a mesh must name it.
- *House materials* (`pass_house_materials()`): plaster, wood, shingle and stone textures on the South Tyrolean houses; the village of the Alps
  uses the same meshes and gets them too.

**Guard rails and hairpin signs (112.2, 112.3; since 120.1 the rail is the W-beam model `guard_rail` of `make_street_clutter.py`, a piece every 4 m in one instanced component, ribbon and cube posts only without the asset).** A lap world gets a guard rail along the river and where the ground
20 m beside the asphalt lies more than 4 m below the road, as a mean over 80 m, or more than 8 m at the spot itself
(`WLRailNeeded`, the drop that also gets the Sella's parapet); inside a place (`manhole_sections`: the Villages and,
since 112.4/122, the four places and the pass squares of the Sella, and Prad, Trafoi and the pass of the Stelvio) there is no rail, no
stone wall and no advertising board. Until 112.2 a drop of 2 m at 40 m was enough, a slope of 1:20, and rails ran between the road and the
doors of the villages. The signs and arrows of a pass stand on the outside of the bend as it turns in the game: the
route files record the turn on the map (X east, Y north), the game's Y axis points the other way and mirrors the
course, so `WLHairpinTurn` flips it. `Wattlands.Road.Shape` compares all 139 hairpins of the two routes with the
spline.

Screenshot without clicking: `UnrealEditor Wattlands.uproject /Game/Maps/City -game -DisablePython -wlwatts=250 -wlstartkm=2 -wlshot=15 -wldetail=4`
(ends up in `Saved/Screenshots/MacEditor`).

| Developer option | Effect |
|---|---|
| `-wlwatts=250` | fixed power |
| `-wlstartkm=2` | jump to km N of the chosen route (without `-wlroute` that is the loop); not to be confused with the chosen start point of the route page |
| `-wlspeed=3.5` | speed in m/s right after the start jump — the jump alone starts at 9 m/s when power is set, too fast for a clip that is supposed to show a U-turn (turning around needs about 13 km/h or less); log line `WL Dev: start speed …` |
| `-wlsteer` | steer by hand like the menu row "Steering: By hand", without changing the profile (phase 86; model, edge, turning around, branches and what follows the direction of travel in the section "Steering by hand" below the key bindings). Log lines `WL steer: kerb right at 55.1 km/h (the edge takes 84 km/h)`, `WL steer: riding backwards, back onto edge N`, `WL steer: dead end`. The profile's "By hand" does not apply in `-wlshot` runs, so that `check.sh` stays the same |
| `-wlturn=8,110` | Only with self-steering: an autopilot keeps the right lane and turns around at the given seconds (swings out to the edge beforehand), for runs with no hand on the handlebars (86.3) |
| `-wlnocars` | empty road: cross traffic and parked cars are dropped, pedestrians, birds and animals remain. The U-turn clip of the demo video turns on a clear road this way instead of through the cars (only City 14 m, Neon 12 m and Space Station 10 m are wide enough for the turn) |
| `-wlshot=15` | screenshot after 15 s, quit 2 s later. The log gets `WL fps …` with frame rate and game/render/RHI/GPU time of the last 5 s |
| `-wlshots=0.5` | route video: rides the chosen route once and saves a frame with HUD every 0.5 s of ride time; ends with the lap, the loading screen is skipped. `Scripts/make_route_video.sh` assembles the frames into the film. A `-wlroute` that does not exist in the world aborts the run |
| `-wlshotsm=5` | like `-wlshots`, but one frame every 5 m of distance ridden; wins if both are set |
| `-wlmoviedir=<folder>` | target folder of the frames from `-wlshots`/`-wlshotsm` (default `Saved/Video`, is created) |
| `-wlframes` | every frame with HUD as a screenshot, also in the menu and with the world paused — for the demo video (`Scripts/make_demo_video.sh`) |
| `-wlprofile` | additionally `ProfileGPU` at the screenshot: GPU time per render pass into the log |
| `-wldetail=0..4` | force the detail level |
| `-wlriders=N` | N riders (up to 200) line up 10 m apart in front of the player on the loop, for measuring many riders; not together with `-wlrace`, `-wlgroup` or `-wlstartkm`. With `-wlshot` the log additionally gets `WL scene: … rider draw calls, … rider triangles` |
| `-wloncoming=8` | number of oncoming riders on the other lane (default 8, up to 200), distributed over the descents first; `0` turns them off, e.g. for clean measurements. Race, group ride and `-wlriders` bring their own field and have none |
| `-wlrace` | start the race directly (for screenshots) |
| `-wlracebots=N` | number of race bots instead of the one from the profile (for screenshots of a full field) |
| `-wlracedist=km` | race length in km instead of one lap (for screenshots) |
| `-wlgroup` | start the group ride directly (for screenshots) |
| `-wlarm=3000` | camera far back and steep, for overview pictures |
| `-wlarmyaw=90` | rotate the camera around the rider, e.g. to the side (with `-wlarm=300`) |
| `-wlarmpitch=-8` | tilt the camera, 0 is horizontal (with `-wlarmyaw=90` for close-ups of the wheels) |
| `-wlaim=58` | move the pivot of the camera arm forward, in cm from the bottom bracket (58 = front axle) |
| `-wlaimz=34` | camera height in cm instead of the 120 of the riding view, e.g. at axle height for the wheels |
| `-wlview=4` | camera view 1–8 as in the game, immediately without a transition (screenshots) |
| `-wlviewphase=43` | for the demo video only: starts the dynamic camera this many seconds into its sequence, so that clips with the director do not all end up on the same frame (every clip starts at the same ride time; log `WL Dev: camera phase …`). The sequence lasts 108 s: glider 22, roadside 14, low side 15, front tow 12, roadside 14, crane 15, heli 16 |
| `-wlviewarm=480` | camera of the set view further away, field angle and offset stay as they are: the workout clip shows the side view so far back that the workout panel leaves the head clear |
| `-wlviewsteps=1,2,3` | for the demo video only: jumps through these views in turn instead of panning — the Stelvio clip alternates this way between rear, near and head, because the pan through the riders left artifacts (`WL Dev: view step …` in the log); needs `-wlshot` |
| `-wlviewshow=8` | seconds over which `-wlviewsteps` runs (default 8, at most up to the screenshot); the views share the time evenly, each stays in the clip equally long |
| `-wllane=1.2,-0.6` | set the lane target in meters: one value moves into that lane one second before the screenshot (`-wlshot`), two values first move into one and from `-wllaneat` into the other; the wheel turns as it does with the arrow keys (screenshots) |
| `-wllaneat=14.5` | time in game seconds for `-wllane` instead of one second before the screenshot: the online clip starts right of center, swerves left in the middle of the clip and overtakes Jonas on that side |
| `-wlracelanes=2.5` | for the demo video only: every 2.5 s each race bot shifts its lane 1.6 m to the side, alternating and back at the road edge — the field thus shows the steering from 54.11 |
| `-wlmenusteps=devices,mode,worlds,routes` | for the demo video only: goes through the pages of the start flow one after another, each opened the way the player reaches it ("Back" leads to the previous page of the flow); instead of the four pages also the settings tabs `settings0` … `settings4` (Profile, Garage, Trainer, Display, World & graphics); `seite:n` additionally marks row n (`mode:2` = FTP test, the mode page then shows only its cards); `gear:bike_aero` marks a frame or jersey on the Garage tab and rides it without saving the profile; needs `-wlshot` |
| `-wlmenushow=12` | seconds over which `-wlmenusteps` runs (default 8, at most up to the screenshot); the pages share the time evenly, the last one is showing at the screenshot |
| `-wlnoaccount` | profile page without account name ("not logged in"): the demo video does not show the real email address |
| `-wlcampan=7,1,8` | camera move from view 7 (drone) to view 1 (rear) over 8 s, ends exactly at the screenshot time; further pairs append steps, e.g. `7,1,5,4,3`: first drone → rear in 5 s, then rear → side in 3 s (coast clip); in the demo video the clips pan toward the rider this way |
| `-wlorbit=8` | camera circles the rider once in 8 s and ends behind them at the screenshot (demo video); ignored if `-wlcampan` or `-wlgarage` is set, and shortened to the time until the screenshot |
| `-wlhour=22` | fixed hour for the time of day, independent of the mode in the profile |
| `-wlweather=2` | force weather 0–3 (Sunny, Cloudy, Rain, Fog; fog is a sandstorm in the Desert), independent of the profile |
| `-wlbikelight=0` | lamps of all bikes held off (`0`) or on (`1`) instead of by themselves (126), for pictures and to measure their cost |
| `-wlshaderide` | runs the switching of the bike lights over every road of the world at once and logs `WL shade ride: …` (share of the way with light, switches per km, cost of a look); works with `-nullrhi`, combine with `-wlhour=` and `-wlweather=` |
| `-wlnolamps` | no lights under the street lamps at night (113.4), to measure their cost |
| `-wldry` | the road of Neon dry (117.1), to measure what the wet asphalt costs |
| `-wlnomeadow` | no grass ring (107.3), to measure its cost |
| `-wlnoribboncull` | the road ribbons of a network are drawn to the horizon, to measure what their draw distances save (125.1) |
| `-wlfaircloud=0.13` | coverage (0–1) the fair-weather cumulus add to the cloud material's own (`Cloud_GlobalCoverage`, an offset, -0.2) in "Sunny" (105.12); more = more clouds, 0 hides the cloud layer as before (baseline for GPU comparisons) |
| `-wlseason=3` | force season 0–3 (Automatic, Summer, Autumn, Winter), independent of the profile |
| `-wlcycle=3` | for the demo video only: every 3 s a step through time of day (6, 12, 18, 0 o'clock), season (summer, autumn, winter) and weather (sunny, cloudy, rain, fog), eleven states in a circle; overrides `-wlhour`, `-wlweather` and `-wlseason`, and every step writes "WL Dev: cycle …" into the log. In the four weather steps the HUD shows the line "Weather: …" at the top (94.11), so that the transition clip names what currently applies |
| `-wllife=2` | force liveliness 0–2 (Little, Normal, Lots), without saving it in the profile |
| `-wlstar=1200` | space station with the time of day on "Echtzeit": puts its star so many seconds ahead in its round of 1500 s (124); 0 = day, 1200 = dark |
| `-wlaurora=0` | scales the northern lights of the Ice world (0 to 2, 118.3); 0 = off, to measure their cost |
| `-wlskiplayers=0,1` | leave out these scatter layers of the map (index in `scatter_layers` of `build_maps.py`; the zones stay), to measure what a layer costs (118.0). Ice: 0, 10 and 11 near conifers, 1 far row, 2 saplings, 8 and 9 glacier, 12 to 20 snow banks |
| `-wlbranch` | take the side path at every junction (for screenshots) |
| `-wlroute=2` | start route no. 2 (start at the feeder, number as in the menu; with `-wlstartkm` at that point of the route); a name prefix works too, e.g. `-wlroute=Inselacht` (the first matching route) |
| `-wlmenu` | start with the pause menu open (for screenshots, together with `-wlshot`/`-wlstartkm`, otherwise the main menu comes first) |
| `-wlmainmenu` | open the main menu also with developer options (for screenshots) |
| `-wlgarage` | open settings on the Garage tab (for screenshots); the cursor is on "Figure", so the camera is half-close (100.5), for the whole bike `-wlmenusteps=settings1:5` |
| `-wlcrowdset=Sketchfab` | spectators from this figure set (`Rocketbox`, `Sketchfab`, `own`) instead of the best complete one, to compare looks and cost (110.2) |
| `-wlcrowdloop=photo` | every standing spectator near the rider without a card plays this loop (names as in `CrowdLoopNames`; screenshots, 110.2) |
| `-wlgaragestill` | for the demo video only: holds the garage view still at its three-quarter pose instead of turning the bike (15°/s) and zooming in on the rider-look rows (100.5). The settings clip used it from 106.4 until 19.12.2026; now it turns again at the user's wish |
| `-wlgaragesteps=id,id,…` | for the demo video only: puts these pieces of equipment on the rider one after another, spread over the clip window |
| `-wlgarageshow=8` | seconds over which `-wlgaragesteps` runs (at most up to the screenshot) |
| `-wlphoto` | open photo mode after one second (for screenshots: free camera, depth of field, no HUD) |
| `-wlproblem=<file>` | 106.5: restore the moment of a `#` problem report (world, rider pose, camera, look, clothing); the camera and rider stand still at the saved pose |
| `-wlproblemsave=<s>` | 106.5: write the same report as `#` at that game second (tests, clips) |
| `-wlphotocam=x,y,z` | place the free photo camera at this world coordinate (cm, comma-separated; looks at the rider) |
| `-wlphotoyaw=`, `-wlphotopitch=` | viewing direction of the placed photo camera (degrees; without a value: toward the rider) |
| `-wlgesture=N` | show gesture 1–5 (thumbs up, wave, elbow, victory pose, point) permanently, for screenshots |
| `-wlactivity=N` | keep activity 1 (drink), 2 (shake out) or 3 (wipe the face) running again and again, for screenshots and clips |
| `-wlpose=N` | hold the hand position permanently, for screenshots: 1 brake hoods or base bar, 2 tops or aero, 3 drops (on the time trial bike 3 is clamped to aero, on flat bars it stays at the standard position); held on the aero bars the rider never stands up |
| `-wlsteerdeg=8` | turn the handlebars by this angle in degrees and hold them there, negative to the left (phase 97.3, for close-ups of the grips at full lock; 0 = free) |
| `-wlposedump` | at the screenshot, write the rider's joint positions (pelvis, spine, head, arms, hands, legs, feet) in cm in bike space into the log, plus `WL stop: …` — to compare a changed pose in numbers |
| `-wlstopat=0.6` | hold the stop sequence there (0 riding, 1 foot on the road; 129.3), with `-wlwatts=0` |
| `-wlbrake=1` | fingers on the brake levers (0 to 1; 129.3) |
| `-wlholdat=0.4` | with `-wlpose`: hold the change from the default hold there (0 to 1; 129.3) |
| `-wlcrank=135` | hold the crank at this angle in degrees (e.g. to photograph the lean) |
| `-wlbody=female` | different rider figure for this run: `0`/`male` or `1`/`female` (for screenshots) |
| `-wlhair=1` | player's hairstyle for this run: 0 short hair (profile default), 1 ponytail (for screenshots) |
| `-wlxmas=0\|1` | force the Santa hat off (0) or on (1); without a value the local date decides (22–31 Dec) |
| `-wllook=<name>` | shows on the player what a bot with this name wears, including skin tone and figure |
| `-wlsummary` | open the summary directly; `-wlsummary=70` only after 70 s of riding (for screenshots, the world keeps running for it) |
| `-wlsettings` | open settings directly (for screenshots) |
| `-wltab=N` | settings tab, together with `-wlsettings` or `-wlgarage` (0 Profile, 1 Garage, 2 Trainer, 3 Display, 4 World & graphics) |
| `-wlhudpage` | open the HUD page directly (Settings → Display → HUD, for screenshots); `-wlhudmode=N` shows the riding mode 0–4 (Free ride, Workout, FTP test, Race, Group ride) |
| `-wlworlds` `-wlworkouts` `-wlprofilseite` | open the subpage World & route, Workout or Profile directly (for screenshots) |
| `-wlracepage` `-wlgrouppage` `-wlftppage` | open the page Race, Group ride or FTP test directly (for screenshots) |
| `-wlmode` | open the mode page of the start flow directly (for screenshots) |
| `-wlroutes` | open the route page of the open world directly, first route card selected (for screenshots) |
| `-wlhistory` | open the ride history directly, newest ride selected (for screenshots) |
| `-wlaccount` | open the account page with sample data (`kunde@example.com`) and check the account (for screenshots) |
| `-wllogin` | log in right away with the data of the account page, without typing (with `-wlaccount`, for hands-free evidence runs) |
| `-wlstartpoint=N` | preselect the start point of the route page (index in `WLStartPoints`), together with `-wlroutes` and `-wlshot` for screenshots |
| `-wlsearch=text` | open the workout page with a typed search (for screenshots); only works together with `-wlworkouts` |
| `-wlworkoutcat=N` | open the workout page on category tile N (0 = first, for screenshots); only works together with `-wlworkouts` |
| `-wlunits=1` | miles, feet and mph instead of km, m of climbing and km/h (saved in the profile as in the menu) |
| `-wllang=1` | English interface (saved in the profile) |
| `-wlhud=0..2` | HUD shortcut: everything, default per mode, off (saved in the profile) |
| `-wlhudmask=<bits>` | set the display mask for all five riding modes (bit 0 power … bit 13 message), for this run only |
| `-wlhudstyle=0..3` | HUD style: Comic, Classic, Panorama, Arcade (saved in the profile) |
| `-wlloading` | loading screen stays put (for screenshots) |
| `-wlkeys` | key list open (for screenshots) |
| `-wlpointer` | pointer stays visible while riding, logs `WL pointer on/off` (otherwise off after 3 s without movement) |
| `-wltip=N` | show the explanation above button N of the riding bar (for screenshots): 0 camera, 1 gear down, 2 gear up, 3 ERG, 4 photo, 5 gestures, 6 grip, 7 keys, 8 pause |
| `-wlble` | smart trainer directly over Bluetooth LE: searches/connects (FTMS 0x1826, otherwise after 5 s power meter 0x1818) plus heart rate strap (0x180D) or cadence sensor (0x1816), controls grade/ERG; log lines `WL BLE …` |
| `-wlant` | power, heart rate and trainer control over the ANT+ USB stick, without `Scripts/ant_bridge.py` (phase 83, Mac; other platforms keep the bridge): looks for the stick (ANTUSB2 `0x1008`, ANTUSB-m `0x1009`), reads the network key from `Saved/ant_network_key` and, without a device choice, looks for FE-C, after 5 s a power meter, plus heart rate strap and cadence. Log lines `WL ANT: stick found 0x1009, 8 channels, scan yes`, `WL ANT: channel open 0x11:4711 as 0`, `WL ANT: no stick`, `WL ANT: stick busy` (the bridge holds it). The package needs the entitlement `com.apple.security.device.usb` for this |
| `-wlnoble` | No sensor radio connection (also no ANT+ stick with `-wlant`), no Bluetooth, even if the profile has chosen BLE devices (screenshots in `check.sh`, demo video; a process without Bluetooth permission is otherwise killed by macOS when the scan starts). Without the switch a run attaches to the real trainer: `-wlwatts` only replaces the power, the cadence comes from the trainer — nobody pedals, so the rider stands still and the HUD shows 0 rpm |
| `-wlbuttons` | start Bluetooth without `-wlble` for a click remote (v1): plus = right, minus = left for lane and junction (2.8) |
| `-wlpairing` | open the device choice directly (for screenshots) |
| `-wlcamels=10.63` | puts a camel caravan at this kilometer, 5 m beside the edge, standing — the desert clip of the demo video has it in its first frame this way (the caravans of the map walk along `Caravans`, 123); logs `WL animals: -wlcamels puts a caravan at …` |
| `-wltrainer` | forces the smart trainer (Kickr Core replica, `Scripts/make_trainer_model.py`) under the rear axle also outside the devices page; there it stands by itself (94.10). Logs `WL trainer: smart trainer under the rear axle`, if the mesh is missing `WL trainer missing: …` |
| `-wldevices[=power\|cadence\|pulse]` | open the device list of one channel directly (for screenshots, on the devices page) |
| `-wlstrava` | open the Strava page (Settings → Profile → Strava) with a sample client ID, for screenshots |
| `-wlfakedevices` | put sample devices into the device list, Bluetooth and ANT+ (for screenshots only, they do not connect, except with `-wlfakeconnectat`) |
| `-wlfakeconnectat=12` | for the demo video only: the sample devices from `-wlfakedevices` count as connected from this game time (KICKR CORE as power with control, HRM-Dual as heart rate), the device cards turn green; logs `WL Dev: fake devices connected at …` |
| `-wlpw=1..4` | start with an active power-up: 1 feather, 2 aero helmet, 3 draft boost, 4 invisibility (for screenshots) |
| `-wlpowerup=1..4` | a power-up in the luggage, not triggered — shows the power-up button in the HUD (for screenshots) |
| `-wlhr=140` | simulated heart rate in beats/min (0–250), fluctuates slightly (demo video, screenshots) |
| `-wlweight=75` `-wlheight=178` `-wlftp=200` `-wlmaxhr=190` | set the rider profile (is saved); the bike weight comes from the garage |
| `-wlbike=bike_tt` | equip a frame for this run (for screenshots, no purchase; a later save of the profile adopts it) |
| `-wlkit=kit_tupfen` | equip a jersey for this run (for screenshots, no purchase; a later save of the profile adopts it) |
| `-wlglasses` | put glasses on the rider for this run (for screenshots, without changing the saved profile); logs `WL Dev: glasses on` |
| `-wldifficulty=50` | set the trainer difficulty in % (is saved) |
| `-wlxp=1200` | set experience (is saved) |
| `-wlworkout=sweet_spot_3x10.zwo` | ride a workout, `.zwo` or `.fit` (path relative to `Workouts/` or absolute) |
| `-wlworkoutskip=620` | begin the workout at second 620 (for screenshots) |
| `-wlbias=104` | start the workout with an adjusted base: 10–200 % of the FTP, like the arrow keys in the game (for screenshots) |
| `-wlperf=60` | measurement line into the log every 60 s: `WL perf … fps`, game/render/RHI/GPU time, longest frame of the interval (`peak`, real time between two frames), number of frames over 100 ms (`hitches`), memory used by the game (memory image of the process, graphics memory included) and number of live objects — for long rides. Every frame over 100 ms additionally appears as `WL hitch … ms at … min` with the frame's thread times in the log |
| `-wlftptest=1` / `=2` | start the ramp test or the 20-min test directly (for screenshots) |
| `-wlserver=host[:port]` | connect to this relay (default port 47800); `https://host` turns on TLS for the HTTP side |
| `-wltls` | HTTPS instead of HTTP for the relay's HTTP side (login, chat); UDP stays without TLS |
| `-wlhttp=https://host` | replace the relay's HTTP address, e.g. behind a TLS proxy |
| `-wlworldsource=<url>` | the store takes the worlds from this address instead of `https://wattlands.fun` (69.7), for a local relay `http://127.0.0.1:<port+1>` |
| `-wlcontentsource=<url>` | the content pack store takes the packs from this address instead of `https://wattlands.fun` (130.2/130.3): `/content/index.json` and `/content/<Id>/<version>/<file>` (Windows since 130.7: `/content/windows/index.json` and `/content/windows/<Id>/<version>/<file>`); plain HTTP only for this machine |
| `-wlworldpack=<Map>[:N]` | 130.6: on the world page (`-wlworlds` or `-wlmenusteps=worlds`), selects that built-in world and presses Enter N times (default 1), for the on-demand pack download test (starts the download when the pack is missing, loads the world when it is mounted; a later press waits until the pack is mounted, for the same-session load) |
| `-wlcontentgate` / `-wlnocontentgate` | force the content gate on or off (130.3), overriding `[Wattlands.Content] bContentPacks=True` in `DefaultGame.ini`; the gate runs only in packaged Mac and Windows builds with that setting (Windows since 130.7), an editor run only with `-wlcontentgate` (and `-UsePaks` to mount) |
| `-wlupdatesource=<url>` | the update check and the anonymous start ping ask this address instead of `https://wattlands.fun` (114.2); plain HTTP only for `127.0.0.1` and `localhost` (tests with a local server) |
| `-wlworldtest=<Id>` | check a download world once (69.4): index from the source, download with `sha256`, mount, remove, then end of game; result as `WL store: test of <Id>: …` in the log; with `-wlworldkeep` the world stays installed (in the editor with `-UsePaks`, otherwise nothing is mounted) |
| `-wltoken=<token>` | login token for this run (headless tests); uses it to fetch the slot key for the hello (98.6), not into the profile |
| `-wlrider=<name>` | rider name in online play, for two clients on one machine (otherwise the part of the account email before the `@`, without an account "Guest") |
| `-wlraceonline` | race via the relay hands-free: starts as soon as the relay has a session |
| `-wlchat=<text>` | sends a chat line after the start (evidence of the chat without typing) |
| `-wlreport` | reports the newest foreign chat line after the start (evidence of the report function) |
| `-wlexportroute=<folder>` | writes the edge table of the world for the relay into the folder and quits immediately (used by a script in the private repo) |
| `-wlrecordaudio=20` | writes the last 20 s of sound before `-wlshot` to `Saved/BouncedWavFiles/<World>.wav`; without `-nosound`, or silently with `-DeterministicAudio` (that renderer drops the sounds with a direction); not with `-benchmark` |
| `-wlhidescatter=<text>[,<text>]` | leaves out every scatter mesh whose path contains one of the texts; the word `ground` stands for all ground cover (A/B runs of the frame rate, 119.0) |
| `-wlpostcard` | landscape alone for the photos in the route menu: no riders, no HUD, screenshot in 4K |
| `-wlnohud` | Only without HUD, the rider stays: 4K screenshot for the website (99.3) |

## Check run and tests

The check run must be green before every commit (procedure in the development checkout):

```sh
./Scripts/check.sh              # build without warnings, automation tests, Python, screenshots + log scan, placement check
./Scripts/check.sh Sella        # only the world you worked on (build, tests, Python always run)
./Scripts/check.sh --fast       # without screenshots and placement check, about 1 min (old: SKIP_SHOTS=1)
./Scripts/check.sh --py         # Python only: syntax of all scripts, selftests, translations (seconds)
./Scripts/check.sh --fast --tests Wattlands.Hud   # only one group of automation tests
./Scripts/check.sh --help       # all options, plus --no-build
```

The reports are in `Saved/Check/`. Automation tests are in `Source/Wattlands/Tests/`.
Besides floating objects and the lap, the placement check (`Scripts/check_placement.py`, `placement.log`) also
measures the centerline of every side path every 5 m against the landscape: it fails if the terrain is more than
25 cm above the asphalt (target: 15 cm below); the largest distance upward appears as a number in the log (98.8).
The FIT export is additionally checked with the reference parser fitparse (`Scripts/fit_check.py`, library in
`Scripts/vendor/fitparse`, MIT license): the automation test writes a small ride to
`Saved/Check/fit-selftest.fit`, then the check run reads it with fitparse and compares values, timestamps and
checksums.
Strava forms and the keychain are checked in the automation test `Wattlands.Strava.Body`, the
status responses (in progress, done, duplicate with and without link, rejected) and the per-ride marker in
`Wattlands.Strava.Status` (which also covers error texts), the login URL
in the selftest of the terminal counterpart (private repo) — without network and without real credentials. The
upload to Strava itself can only be checked by hand.
The screenshots run with `-RenderOffScreen` and therefore also work with a locked screen (e.g. over SSH).

## Workouts

`FWLWorkout` (`Source/Wattlands/WLWorkout`) describes a session made of segments: Steady, Warmup/Ramp/Cooldown
(linearly interpolated), IntervalsT (on/off repetitions) and Freeride, optionally with a cadence target. Power is an
FTP fraction (0.75 = 75 %). `TargetAt(seconds, FTP)` returns target watts, cadence, current and next segment, time
remaining until the next change, and whether the end has been reached. `FromZwo`/`ToZwo` read and write workout XML
(`.zwo`).
SolidState counts as Steady, MaxEffort as Freeride; elements without a duration or unknown ones (e.g. textevent) are
skipped.
Missing or nonsensical values are rejected (segment up to 24 h, up to 1000 repetitions, file up to 256 KB).
`HeartLow`/`HeartHigh` (bpm) on a segment make it a heart rate target; `Power`/`PowerLow`/`PowerHigh` remain
mandatory and are then only the ERG estimate, as with a `.fit` heart rate target. `FromZwo` and `ToZwo` read and
write the attributes too; other
metrics (e.g. `percentOfThresholdHr`, for which the profile lacks a lactate threshold heart rate) are still read as
% FTP.
Since 115.1 a `.zwo` may give the band as a share of the maximum heart rate instead: `HeartLowPct`/`HeartHighPct`
(0 to 110 %; 0 or missing leaves that side out, as with the bpm attributes). `FromZwo` turns them into bpm with
the `MaxBpm` it is given (`Load` passes the profile's `MaxHeartRate`); a percent band without a maximum, together
with nonzero bpm attributes or above 250 bpm is refused, one side alone is a band of zero width as with bpm.
`ToZwo` always writes the resolved bpm values.
Whitespace and line breaks in name and description are collapsed into one space on import.
Custom example sessions are in `Workouts/`; a custom file needs `<name>` and at least one segment, `<description>`
and `<tag name="…">` are optional (without a tag it appears in the picker under "Other"). In addition to the three
existing ones, `Scripts/make_workouts.py` generates 120 sessions in ten categories
(FTP Build, Sweet Spot, Threshold, VO2max, Sprint, Endurance, Recovery, Climbs, Race Prep, Heart Rate), twelve each, with warm-up,
main set and cool-down; the category is stored as `<tags>` in the file. The Heart Rate sessions (115.1, named
"HR …" so the picker rows fit beside the profile bars: Recovery 20/35, Base 30/45/60/90/120, Tempo 3×10,
Threshold 2×15, Intervals 5×4, Ladder 60, Progression 90) carry a
`HeartLowPct`/`HeartHighPct` band on every block, the midpoint of each band in one heart-rate zone (60/70/80/90 %),
and a `Power`
estimate from the band middle (`HeartToFtp`, mirrored in the generator) so that ERG starts in the right range; the
intervals are plain steady blocks one after another (no `IntervalsT`, whose band would also cover the off part). The generator also writes
`Workouts/catalog.txt` with the names of its sessions and of the three hand-written ones. `--selftest` checks count,
categories, unique file names, valid XML and that the catalog on disk matches the generator; custom `.zwo` files next
to them do not bother it. `Wattlands.Workout.Library` loads every file and requires a name; description, tag,
warm-up/main set/cool-down and duration only for the files from `catalog.txt`.

A workout starts in the main menu under "Workout": the "Workout" row (left/right selects, "Free" rides without a
workout) opens the picker with Enter. It begins with "Free ride", lists the library grouped by category (the
first `<tag name="…">` of the `.zwo`, in catalog order, without a tag under "Other") as rows with name, duration and
mean FTP fraction (`Clock`, `Intensity`), and below that the next training plan session; Enter
starts the highlighted row, the help line shows the description and blocks (`Blocks`, e.g. `10:00 Z2 · 3× 10:00 Z4`;
since 115.1 a repeating pattern of segments counts once as `3× (10:00 ♥Z3 · 4:00 ♥Z2)`, and a heart-rate segment
names its heart-rate zone `♥Z3`, computed with the profile's `MaxHeartRate`; patterns longer than eight segments
are not collapsed, nor are nested `IntervalsT` repeats fully spelled out).
The categories are a strip of four tiles above the rows (24.9); left/right, a click on a tile, the wheel over the
tiles or a click on the ‹ › buttons at the strip's ends (106.2, shown while more categories lie beyond, hidden
but keeping their place otherwise; the HUD reads `StripArrowRects`, which the worlds strip's pills fill too) step the category.
Typing filters the list: letters and digits go into the search, every word must occur in name, category, duration,
description or blocks (case-insensitive, `WLWorkout::Matches`); Backspace deletes, Esc first clears
the search and then goes back. `M` is a search letter on this page, not pause. Letters and digits
follow the keyboard layout; umlauts, punctuation and the numpad cannot be typed.
Alternatively via a start option, e.g. `-wlworkout=vo2max_kurz.zwo` (relative to `Workouts/` or absolute).

**Workouts from `.fit` and heart rate target (88.1)** — besides `.zwo`, the library also accepts Garmin/TrainingPeaks
workouts as `.fit` from `Workouts/` and `Saved/Workouts/` (`FWLWorkout::FromFit`, messages `workout` and
`workout_step`).
It reads steps with a time duration, repeat blocks ("repeat until steps complete"), target power (% FTP,
watts or zone 1–7), heart rate (% of the profile's max heart rate, bpm or zone 1–5 as a 10 % band starting at 50 %),
cadence or
open, plus a secondary cadence target; warm-up/cool-down from `intensity`. Steps with an open duration (TrainingPeaks
appends an open cool-down) are dropped, other durations (distance, calories …) are rejected by the import. No CRC check. Watt targets are converted to FTP fractions with the
profile's FTP on load and afterwards follow a changed FTP.
A heart rate segment shows the bpm band large and the actual heart rate next to it (green within the band and up to 5 % off, yellow up to 15 %, otherwise red). In ERG
it starts from an estimate at the band's midpoint (`HeartToFtp`: 60 % max heart rate ≈ 55 % FTP, 90 % ≈ 100 %) and
`HeartErg` slowly shifts the watts after the first 150 s of the segment (that is how long the heart rate still lags behind) (0.05 W/s per bpm distance from the midpoint, at most 0.5 W/s, ±30 % FTP) as long as
the heart rate is outside the band; the correction applies to the whole session, and the header shows the held
watts ("ERG 145 W"). Since 106.25 the watts handed to the trainer follow the target over `ErgRamp` instead of
jumping: at most 10 W/s up and 20 W/s down. A standstill — cadence below 5 rpm and power below 5 W for 3 s
continuously, so shifting, coasting or a sensor dropout does not trigger it — drops the target to 40 W (easy to
pedal when getting back on the bike) and freezes `HeartErg`, whose correction is kept; pedalling counts as
resumed after 1 s of cadence ≥ 20 rpm or power ≥ 20 W, and the 150 s settle starts again from there (the log
names `WL workout ERG stopped` / `resumed`). Since 111.1 the target drops to the 40 W at once, and the open menu counts
as a standstill: the bike's cadence and watts stand still there, so the guard used to see a rider who pedals on while
the pulse fell, and `HeartErg` wound the target up by as much as 30 % FTP. Photo mode counts too. Whoever pedals on
through a menu visit of more than 3 s also starts again from 40 W; the workout clock stands still meanwhile. Without a heart rate strap it stays at the estimate; in SIM mode
you ride by the display yourself.

**Origin, format and target type in the picker (93.1)** — so that two sessions of equal length are not confused,
every row of the workout library states its origin (`Workouts` = project, `Downloads` = folder
`Saved/Workouts`), its file format (`ZWO`/`FIT`) and its target type (`♥ Heart rate` or `Power`). A
heart rate segment is called "Heart rate target" in the HUD and shows its band as "109–127 bpm"; the start logs
`WL workout <file>: "<name>", N segments, M min, heart rate/power targets` (for mixed workouts
"heart rate and power targets"). The library search also matches these details, so `fit`, `zwo`,
`downloads` and the markers in the UI language (`puls`/`watt` in German, `heart rate`/`power` in English); a language
change reloads the library so that the markers are translated too.

The workout time runs with the ride time. The workout HUD at the top center shows:
- the current segment (for intervals "Interval 2/5" or "Recovery 2/5"), preceded by the category from the
  `<tags>` of the file ("Climbs · Segment 3/6")
- the target watts from the profile's FTP in zone color, plus the cadence target
- the actual power: green up to 5 % deviation, yellow up to 15 %, otherwise red
- the time remaining until the next target change and the next target
- a bar of the whole session: height and color by FTP fraction, zones Z1 gray, Z2 blue, Z3 green, Z4 yellow, Z5 orange, Z6 red,
  Freeride dark gray; the part already ridden is darkened, a white marker shows the position

3, 2 and 1 s before every change there is a beep, a higher one at the change itself (1 kHz ping from the engine content, no custom asset).
In the middle of the screen, from 5 s before a segment or interval change, a large number counts down 5, 4, 3, 2, 1
(not at the end of the workout); at the change, "Go" appears there for 2 s if the target rises and "Rest" if it
falls; if it stays the same and the new section does not change it either, there is no text
(`WLWorkout::CountdownSeconds`/`ChangeDirection`, `AWLHud::WorkoutCallUntil`).
At the end, "Workout finished" appears briefly with the XP credited (10 per minute), then the ride continues as a free ride.
In the summary of this ride, the completed session appears as a "Workout" row with name, category and duration.
If the file cannot be loaded,
the reason appears in the log and for 10 s in the HUD, and the game runs as a free ride.
With a trainer, ERG holds the segment's target watts; E switches to SIM, after which gradient and gear take effect again
(the HUD shows `ERG` or `SIM`).

FTP test: the profile row "FTP test" opens the test page with Enter, with a ramp test (20 min, 100 W to 500 W,
20 W more per minute) and a 20-min test (20 min free ride, as evenly as possible), each with a description in the
help line; Enter starts the selected test, left/right in the profile row sets the preselection. ERG is off
during it, otherwise the trainer would hold the steps by itself. The ramp test computes 75 % of the best minute, the
20-min test 95 % of the average since the start; the result is rounded, limited to 50–600 W and stored as FTP in the
profile, and the message names the old and new value. `-wlftptest=1|2` starts the test directly (screenshots);
measurement runs do not store an FTP. A world change in the middle of the test loses the test state; the workout then
runs to the end without storing a result.

Training plan: the "Training plan" row shows the next session as `Week n, m/3: <file>` (four weeks of
Sweet Spot, VO2max, Recovery each; after that the plan starts over) and starts it with Enter. Finished
workouts are counted in `Profile.PlanDone`, not calendar days; an FTP test does not count, and neither do measurement runs (`-wlshot` etc.).

## Layout

| File | Content |
|---|---|
| `Source/Wattlands/WLPhysics.h` | Speed from watts, gradient, mass, rolling resistance and grip per surface, CdA by body height, corner limit, drafting, power averages and curve over the whole ride (5 s to 20 min) |
| `Source/Wattlands/WLProfile` | Rider profile (weight, height, FTP, max heart rate, bike weight and aero from the garage), trainer difficulty, experience (level 1–100), watt points, garage (purchased and equipped gear), badges with progress (kilometers, climb points, routes ridden), stored in GameUserSettings.ini |
| `Source/Wattlands/WLGear` | Garage catalog: frames and wheels (price, weight, aero) as well as jerseys (price, color, dot pattern), helmets, glasses and shoes (price, color) |
| `Source/Wattlands/WLBadges.h` | Badge catalog (100/1000 km, one/ten climb points, all routes of a world) with condition and the route badges per route ridden |
| `Source/Wattlands/WLRecords` | Local best times (segments, routes) and power curve (5 s, 1 min, 5 min, 20 min) as SaveGame in `Saved/SaveGames/WLBestTimes.sav` |
| `Source/Wattlands/WLPowerUp.h` | Power-ups: types, duration, color, arches per lap and effect on mass and air resistance |
| `Source/Wattlands/WLPowerSource` | Power sources: keyboard and trainer (UDP from the bridge), gradient at the trainer by difficulty |
| `Source/Wattlands/WLRide.h` | Ride recording: one point per second (power, heart rate, cadence, speed, elevation, position), saved at the end of the ride as JSON in `Saved/Rides` |
| `Source/Wattlands/WLFit.h` | FIT export of the same ride: virtual Garmin activity without position, with device, points, lap, session and activity, checked by the reference parser fitparse |
| `Source/Wattlands/WLHistory.h` | Ride history: one row per ride in `Saved/Rides/history.tsv`, totals for week and month, read by the "Rides" menu |
| `Source/Wattlands/WLStrava.h` | Strava upload: exchange refresh token for access token, FIT as multipart to upload API v3, then status polling until the activity exists; one upload per ride (`<ride>.strava`); credentials from the keychain |
| `Source/Wattlands/Mac/WLKeychain.mm` | Keychain access (Security.framework) for the Strava credentials, no ARC like the Bluetooth part |
| `Source/Wattlands/WLRace.h` | Race state: countdown, starting shot, result list by time (equal time in finishing order), player's place |
| `Source/Wattlands/WLRoad` | Loop from seed or pass road with hairpins: spline with elevation profile, landscape with hills and mountains, road, side path, river, sea with beach and cliffs, decoration layers, start gates of the segments and the power-up arches |
| `Source/Wattlands/WLRoadLife.cpp` | Living world: spectators with flags on climbs or along the whole circuit (`race_course`) with advertising banners, pedestrians on the sidewalks, bird flocks, animals in jungle and desert, driving cars, vans and buses on the cross streets (tick) and parked ones at the roadside |
| `Source/Wattlands/WLTraffic.h` | Cross traffic as a loop per lane: distance to the vehicle ahead, waiting at the stop line |
| `Source/Wattlands/WLAnimals.h` | Animal paths: loop next to the road, crossing with waiting and evading the rider |
| `Source/Wattlands/WLRoadNetwork.h` | Road network: nodes, edges, default route, lengths and validity check |
| `Source/Wattlands/WLBike` | Rider follows the road network, chooses the way before junctions, rider by IK (`WLPose`) in seated, tuck and out-of-the-saddle postures, pedals at the real cadence; road bike from basic shapes with spinning wheels and lean in corners; eight camera views (one of them dynamic), garage preview, photo mode (free camera with depth of field), gestures (thumbs up, wave, elbow, winner pose, pointing), drinking from the bottle and shaking out the arms as well as hand positions (brake hoods, tops, drops, aero); measures segment times, compares them with the best time, switches the jersey of the session best-time holder, picks up power-ups at the arches, counts kilometers, climb points and routes ridden for the badges, stops lap times as well as the power curve and collects the time per power zone |
| `Source/Wattlands/WLHud` | Input (lane, junction), main and pause menu, settings with five tabs including garage (rows and actions), world change with level unlock and route progress of the world, workout flow with sound |
| `Source/Wattlands/WLHudWidget` | HUD as UMG, built in C++ (no widget blueprint): watts and W/kg as 3-s average, cadence, heart rate, level and XP, trainer difficulty, bike computer (speed, distance, elevation gain, gradient, time), elevation profile of the whole lap with position, gradient profile of the next 1 km along the route, segment timer with best time, watt points and badge row, power-up display, main and pause menu as well as settings with tab bar (in the garage tab the list on the left, the rider preview on the right), map of all paths (minimap, large next to the menu, world name above it; start as a green arrow in the start direction, finish as a checkered flag, on a loop the arrow directly in front of the flag, the own position as an arrow in the direction of travel, 98.10) with colored segments, workout panel, rider list of the next bots. Layout on a 1080p grid, the DPI curve scales it by the shorter screen side |
| `Source/Wattlands/WLWorlds.h` | One list of all worlds: map name, German name (translated), lock level; shared by menu, map and HUD. Since 69.2 built-in plus installed worlds (`WLWorlds.cpp`): every installed world lies at `Saved/Worlds/<Id>/<version>/world.json`, the game checks the manifest (Id only ASCII letters/digits/`_` and no existing mount point such as `Game`, `Engine` or a plugin, map exactly `/<Id>/Maps/<Id>`, version from 1, accent 0–1, every field with its JSON type) and takes the newest version per Id; an Id that a built-in world already carries is ignored. Errors appear as `WL worlds: … skipped: …` in the log. Loading uses the full path (`MapPath`), the world image of a downloaded world comes from `/<Id>/WorldShot`. Since 69.4 only worlds that `UWLWorldStore` has mounted for the running base appear in the list |
| `Source/Wattlands/WLWorldStore.h` | Download worlds (69.4): index from the website (`/worlds/index.json`, 69.7), download with `sha256` per file (the engine's OpenSSL) to `Saved/Worlds/<Id>/<version>/`, mounting the pak set under `/<Id>/`, removal; state per world (`Download`, `Installed`, `Update`, `NeedsUpdate` for a foreign `baseRelease` …). Pure logic in the namespace `WLWorldStore`, tests `Wattlands.WorldStore.*` |
| `Source/Wattlands/WLUpdate.h` | Update check and anonymous start ping (114.2): version comparison (`IsNewer`, numbers not text), install-id check, parsing the answer of `api/start.php` / `api/version.json` (`https` URL required, field `win` on Windows and `mac` elsewhere; without `win` a Windows game shows no update), URL building, platform name; tests `Wattlands.Update.*`. `AWLHud::FetchUpdate` asks once per program start (not with `-unattended`, so never in check runs or shots) `api/start.php?id=<install id>&ver=<ProjectVersion>&os=<mac\|win\|linux>`, with the display setting "Anonyme Statistik" off only `api/version.json`; the install id is a random UUID made on the first start and kept in the profile (`EnsureInstallId`). A newer version is kept process-wide in `WLUpdate::Result()` (so a HUD rebuilt after a level change shows it too) and puts the row "Neue Version {0} verfügbar — Download öffnen" at the top of the SYSTEM block of the mode page (Enter opens the DMG or zip URL in the browser, `https` only) and a message; the source is checked with `WLNet::PasswordAllowed` (TLS, or plain HTTP to this machine); log lines `WL update: asking …`, `WL update: latest … (update available)`, `WL update: no answer (HTTP …)` |
| `Source/Wattlands/WLDetail` | Detail level: scalability, vegetation density, automatic detection |
| `Source/Wattlands/WLLife.h` | Liveliness (Low/Normal/High): factor for scatter layers, spectators, birds, animals and cars during world build |
| `Source/Wattlands/WLWorkout` | Workout engine: segments, target values at a point in time, `.zwo` import and export, `.fit` import, heart rate control, library (`Files`), power and heart rate zones, change-tone detection, short form for the picker (duration, mean FTP fraction, blocks) |
| `Source/Wattlands/WLFtpTest.h` | FTP test: ramp and 20-min program as a workout, evaluation (75 %/95 %) and profile FTP |
| `Source/Wattlands/WLPlan.h` | Training plan over four weeks (three sessions per week) from the workouts in `Workouts/` |
| `Workouts/` | Example workouts (`.zwo`), also for the tests |
| `Source/Wattlands/WLGameMode` | Rider and HUD as default, chooses the detail level before level start, places three pacer groups on the lap, places five bots for a race and leader plus riders for a group ride at the start line |
| `Scripts/trainer_bridge.py` | Bluetooth FTMS bridge to the smart trainer |
| `Scripts/ant_bridge.py` | ANT+ bridge via USB stick (FE-C, power meter, heart rate strap, `openant`), same UDP protocol |
| `Scripts/setup_materials.py` | Landscape material (grass/forest floor/rock by slope, snow or sand by altitude; since 94.1 the same macro noise also varies roughness and normal strength via `MacroRough` and `MacroNormal`, 0 switches the respective part off; since 94.3 ground and roads write into two runtime virtual textures into which the props grow), asphalt, forest path, facades and plaster houses, water, jersey (base color, dots, weave, print), rider's skin, Nanite settings of the conifers |
| `Scripts/fetch_assets.py` | Downloads the CC0 models and textures to `RawAssets/`, see `CREDITS.md` |
| `Scripts/find_assets.py` | Searches assets via Poly Haven, ambientCG, Fab, Sketchfab, Quaternius and OpenGameArt and names license, formats and the conversion step per hit (`-` glTF, Blender for FBX/OBJ, Vault for Fab packs); cache in `Saved/AssetSearch`, `--cc0`/`--kind`/`--source`/`--json`, selftest in the Python run (94.14, explanation in `Docs/assets-quellen.md` 1a) |
| `Scripts/make_sketchfab_models.py` | Cuts the 80 traffic signs out of the Sketchfab pack "Road pack (not including the road)" (CC BY 4.0, to be downloaded by hand) as separate GLBs to `RawAssets/Models/Sketchfab/Signs` and the six atlas textures alongside; `M_Sign` carries the atlas texture as a parameter, `AWLRoad::AddTrafficSigns` places a sign every 220 m |
| `Scripts/make_city_buildings.py` | Whole city houses from the Poly Haven facade kits (87.1): walks the four sides of a rectangle on a 3-m grid, corner modules, plinth, cornice, crown and flat roof, doors on the ground floor; writes `<kit>/city_*_merged.gltf` via `merge_gltf_parts.py`, `import_assets.py` imports them like the other merged kits. The window panes glow at night (`M_WindowGlow`, `WINDOW_GLOW`) |
| `Scripts/make_neon_signs.py` | Sign atlas of Neon (117.2): 24 invented words and symbols as a mask, 2048 px, drawn with Pillow into `RawAssets/Ads/neon_signs.png`; imported without sRGB; `--selftest` checks rims, tube share and that no two are alike |
| `Scripts/make_shop_signs.py` | Atlas of the City's shop fronts (113.3): 16 signs of invented shops, eight shop windows, four shutters, awning stripes and surfaces, drawn with Pillow into `RawAssets/Ads/city_shops.png`; the layout stands in `make_city_buildings.py` |
| `Scripts/make_transit_models.py` | Blender: elevated railway (support, girder span, buffer stop, station, two cars) and bus stop of the City (113.3, 113.4) as GLB into `RawAssets/Models/StreetClutter`; `--render` for pictures, `--selftest` checks clearances and the numbers the C++ repeats |
| `Scripts/make_street_clutter.py` | Blender: street clutter of the big city (95.4) — bike rack with four U-bars, two-wheeled trash container and a playground corner made of sandbox and seesaw; geometric from the building kits of the Sella houses (`make_sella_models.py`), palette extended by sand, plastic and stainless steel; `import_assets.py` puts them in `/Game/City/Clutter`, scattered in the front-garden strip of the residential street (110 / 160 / 900 m) |
| `Scripts/make_landmarks.py` | Blender: landmarks of the City and the stepped tower shapes (113.4) as GLB without textures; `--render <folder>` draws them with the materials of the game, `--selftest` checks windings, the 1 m cube, the clearance of the cabins and the numbers in `WLRoad.cpp` |
| `Scripts/make_station_models.py` | Blender: lorry, container, start portal, landing pad, ring frames, glass tube with rib, garden dome, freighter, repair drone and bottle of the space station (124) as GLB without textures into `RawAssets/Models/Station`; `--render` for pictures, `--selftest` also checks the cooked folders |
| `Scripts/make_ice_models.py` | Blender: snow banks, frozen waterfall, fishing hut, sled, ice hole and pennant of the Ice world (118.2) as GLB without textures into `RawAssets/Models/Ice`; `--render <folder>` for pictures, `--selftest` checks windings, sizes and the step of the bank run in `build_maps.py` |
| `Scripts/make_car_models.py` | Blender: vehicles from the rgsdev pack as GLB for the city traffic |
| `Scripts/make_sketchfab_people.py` | Blender: the nine Sketchfab people (87.10, CC BY 4.0, downloaded by hand) on the skeleton of the street figures, with their poses and loops, as `people_sf_*` and their textures; take precedence over the own two figures |
| `Scripts/make_rocketbox_people.py` | Blender: fourteen Microsoft Rocketbox avatars (110.1, MIT, downloaded by the script) on the skeleton of the street figures, as `people_rb_*` and their textures `T_RB_*`; take precedence over all other sets |
| `Scripts/people_mocap.py` | Blender: ten of the sixteen crowd loops from the library's motion capture clips (110.1), stored in `RawAssets/Rocketbox/mocap.npz` and used by `make_people_models.py` |
| `Scripts/make_sketchfab_cars.py` | Blender: the nine Sketchfab vehicles (87.9, CC BY 4.0, zips by hand) as GLB with atlas slots and the atlas textures alongside; take precedence over the rgsdev set |
| `Scripts/make_demo_video.sh` | Demo video to `Saved/Demo/wattlands-demo-v<version>-<lang>.mp4` (version from `ProjectVersion` in `Config/DefaultGame.ini`) (`DEMO_LANG=de` by default, `en` for English; the language selects the interface via `-wllang` and the captions, each language keeps its own `clip-<lang>-*.mp4`; 32 clips, 4:55 since 27.12.2026, underlaid with the menu music): an intro with title over the cliff road of the Scogliere on the Coast (route Scogliere, km 15.6, sweeping bay, turquoise sea, palm forest, descending toward Cala Bianca at 17 h; since 27.12.2026, before the Pordoi pass gate on the Sella Ronda from 20.12.2026 and the lido beach before that), the start sequence in five clips (devices with autoconnect, the bike on the smart trainer in the studio of the start map, the modes "Free ride" and workout one after another, four of the eleven worlds, four routes of the coast (since 19.12.2026; the island map shows more than the city) and the start points at the passes as marked examples), the five settings tabs (in the garage four frames change up to the aero racer and the jersey from red to black), all eleven worlds (since 117 to 125 at their new places; Ice with the glacier climb and the northern lights, the Desert also with its canyon), rain, a smooth transition through time of day, seasons and weather at the Stelvio (the top row names the respective weather), a fly-around, a ride from the drone to the rider, a close-up of face and hands, the director-camera run, a self-steered figure eight on the boulevard, the Passo Sella in a drone flight, a workout, a race against ten riders, the desert with the camel caravan in the first frame and an online ride, each clip with a subtitle, some clips with HUD, all at the highest detail level. Since 16.12.2026 the dynamic camera is the default: the clips with `-wlview=8` (director, race, desert) and those without their own camera command (rain) run with it, and each gets a different one of its seven settings as the first frame via `-wlviewphase`: director on the glider, race at the roadside, desert low from the side, rain in the front pull. All others keep their camera pan (intro, jungle, city, Alps, villages, online, Sella, pass, drone), their fixed view (workout, close-up, turn and the transformation at the back, where only the weather row runs along) or their view sequence (Stelvio), the fly-around and the menu clips their own run. In many clips the camera pans toward the rider (overview or drone → behind, close or front, the motion ends in the last frame). |
| `Makefile` | Short names for the scripts: `make run [MAP=Sella]`, `make editor`, `make test [TESTS=…]` (`check.sh --fast`), `make py`, `make check [MAPS="…"]`, `make content [MAPS=…]`, `make release` (on the Mac `package_mac.sh`, on Windows `windows.ps1 package` incl. the content packs to `Dist\Content\windows`; Unreal builds Win64 only on Windows), `make sourcearchive` (HEAD plus `Content/` as `Dist/wattlands-<version>-src.zip` for the Windows build, `Docs/aufbau-windows.md`), `make demovideo [CLIPS="…"]`, `make clean` (deletes build results only: `Binaries`, `Intermediate`, `DerivedDataCache`, `Saved/StagedBuilds`, `Saved/Cooked`, the packages in `Dist`; `Content/`, `RawAssets/` and the profile stay). `make` alone lists them. The engine is at `UE=…`, otherwise `UE_ROOT`, otherwise `/Users/Shared/Epic Games/UE_5.9` |
| `Scripts/package_mac.sh` | Build the Mac release: game, cook, staging, `Dist/Mac` with start script for the bridge, plus the DMG `Dist/wattlands-<version>-mac.dmg` (`--dmg-only` from an existing `Dist/Mac`) |
| `Scripts/package_world.sh`, `Scripts/world_package.py` | Package a download world (69.3): plugin from the template, map into the plugin, DLC cook against a base release, pak set and `world.json` with `size`/`sha256` to `Dist/Worlds/<Id>/<version>/`; `world_package.py check-base` checks the base staging for `package_mac.sh` |
| `Scripts/windows.ps1` | Windows counterpart to `check.sh` and `package_mac.sh`: `check` builds without warnings, runs the Python selftests and the automation tests, `package` builds, cooks chunked (content packs, 130.7), stages, writes the packs to `Dist\Content\windows` and the Core-only Win64 version to `Dist/Windows` including the installer (instructions `Docs/aufbau-windows.md`) |
