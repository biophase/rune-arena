# OGAN (Rune Arena)

**[Steam Playtest and multiplayer setup](STEAM_PLAYTEST.md)** covers what works now,
local internet-condition testing, packaging and the checklist for Valve approval.
See [network test results](docs/NETWORK_TESTS.md) for measurements and test commands.

## Play with bots

Choose **Play → Local game**, open **Manage Bots**, and add up to eight bots.
Click a bot’s personality, difficulty or team to cycle it. Auto balances around
human players and fixed team choices. Pair **vanguard** with **duelist** for a trained Castle Charge team, or
try **tactician** with **pyromancer** for more area control and fire spells.
Return to the lobby and click **Start Match**. A solo host can start with bots.
For multiplayer, choose **Room preview** on one computer or **LAN games** on a local
network. Network lobbies have eight seats including the host. Everyone needs
the same build ID and network protocol (currently 21).

Every interactive match opens with ten seconds to choose skills at your castle.
Chat counts down from 10 to 1. Players and bots stay at spawn until the castle
menu closes, **Match Start** appears and the round clock starts. Headless matches
skip the countdown.

Try **twinlane_grass** for a version of Twinlane with cover in both lanes.
Tall grass hides you from enemies on the battlefield and minimap. Your team
can always see you. Moving grass hints at hidden players. Each living wizard
spots opponents in their own tile and the eight adjoining tiles for the whole
team. Runes remain visible through the blades and grant no sight. Casting a
rune, attacking or drinking a potion reveals you for 0.8 seconds, including
a short fade back into cover.

Each enemy wizard kill sends **50 energy** (half a Catalyst) straight to the
killer’s castle in every mode. Press **Tab** near your castle to spend skill
points. At castle level 2, **Health** raises maximum HP from 100 to 130 and
**Mana** raises maximum mana from 50 to 65. Each costs one point. Equipping or
removing either skill keeps the same percentage of the resource, rounded to
whole HP. Respawns give full health and half mana. **Unequip All** refunds
runes, Weapon Mastery and both upgrades. You keep your Catalyst charges,
gear, items and cooldowns.

The HUD and results show teams in map order, left to
right (top first for vertically aligned castles). The in-match scoreboard shows
your team's equipped runes, positive catalyst and item counts, weapons, Grappling
Chains, Weapon Mastery, Health and Mana upgrades beside each name. Dark wedges show remaining cooldowns.

At the end of a match, **Victory**, **Defeat** or **Draw** appears over the
arena. Select **Statistics** to see team scores and the match timeline, or
**Lobby** for a rematch in the same room, or **Main menu** to leave.
**Enter** switches between the card and statistics.
**Esc** goes back from statistics and leaves the match from the result card.

**Arcane** unlocks alongside Earth at castle level 2. Both cost 7 mana and have
separate six-second cooldowns. Use Arcane to claim a 3×3 area, fill an altar
slot or cast **Fire Explosion** or **Rolling Band**.

Place Fire first, then Arcane in any of the eight neighboring cells. Fire
travels five tiles directly away from Arcane, including on diagonals. It passes
through obstacles and units for 0.30 seconds, then releases Fire Flower’s wave
and leaves burning embers. The wave deals 24 damage once per enemy.
Consuming an Arcane rune leaves one violet puff at its cell, even when the
placement completes several spells. The puff lasts 0.8 seconds and never
delays a spell.

For **Rolling Band**, place Earth first, then Arcane directly beside it on
the same row or column. The stones roll from Arcane through Earth for up to
six tiles, including the two rune cells. Water, solid scenery and active
Ice Walls cut the band short. A wall raised later severs the remaining path.

The band lasts **45 seconds**. Follow the moving stones for **3.25×** walking
speed along the band. Only the caster's team gets the boost. Standing still,
walking against the flow and crossing sideways work as usual. On a diagonal
only the forward component speeds up. Overlapping bands never stack. The
small studs show the team and violet afterimages mark boosted wizards.

For **Breach**, place Earth first and Fire directly beside it on the same row
or column. The drill forms on Earth for 0.8 seconds and flies away from Fire.
It accelerates to 1.25× Fire Bolt speed and reaches 16 tiles beyond
Earth. Reversing the rune order still casts Hot Earth Spray.

The bit stops on the first solid target or enemy wizard. It drills in place
for up to 3.8 seconds, dealing 75 damage to a wizard or 150 to a hostile
Ice Wall segment, Fire Flower or Mana Crystal. Step clear of the contact point
to break the bit and cancel the remaining damage. Friendly wizards can pass
through it. Friendly structures, scenery and castles block it without taking damage.

For **Mana Crystal**, place Water directly above and below a Catalyst in a
vertical line. Any of the three runes can be placed last. Use a Catalyst
outside your castle’s charge area. Adjacent Water runes still cast Ice Wave
immediately.

Once the crystal forms, friendly wizards within 2.5 tiles regenerate mana at
1.75× their usual rate. The crystal icon has no timer. It disappears
when you leave the area or the last nearby crystal breaks. Overlapping
crystals give the same bonus, and mana potions still add their usual amount.
The team crest marks the basin. Enemies can destroy it by dealing 300 damage.
Otherwise it lasts until the match ends.

With an empty primary weapon slot, use the primary attack outside rune placement
to cast **Magic Wave**. It costs no mana, deals 5 damage and pushes enemies up to
one tile over about 0.17 seconds, slowing to a stop. It reaches 8 pixels farther than a sword and recharges in 2.625 seconds.

The **staff** has the same reach and knockback and recharges in 1.5 seconds. Its gray wave can draw
power from either team's active Fire, Water, Earth or Arcane rune. The swing
checks the entire rune tile. If several overlap, it sweeps counterclockwise
from the clockwise edge of your aim and takes the first. The orb flies along
your aim and leaves the rune in place. **Arcane costs 5 mana and travels up to
4 tiles.** Fire, Water and Earth cost 1 mana and travel up to 8 tiles.
Without a rune or enough mana for the first rune, the gray wave still hits.
Hover over the staff in the HUD to see each rune’s effect and mana cost.

| Rune | Orb effect |
| --- | --- |
| Fire | Passes allies. Deals 8 damage on impact and burns enemy wizards and damageable units for 2 HP per second for 4 seconds. Further staff hits refresh the burn. |
| Water | Restores 6 mana to an ally. Drains 5 mana from an enemy, applies Ice Wave's 25% slow for 4 seconds and plays Volatile's electrical effect. |
| Earth | Passes enemies and heals the first allied wizard for 10 HP. |
| Arcane | Blinks you to impact or maximum range. It can cross water. A water landing cancels the blink. At a solid or another wizard it backs up just enough to fit, up to half a tile. |

With cheats enabled, use `/spawn staff` to try it. The
[orb settings](src/game/staff_orb.h) control range, mana and impact values.

A sword, hammer or Tide Hook replaces the wave. A Grappling Chain leaves it available.
Weapons are picked up only when your main slot is empty. Press **F1** to drop
your weapon at your feet and pick up another. You can reclaim your own drop
after stepping away. Rebind **Drop Main Weapon** under **Settings → Controls**.

Vases roll their loot tables without reserving equipment for the match. On death,
you drop your sword, hammer, staff or Tide Hook for either team to pick up. You keep your Grappling
Chain and potions, and respawn with Magic Wave.

**Tide Hook** has the sword’s reach and swings at 75% of its speed. A hit deals
7 damage and pulls an enemy up to 10 pixels closer. The swing recharges in
0.75 seconds. Each of the four primary weapons has an equal share of the
shared vase table’s primary weapon rolls. For testing, enable cheats and use
`/spawn tide_hook` and `/spawn grapple`.

With the Tide Hook in your main hand and the Grappling Chain in your off hand,
use the grapple binding to follow a moving wizard. The target can keep moving
and attacking. You can also anchor to solids, including dummies and Fire Flowers.
Pulls stop at contact, an obstruction, eight tiles of travel or 1.28 seconds.

**Weapon Mastery** costs one skill point at your castle. Unequip it there to
refund the point. When the gold chain around your weapon shines, hold your
primary attack for **1.5 seconds**. The frame dims and a bar fills above
the HUD. When the weapon and its HUD icon glow gold, release to use the
special. Release early to swing normally.

| Weapon | Special | Effect | Cooldown |
| --- | --- | --- | --- |
| Sword | Sword Dash | Dash up to three tiles and deal 8 damage once to each enemy along the slash. Water, walls and solid scenery stop you. Gain +25% movement and +50% attack speed for 3 seconds after the dash. | 10 s |
| Hammer | Heavy Strike | Slam for 18 damage and stun enemies in the impact area for 1.5 seconds. | 15 s |
| Tide Hook | Reel In | With a Grappling Chain equipped, pull an ally or enemy to you. Fixed anchors stop the throw. | 10 s |
| Tide Hook | Wide Swing | Without a chain, sweep a wider arc at 1.5 times the normal reach, dealing 7 damage and pulling enemies slightly closer. | 10 s |

Both Tide Hook specials **maim** enemy wizards for 8 seconds. They move at 75%
speed and lose 1 HP per tile they walk or dash. Forced pulls and knockback are
free of this extra damage. Another hit refreshes the duration without stacking.

Both attack timers must be ready to charge. Using a special clears the normal
cooldown. You can swing again as soon as the current strike finishes. The chain
refills clockwise during the special cooldown, which persists through equipment
changes. Both Tide Hook throws deal 7 damage once to an enemy and zero to an ally.
Enemy dummies and Fire Flowers take the hit but remain rooted.
The off-hand grapple keeps its own eight-second cooldown. Only one chain can be
in flight per player. Magic Wave and the staff have no special.

The tables under the castles show kills, deaths and assists. Damaging an enemy
within 10 seconds of a teammate killing them earns one assist. The minimap shows
both teams, with a white ring around your wizard and hollow circles for fallen players.

**Castle Charge** is the third mode under **Match Settings**. Fill every slot of an
altar with runes, collect its Catalyst and place the Catalyst within five tiles of
your own castle. Dying costs you all the Catalyst charges you're carrying.
Deposited Catalysts keep adding energy, a total of 100 each over 30 seconds. The first
team to reach level 5 wins. At timeout the higher total energy wins, including
partial deposits. Equal totals or both castles reaching level 5 on the same tick
are draws. The zone stays open in this mode. Twinlane, Islands and Default
have altars. Most Kills and Best Of retain their kill objectives.

## Compare scenery shadows

The game, editor and Twinlane water study use projected scenery shadows by
default. They build a shared texture from the resting silhouettes of trees,
columns, vases and castles when the graphics load. Press **F8** to compare
with the original shadows. **F9** toggles the dimming of water caustics
under scenery independently. Both switches reset on exit. Unit and pickup
shadows stay unchanged.

## Map editor

Build and launch the standalone window from the project root.

```sh
cmake -S . -B build
cmake --build build --target editor --config Release -j4
./build/editor --map twinlane
```

With Visual Studio, launch `build\Release\editor.exe --map twinlane`.
Use **New** or **Save as** to make a copy for experiments. Paint grass, water or
stone and the edges update as you drag. Pick a vase and choose **Edit drops** to
customize that variant on this map. Click **Apply**, then **Save**. Other variants
and maps keep the shared defaults. **F1** shows the controls.

See the [map editor guide](docs/editor.md) for map files, shortcuts, drop chances
and adding more assets.

## Run without a display

After building, run these from the project root. On Windows use
`build\Release\rune_arena.exe` and pass that path with `--binary` to the Python tool.

```sh
./build/rune_arena --headless --mode castle --map twinlane --seconds 300 --seed 10 \
  --red balanced,duelist --blue guardian,berserker --results build/match.json --trace build/trace.jsonl

python3 tools/bot_lab.py tournament --players balanced,guardian,duelist --maps islands,twinlane \
  --rounds 2 --team-size 2 --out build/league

python3 tools/bot_lab.py evolve --population 8 --generations 4 --base balanced \
  --opponents balanced,guardian --maps islands,twinlane --validation-maps default --out build/training
./build/rune_arena --profiles build/training/profiles.json --windowed
```

See the [bot guide](docs/bots.md) for all options, training and replay details, the
decision tree, trait definitions and tests. The tournament tool uses only Python's
standard library. Use a fresh output directory for each experiment. Open
`build/league/report.html` to explore standings by map and replay close losses.

## Build

Single-configuration builds default to Release. Use `-DCMAKE_BUILD_TYPE=Debug` for an unoptimized build or `-DCMAKE_BUILD_TYPE=RelWithDebInfo` for profiling with symbols.

build on mac:
```
cmake -S . -B build
cmake --build build -j4
./build/rune_arena
```

Windows (Visual Studio 2022):
```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\rune_arena.exe
```

Linux / Ubuntu
```
sudo apt update
sudo apt install -y build-essential cmake pkg-config libasound2-dev libx11-dev libxrandr-dev libxi-dev libgl1-mesa-dev libglu1-mesa-dev libxcursor-dev libxinerama-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build
cmake --build build -j4
./build/rune_arena
```

### OGAN menu logo

Tune `LogoSettings` in `src/ui/menu_logo.h` and rebuild. The white logo holds
for 3400 ms by default. Set `randomize_idle` to `true` for a fresh 4000–10000 ms
hold each cycle. Each transition uses two `glitch_ms` steps. The elemental
hold uses `rune_ms`. Slice height and maximum offset are in source pixels.
Set `bloom` to zero for the unlit artwork.

The menu loads the aligned `assets/OGAN-White.png` and `OGAN-Elemental.png`
and caches all six frames at native resolution.

### Animated menu background

Open [menu_background.psd](assets/menu_background.psd) in Photoshop and choose
**Window → Timeline** to inspect the 144 frames of the 12-second loop.
The **Near rune** and **Far rune** groups cycle through 48 and 36 fire
cels respectively, with separate layers for embers and reflections.
The **Hand** group has 72 cels with the light masked by the cuff and fingers.
**Layer 19** drifts behind the distant wizard and **Layer 18** passes in
front. Keep the original layer names and leave **Layer 17** and **Layer 8**
hidden as references.

The game draws `assets/menu_background.png` and overlays the animation from
`assets/menu_animation/`. If those files are missing, the still painting
remains visible. Photoshop rounds frame times to hundredths of a second.
Keep the repeating 0.08, 0.09, 0.08 second delays for 12 fps. The game
uses the exact average rate. Save the PSD with the first frame selected,
then run these commands from the repository root.

```sh
npm install --prefix build/menu-tools --ignore-scripts ag-psd@34.2.9 pngjs@7.0.0
NODE_PATH="$PWD/build/menu-tools/node_modules" node tools/export_menu_animation.cjs
cmake --build build --target rune_assets
```

Restart the game to reload the textures. Node is only needed to regenerate
`atlas.png` and `frames.json`.

### Team colors and sprite sheets

Paint team accents with the exact blue swatches in column 0 of
[`player-colors-map.png`](assets/player-colors-map.png). Each row pairs a blue
with its red equivalent in column 1. The game builds the red textures at load
time and keeps all other colors unchanged.

From the repository root, export the 32×32 and 128×128 sheets with
`aseprite -b --script assets/aseprite_export_sheets.lua`. This includes the hidden
`Layer 2` trim only on `earth_emitter` and leaves both source files untouched.
The export writes the PNGs and `*_aseprite.json` files. If tags move, update the
frame coordinates in `sprite_sheet.json` or `sprite_sheet_128x128.json` too.
The 32×32 runtime file supplies the corner masks, separate land and water
sequences, facing aliases, playback order and links to the modular plant sheets.
Those are absent from the Aseprite frame tags.

Each ordinary rune has `_object`, `_border` and `_sparkles` tags in the source.
Their cels are linked to the combined idle frames. Fire Explosion draws only
`fire_rune_object` during flight. Its `arcane_spark` and `arcane_shard` animations
live in the **Arcane particles** group. The **Arcane puff** group contains the
vapor, flash and stars for `arcane_puff` at 100 ms per frame. The consumption
sound is chosen from `Arcane_AttackF1.wav` through `Arcane_AttackF3.wav`.

The [Mana Crystal sources](assets/mana_crystal_modular) contain the layered
32×64 animation, its eight transparent electrical arc clips, and a 32×32
sheet for the status icon and mana particles. The first five 50 ms birth
frames leave room for the two moving `water_rune_object` sprites. They meet at
the center of the bottom tile on frame 6. The crystal forms around the charge
there, then rises 26 pixels to the first idle pose. **Facet shine** lights the
planes and **Edge glints** picks out individual bevels. Move both layers with
the crystal when editing the hover.

The [sound cues](src/spells/mana_crystal.cpp) use the replicated animation
clock. The flash lands at 250 ms, the facets ring at 400 ms and the ambient
loop starts when the crystal activates. The first crack and shatter are
150 ms apart. Keep a uniform frame duration within each tag and align the
cues if you retime the animation. Run `bash assets/build_modular.sh mana_crystal`
to export the visible layers together. Both sheets are appended at load time,
so existing atlas coordinates stay unchanged.

Run `bash assets/build_modular.sh breach` to re-export the layered
[Breach source](assets/breach_modular/breach_96x96.aseprite). The runtime
composes the formation with the bare rune sprites, stretches the exhaust
with speed, crops the spinning bit at the impact point and overlays the
rock spray. The 16 formation frames run at 50 ms each. The remaining tags
use 40 ms frames. Keep those timings in sync with [the spell](src/game/breach.h).

Run `bash assets/build_modular.sh rolling_band` to re-export the layered
[Rolling Band source](assets/rolling_band_modular/rolling_band_32x32.aseprite).
Keep the six stone variants in the same order across the rise, stone and fall
tags. The game moves these plates over the bed and animates the vents and
motes separately. The [trail shader](assets/shaders/rolling_band_trail.fs)
outlines samples of the wizard's actual pose.

The wizard’s hidden `staff` layer uses the sword attack tags in
`128x128_modular/wizzard_128x128.aseprite`. The unarmed attack uses `FX_alt`.
Run `bash assets/build_modular.sh staff_magic` to export the separate
[staff effects](assets/staff_magic_modular/staff_magic_64x64.aseprite).
Keep the nine `staff_wave` frame times aligned with the east sword swing.
The crescent pivots at the left edge, halfway down. The other tags use the
center 16×16 pixels. The game samples the four `*_rune_border` sprites at
load time to tint the crescent and orb, then draws the glass highlight.
Both swings use `magic-wave.ogg`. See the
[sound credits](assets/sfx/spell-credits.txt) for the Magic Wave, Hot Earth
Spray, Breach, Rolling Band and Mana Crystal sample sources.

The wizard’s hidden `tide_hook` layer shares the walk, idle and eight sword
attack tags. Its [Blender source](assets/3d/tide_hook.blend) has a keyed wrist
and IK arm guide. Frames 120–143 roll the hook about its shaft. Frame 144
supplies the pickup and HUD icons. In `sprite_sheet.aseprite`, edit the gold
badge and the ready and charging frames under **Weapon mastery**. The
`weapon_mastery_shine` tag is a transparent overlay on **Mastery glint**.
The staff and hook use distinct right-handed poses for each direction.
Far-side parts are masked in the cels so the body also occludes their glow.
The hidden `hammer_gold` layer follows the eight hammer tags during Heavy
Strike. The four frames in each of `heavy_strike_soil`, `heavy_strike_grass`
and `heavy_strike_stone` are individual debris variants in `sprite_sheet.aseprite`.

To rebake a modified hook, run these from the repository root.

```sh
blender -b assets/3d/tide_hook.blend -o '//../../build/tide_hook/###' -F PNG -f 1..18,20..27,29..37,50..58,60..68,70..78,80..88,90..98,100..108,111..144
aseprite -b --script assets/3d/bake_tide_hook.lua
```

The script downsamples the 512px renders, adds single-pixel outlines, masks
the far arm against the wizard and restores visible fingers. Review both staged documents in `build/tide_hook/`
before transferring changes to the originals. To export only the held layer
after editing the wizard, run the following command and use the sheet export
above for the flight and pickup tags.

```sh
aseprite -b --script-param source_file=assets/128x128_modular/wizzard_128x128.aseprite \
  --script-param source_name=wizzard_128x128 --script-param only_layer=tide_hook \
  --script-param output_dir=assets/128x128_modular/exports --script assets/aseprite_export_layers.lua
```

In `sprite_sheet.aseprite`, edit the crystal under `arcane_rune` and its white
reflections under `arcane_rune_shine`. The `Arcane shine` group separates
`Facets` from `Edge glints` so they can be timed independently. Keep the
overlay frames transparent around the crystal.

### Modular water export

With Aseprite on PATH or `ASEPRITE_BIN` pointing to its executable, run

```sh
assets/build_modular.sh water
```

This exports the `base`, `normal` and `depth` layers of
`assets/128x128_water_modular/128x128_water.aseprite` to the adjacent `exports/`
folder. All three sheets use the same 4×4 layout so the shader can sample them
at identical coordinates. Use `assets/build_modular.sh water256` to export the
older base sheet separately. Keep the 16 untrimmed 128×128 frames in
the `water_floor` tag in mask order. Shallow corners have weights 1, 2, 4 and 8
clockwise from top left. Frame 1 is all deep and frame 16 is all shallow.
See [painting deep water](docs/editor.md#paint-deep-water).

Run `assets/build_modular.sh plants` after editing the three `water_plants_*.aseprite`
files in `assets/water_plants_modular/`. Each tag on the `Plants` layer supplies
one animation. The game and editor append the exported frames to the 32×32
and 32×64 atlases in memory, centering 16×16 plants in an ordinary cell.
The layered `water-contacts.aseprite` is an editable reference for the shader.

Edit the shoreline in [32x32_shore.aseprite](assets/32x32_shore_modular/32x32_shore.aseprite)
and run `assets/build_modular.sh shore`. Each frame matches the grass tile
with the same corner mask. Paint the bank solid on `Footprint` and leave water
transparent. The front edge follows the foot of the bank inside the painted
shadow. On the far side the grass hides the waterline by about two pixels.
The `Bank reference` layer is a guide and stays out of the export.

tree modular export
```
ASEPRITE_DATA_DIR=/Applications/Aseprite.app/Contents/Resources/data /Applications/Aseprite.app/Contents/MacOS/aseprite -b --script-param "source_file=assets/128x128_tree_modular/128x128_tree_modular.aseprite" --script-param "output_dir=assets/128x128_tree_modular/exports" --script-param "source_name=128x128_tree_modular" --script assets/aseprite_export_layers.lua
```

Wizzard 128x128 modular export
```
ASEPRITE_DATA_DIR=/Applications/Aseprite.app/Contents/Resources/data /Applications/Aseprite.app/Contents/MacOS/aseprite -b --script-param "source_file=assets/128x128_modular/wizzard_128x128.aseprite" --script-param "output_dir=assets/128x128_modular/exports" --script-param "source_name=wizzard_128x128" --script assets/aseprite_export_layers.lua
```


Map export (twinlane)
```
ASEPRITE_DATA_DIR=/Applications/Aseprite.app/Contents/Resources/data /Applications/Aseprite.app/Contents/MacOS/aseprite -b --script-param "source_file=assets/maps/twinlane/twinlane.aseprite" --script-param "output_dir=assets/maps/twinlane/exports" --script-param "source_name=twinlane" --script assets/aseprite_export_layers.lua
```




ad852f - v 255
ad852f - v 205

