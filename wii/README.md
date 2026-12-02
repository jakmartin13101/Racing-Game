# Gravel Riot: Wii edition

A homebrew port of Gravel Riot for the Nintendo Wii, written in C on devkitPPC and libogc (GX graphics,
WPAD controllers, ASND sound). It is a separate codebase from the browser game in `game/`, but it uses the
browser game's own data: the same volcano map, the same four tracks, the Ridgeline trophy truck's handling
numbers, the paints, the drivers and the AI difficulty table.

## What's in it

- **Quick race** on all four volcano tracks: Caldera Loop, Summit Sprint, Ashfall Village and Eruption,
  including the lava jump, the summit bridge, the village houses and Eruption's loop jump and crater leap.
- Up to seven AI drivers (the browser game's field: #7 Okafor, #14 Lindqvist, #3 Navarro and the rest) on
  Easy, Normal or Hard, with the same racing line, braking plan, overtaking and rubber band as `game/src/ai.js`.
- The trophy truck: engine and gears, boost tank, handbrake, slope gravity, jumps and landings.
- Eight paints, race numbers on the doors, light bar, roll cage and stripes, so every truck is easy to tell apart
  even at a distance.
- HUD with position, lap or progress, time, speed, gear, rev bar, boost bar and a minimap; chase, far and hood
  cameras; pause menu and results screen.

Not ported yet: damage, weather, the Kai'ele island region, World Race mode and online play.

## Built to fit the Wii

The Wii has 88 MB of RAM, a 729 MHz CPU and a fixed-function GPU, so the renderer works like a low-spec game:

- The map is streamed as 96 m terrain tiles around the camera, built when they come into view and freed when
  they've been out of view for a few seconds. Near tiles use 6 m cells, middle ones 12 m and far ones 24 m.
- Past 560 m there's a single coarse 48 m mesh of the whole map, under distance fog that ends at 2.1 km.
- Textures are small 8-bit greyscale tiles tinted by baked vertex colours, with mipmaps, so distant ground uses
  tiny blurred versions automatically.
- Lighting is baked into vertex colours; there are no shaders or real-time shadows (just a dark blob under each truck).
- Trucks have three levels of detail: the full model up close, a simpler one past 55 m and a box with wheels
  past 180 m. Things outside the view are culled before they're sent to the GPU.
- Physics, AI and drawing run at a fixed 60 steps a second.

## Controls

The game picks the layout from what's plugged in. Steering is shown at the bottom left of the HUD.

**Wii Remote held sideways** (D-pad on the left)

| | |
|---|---|
| Steer | D-pad left/right, or tilt the remote like a wheel |
| Swap D-pad / tilt steering | MINUS (also in the menu: *Remote steering*) |
| Accelerate | 2 |
| Brake / reverse | 1 |
| Boost | B |
| Handbrake | A |
| Camera | D-pad up |
| Pause | PLUS |

Tilt can be inverted in the menu if it feels backwards.

**Wii Remote + Nunchuk**

| | |
|---|---|
| Steer | Nunchuk stick |
| Accelerate | A |
| Brake / reverse | B (trigger) |
| Boost | Z |
| Handbrake | C |
| Camera | D-pad up |
| Pause | PLUS |

**GameCube controller**: stick to steer, A accelerate, B brake, X boost, R handbrake, Y camera, START pause.

HOME exits back to the Homebrew Channel.

## Playing it

The easiest way to get it is the `gravelriot-wii.zip` from the **wii-latest** release (or from the
*Build Gravel Riot for Wii* workflow run's artifacts). Unzip it onto the root of an SD card, which creates
`apps/gravelriot/`, and launch it from the Homebrew Channel.

**In the Dolphin emulator**: *Open* `apps/gravelriot/boot.dol` (or `wii/gravelriot.dol` after building). In
*Controllers*, set Wii Remote 1 to *Emulated Wii Remote*; for tilt steering map *Tilt* to keys or a stick, or
attach an emulated Nunchuk and use its stick.

## Building

You need devkitPro's devkitPPC with libogc. The simplest way is their Docker image:

```sh
cd wii
docker run --rm -v "$PWD":/src -w /src devkitpro/devkitppc sh -c "make && make package"
```

That writes `gravelriot.dol` and `dist/gravelriot-wii.zip` (the Homebrew Channel folder with `meta.xml` and
`icon.png`). With devkitPro installed locally, plain `make` and `make package` work the same way, and
`make run` sends the .dol to a Wii over the network with `wiiload`.

`.github/workflows/wii.yml` does the same build on every change under `wii/`.

### Game data

`data/world.bin` and `data/tracks.bin` are generated from the browser game's map and tracks and get linked
into the .dol. Regenerate them after changing the map or tracks in `game/`:

```sh
python3 wii/tools/export_world.py      # needs numpy and Pillow
```

It downsamples the 2049² heightfield to 513² (6 m), bakes the ground colours and lighting, and samples the
road heights at full resolution.

### PC preview

`pc/` builds the same game code on Linux against software OpenGL (OSMesa) instead of GX, so frames and races
can be checked without a Wii:

```sh
cd wii
make -C pc                 # needs libosmesa6-dev
pc/preview shots out/      # title, menu, three moments on each track and truck close-ups, as .ppm
pc/preview sim             # every track raced headless with the AI in all eight seats
```

## Code map

| File | What it does |
|---|---|
| `source/wii_main.c` | Start-up, video mode, main loop, reset/power buttons |
| `source/wii_gfx.c` | GX drawing layer (one vertex format, display lists, fog, textures) |
| `source/wii_input.c` | Wii Remote, Nunchuk and GameCube controller layouts |
| `source/wii_audio.c` | Engine note and beeps through ASND |
| `source/game.c` | Menus, HUD, cameras, race flow |
| `source/render.c` | Streamed terrain, roads, lava, buildings, start gantry |
| `source/truck.c` | The procedural trophy truck and its levels of detail |
| `source/car.c` | Truck physics |
| `source/ai.c` | AI drivers |
| `source/race.c` | Grid, laps, standings, respawns |
| `source/world.c` | Map and track data, height lookups |
