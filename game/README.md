# Gravel Riot

Off-road truck racing in a volcanic region, for PC (browser or installed Windows app), tablets and phones.
Built with Three.js (PBR rendering, post-processing) and Rapier (vehicle physics).

## Run

```bash
cd game
npm install
npm run dev        # http://localhost:5173
npm run build      # static build in dist/, host anywhere
npm run app        # build and open the desktop app (needs the electron binary: plain `npm i` downloads it)
npm run dist:win   # Windows installer -> release/GravelRiot-Setup.exe (needs makensis; on Linux `apt install nsis`)
```

## Modes and tracks

- **World Race**: a four-round championship (Ashfall Village, Summit Sprint, Caldera Loop, and Eruption as
  the finale) with 10-8-6-5-4-3-2-1 points and standings after each round.
- **Quick Race**: any track, 0 to 7 opponents, easy / normal / hard AI, lap count, truck paint.
- **Settings**: graphics preset (lite / low / medium / high / ultra), frame-rate cap (30 / 60 / uncapped), camera, touch
  steering style (buttons or tilt), auto-accelerate, steering assist, FPS counter, driver name. The bottom line
  names the graphics card the game is drawing on.

**Menus**: behind the main menus are cinematic stills of the game (every track, smashes, a storm, the lava field
at night) that fade slowly into one another, each drifting like a camera on a slow push or pan. The 3D world is
not drawn while they show, so the graphics card idles until a race starts. In Quick Race the picked track's own
still is behind the menu, its card runs a small lap of the pack round the outline, and beside the cards (on a
wide screen) the track turns slowly in 3D with its climbs and drops drawn out, the pack running round it, and its
length and climb underneath. The stills are rendered from the game itself by `node tools/menu-shots.mjs` (with
`npm run dev` running) into `public/menu/`; add `GPU=1` to render them on a real graphics card.

Tracks share one volcano map:

- **Caldera Loop** (main track, 2.9 km): the original loop with the lava-river jump. Once the leader starts
  lap two, the road in the canyon breaks and a slab of it heaves up into a ramp, and lava floods across the
  road just past it: jump it or lose the truck to the lava.
- **Ashfall Village** (1.9 km): a circuit through the streets of the village below the volcano, under a
  steady rain of glowing volcanic bombs, small and large. A red ring marks where each one will land.
- **Summit Sprint** (3.2 km, point to point): switchbacks from the foothills up to the summit lookout.
  On the first leg up the cone a concrete bridge carries the road over a lava spill running down the
  mountain. Boulders roll off the slopes, and bombs fall on the upper half.
- **Eruption** (6.4 km, point to point, the finale): from the plain at the foot of the volcano, along the
  Caldera Loop's flank and over its lava jump, then a hill climb up the cone: three long sweeping legs and
  a run out along Ash Ridge. On the way up the road breaks into slabs that heave up into ramps right in
  front of you, quakes rip cracks across the road just ahead and shove their edges up, one ramp floods with lava behind it, and the sky darkens as
  the volcano wakes. At the top a straight downhill run-in ends in a kicker. Hit it fast and the truck is
  flung about 175 m across the crater through fountains of lava on a real ballistic arc, landing on a
  downslope cut to match it (the player's leap plays in slow motion with its own camera shots); too slow
  and it drops into the lava lake. On the far side lava pours over the rim and chases the pack down the
  descent to the finish on the plain. It runs fast on every difficulty and gives less room for a crash or
  slowdown the harder the setting; heavy rocks lie on the road, and a truck the lava catches is burned out
  (DNF). The HUD shows how far back the lava is.

All around the tracks the world is alive: the lava rivers run visibly down the mountain (fastest down the
middle and where it is steep), smoking and spitting molten gobs; the lava lake and the crater pool bubble and
burst; steam vents hiss on the cone; birds wheel over the plain; and dry grass, shrubs and trees move in the
wind. The ground has erosion gullies down the slopes, grit and loose stones, and the roads have potholes.

The browser and phones cap at 30 fps and default to lighter graphics; the desktop app runs uncapped at high.

**Ultra** is for a powerful graphics card and is never the default. On top of High it renders at 1.5x
resolution or more and scales down, uses finer terrain, more rocks, an 8K shadow map over a wider area,
full-resolution ambient occlusion, height fog that pools in the valleys and glows towards the sun, sun shafts
through the ash, depth of field, heat shimmer near lava, ultra anti-aliasing and more tyre marks, and steps
the physics at 120 Hz instead of 60.

**Lite** is for old or weak hardware (an old laptop, a cheap phone) and is never the default. Its budgets are set
as if the game had to fit a Nintendo Wii (88 MB of memory for everything, a 729 MHz CPU, a 480-line picture, no
programmable shaders to spare), so it doubles as the plan for what a Wii version has to cut; the browser build
itself won't run on a Wii. What it does (`src/lite.js`, the `lite` preset in `src/settings.js`):

- **480 lines**: the picture is drawn 480 pixels tall whatever the window (854 x 480 on a wide screen) and scaled up.
- **Trucks stay easy to tell apart**: every truck uses a 14k-triangle cut of the truck (`models/truck_lite.glb`,
  60% of the distant-opponent model the other presets use far away) with its full paint, numbers and light bar,
  and its textures stop at 512 px where everything else stops at 256 px. The paint loses its clear coat.
- **Only what is near is loaded**: nothing past 900 m is drawn (the fog thickens so the world has faded out by then),
  the ground, the roads and the scattered rocks and props are cut into tiles so whatever is out of view or out of
  range isn't drawn, and scenery that stays out of range for a few seconds is dropped from graphics memory
  (three.js uploads it again when it comes back). Ground tiles past 350 m use every other grid line, with a skirt
  under each tile hiding the cracks.
- **Simple textures far away**: past 90 m a prop or building is drawn with a flat 4 x 4 stand-in of its texture and
  no normal or roughness maps, so the real textures are only needed close up (and drop out of memory otherwise).
- **Light models**: rocks, barrels, tyres, trees and the rest load a cut of a few hundred triangles each with
  256 px textures (`models/env/*/*_lite.glb`). The other presets draw every rock and tyre on the map at full
  detail wherever the camera is, over 30 million triangles a frame on the Caldera Loop grid; Lite's whole frame
  there is about 0.3 million (under a million on the Kai'ele tracks).
- **No screen effects or shadow maps**: no bloom, ambient occlusion, motion blur, lens drops, vignette, grain or
  anti-aliasing (only the colour grade stays); a soft blob under each truck stands in for shadows.
- **Less of everything else**: fewer rocks, grass, rain, splashes, dust, sparks, smoke and fire particles, simpler
  crash damage and explosions, fewer tyre marks, a smaller ground normal map, and the Kai'ele plants and lava
  field thinned out.

With *Show FPS* on, Lite's HUD line also shows what is in graphics memory: geometries and textures loaded, how many
are streamed out, and triangles drawn. `node tools/lite_models.mjs` rebuilds the light models.

## Weather and time of day

Every race has a weather and a time of day: Sunny, Overcast, Light rain, Rain, Heavy rain, Thunderstorm, Fog,
Snow or Blizzard, in the Morning, at Midday, in the Evening or at Night. Pick them in Quick Race (or leave them on
Random); the World Race rolls them at random for each event. Snow only comes up where a track's climate allows it
(none of the volcano tracks do).

Rain soaks the ground dark and glossy, fills puddles that ripple under the drops, throws spray off the tyres,
splashes on the road and beads on the camera lens; storms add forked lightning that lights the scene, thunder that
shakes the camera, and crosswind gusts. Snow settles on everything that faces up. Fog and downpours cut the
visibility, and at night the trucks run with headlights, light bars and brake lights under a moon and stars.
Wet roads have less grip (down to about 70% in a storm, 55% in a blizzard), puddles less again, and mud or deep
snow off the track slows the trucks further; the AI drivers brake earlier to match. Settings has a switch for the
drops on the lens. How tracks plug into it is in [`src/weather/README.md`](src/weather/README.md).

## Driving physics

Six-speed sequential gearbox with an rpm-based torque curve, auto shifts with a short power cut, engine
braking and a rev limiter (gear and rpm on the HUD). Air drag grows with the square of speed. The track
surface grips best; loose ground off it has about 80% of the grip and drags at the tyres. Tyres leave marks
when they slide, spin off the line, lock under hard braking or on the handbrake.

## Controls

Keyboard: W/S or arrows to drive and brake, A/D to steer, Shift to boost, Space for the handbrake,
C to change camera, R to reset, Esc or P to pause. Gamepad: RT/LT, left stick, A boost, B handbrake,
Y camera, Start pause, Back reset. Touch: left/right pads, gas, brake, boost, camera and pause buttons
(or tilt steering); auto-accelerate and steering assist are on by default on touch devices.

Cameras: chase, far chase, hood, bumper and trackside TV.

## Crashes and damage

- **Knock-down props**: barrels, tyres, crates, gas bottles, jerry cans, benches, tables, corner chevrons,
  concrete barriers and street lamps fly or topple when hit, and take speed off the truck in proportion to their
  weight. Barriers and lamps stand firm below about 45 and 18 km/h. Buildings and trees are solid.
- **Truck damage** (all trucks): the body is soft. A lattice of nodes around each truck crumples where it is hit,
  deepest in the nose and the bed (the cab's cage holds better): metal pushed in buckles the panels around it
  outwards, big side hits bow the whole chassis, nose and tail hits kink it, rolling onto the roof crushes the cab,
  and the frame shudders and wobbles for a moment after each blow. Every part of the truck (paint, glass, lamps,
  the engine) bends with it in the vertex shader, and finer dents and crinkles are pressed into the panels on top.
  Panels work loose before they go: the bonnet pops and buckles up, doors and bumpers hang and flap at speed, then
  break off (mirrors, bumpers, light bar, spare tyres, doors, bonnet) keeping the shape they were crushed into.
  Windows craze into a web of cracks and then burst out in a shower of glass; headlamps and tail lights smash,
  flicker and go dark (at night their beams go too). Hard hits throw off flakes of paint and bits of trim, a holed
  radiator streams white steam before the oil smoke starts, and a truck on its side or roof grinds along in sparks.
  A hard hit on a wheel bends it (the truck pulls to that side), and a harder one tears it off. Volcanic bombs and
  boulders do damage too. Damage costs power and top speed; at 100% the truck is totaled, coasts to a stop and is
  out (DNF), unless it rolls over the finish line first. A big smash on the player's truck plays for a moment in
  slow motion.
- **Wrecks explode**, every time: however a truck is totaled (smashed up, the engine blown, caught by the lava) it
  burns for a second or two and then its fuel tank goes up. The fireball throws the truck up and over, bulges the
  body, blows out the glass and most of what is still bolted on, and leaves the wreck burning along its whole
  length. A blown engine's second explosion lands inside its slow-motion shot.
- **Explosions**: boiling fireballs that roll upwards and cool from white-hot through orange into a black smoke ball,
  a shock ring along the ground and a heat shell, flame tongues, shrapnel sparks and long-burning embers, a dust
  ring, a smoke column, a scorch mark left on the ground, a flickering flash of light and a camera shake that
  falls off with distance.
- **Engine bay**: with the bonnet popped or gone you see the engine: a 90-degree V8 with ribbed red valve covers,
  a cast intake and runners, a distributor with red plug leads, heat-tinted headers into collectors, the front
  drive (crank damper, water pump, alternator, power steering pump, idler and tensioner on a serpentine belt),
  a radiator with a shrouded fan, hoses, battery, reservoirs and wiring. It rocks on its mounts, the pulleys and
  fan turn with the revs, and the headers glow at high revs and in a fire.
- **Boost**: the camera shakes hard in the last 10% of the tank. Running it dry at full boost blows the engine one
  time in five: slow motion, bonnet, pistons and a valve cover out, fire and smoke, and the truck is totaled.

`tools/truck/split.py` cuts the breakable parts out of the baked truck models.

URL options: `?race=caldera|village|summit|eruption`, `&weather=clear|cloudy|lightrain|rain|heavyrain|storm|fog|snow|blizzard`, `&time=morning|day|evening|night` (`&anywx` ignores the track's climate), `&ai=N`, `&laps=N`, `&diff=easy|normal|hard`, `&cam=...`,
`?q=lite|low|medium|high|ultra`, `?sub=N` (physics substeps), `?nofog`, `?noshafts`, `?nodof`, `?noskid`, `?fps=N`, `?auto` (autopilot), `?blow` (force an engine blow), `?lose=0..3` (tear that tyre off the player's truck), `?at=N&yaw=R&ram=V` (crash test), `?dent=front:22,left:14,top:9` (hit the player's truck that hard on those sides, from 1 s in), `?boomt=S` (a wreck's tank goes up S seconds after it is totaled), `?cine=A&cined=D&cineh=H&cinel=L` (the wreck camera at a fixed angle, distance and height, for damage shots), `?lava=N` (Eruption: start the lava N m behind the truck placed with `at`), `?screen=quick|world|settings` (open on that menu), `?breakao` (fake a black picture from the ambient occlusion pass, to check the start-up fallback; `?breakao=all` fakes one from the whole effect chain), `?trace` (log truck progress), `?look=x,y,z,tx,ty,tz` (a fixed camera, for scenery shots), `?still=N` (render one frame after N simulated steps,
used for headless captures).

## Code

`tools/physics_check.mjs` runs the truck on flat ground without a browser (`node tools/physics_check.mjs`) and prints
ride height, droop, drop landings, body roll and what happens when a tyre is torn off.

`src/main.js` (app state and loop), `world.js` (terrain, materials, lava), `track.js` (track geometry
queries), `vehicle.js` (truck physics and visuals), `ai.js` (opponent drivers), `race.js` (grid, laps,
respawns, results), `camera.js` (the TV camera checks its line of sight and moves when terrain or a building gets in the way),
`hazards.js` (bombs, boulders, the Caldera lava breakout), `eruption.js` (Eruption's heaves, fissures, crater leap, lava fountains, lava flow and road rocks), `ultra.js` (height fog, sun shafts, depth of field, tyre marks), `weather/` (sky, time of day, rain, snow, lightning, wet surfaces, truck lights), `damage.js` (zones, parts, glass, lamps, fire), `softbody.js` (the crumple lattice and its shader patch),
`lite.js` (the Lite preset's texture cuts, streaming and blob shadows), `engine.js` (the procedural engine bay), `explosion.js` (fireballs, shock rings, scorch marks), `crash.js`, `fx.js` (smoke, fire,
motion blur), `input.js` (keyboard, gamepad, touch, tilt), `ui.js` / `ui.css` (menus,
HUD), `menu.js` (the stills behind the menus and the animated track map), `settings.js` (presets and saved settings), `props.js` and `village.js` (scenery). The desktop
wrapper is `electron/main.cjs`, and `electron/installer.nsi` builds the installer.

**If the picture is black.** High and Ultra add ambient occlusion (n8ao). Its last step copies the result into the
post-processing buffer with the depth test left on, and on some drivers (NVIDIA through Direct3D, which is what the
Windows app uses) every pixel of that copy fails the test, so the whole frame came out black with no error anywhere.
`main.js` turns the depth test off on that copy. As a safety net the start-up frame drawn behind the loading screen
is read back: if it is black, the optional effects are switched off one at a time until there is a picture (and if
it is none of those, the game draws without the effect chain at all), and Settings says which. The desktop app also writes `%APPDATA%\Gravel Riot\gravel-riot.log` each run: the graphics
cards found, warnings and errors from the game, and any graphics process that died.

## Truck and environment

- **Truck**: the "Ridgeline" trophy truck, modelled procedurally in Blender (`tools/truck/build.py`), with
  2K PBR atlases baked by `tools/truck/bake.py` and a 23k-triangle LOD (`tools/truck/lod.py`) for
  distant opponents.
- **Environment**: CC0 textures, HDRI and props from Poly Haven and ambientCG (see each `LICENSE.txt`),
  triplanar rock on cliffs, animated lava with bloom, a volcanic plume, wheel dust, drifting ash and embers,
  N8AO ambient occlusion, ACES tone mapping.

## Regenerating assets

Needs Blender as a Python module (`pip install bpy`), numpy, scipy, pillow, and the downloaded CC0 assets
(`ASSETS=/path/to/assets`).

```bash
python tools/world.py             # heightmap, masks, track + lava data -> public/world
python tools/textures.py          # procedural sprites / detail maps -> public/textures
python tools/import_assets.py     # Poly Haven / ambientCG maps + HDRI -> public/textures/ext, public/env
python tools/pack_terrain.py      # pack terrain sets into albedo+rough / normal+AO pairs (16-texture GPUs)
python tools/import_village.py    # village building materials -> public/textures/ext/v_*
python tools/decimate_props.py    # game-budget rock/prop models -> public/models/env
python tools/truck/bake.py        # truck model + baked textures -> public/models/truck*
python tools/truck/lod.py         # low-poly truck for distant opponents
python tools/truck/split.py       # breakable parts (run after bake.py and lod.py)
node tools/lite_models.mjs        # the Lite preset's truck and props (needs gltf-transform, meshoptimizer, sharp)
```
