# Rune Arena

## Play with bots

Host a lobby, choose **Manage Bots**, and add up to eight bots. Click the personality,
difficulty or team to cycle it. Auto balances around human players and fixed team
choices. Pair **vanguard** with **duelist** for a trained Castle Charge team, or
try **tactician** with **pyromancer** for more area control and fire spells.
Return to the lobby and click **Start Match**. A solo host can start with bots.
Everyone connecting to the host needs the same build (network protocol 10).

Every interactive match opens with ten seconds to choose runes at your castle.
Chat counts down from 10 to 1. Players and bots stay at spawn until the castle
menu closes and the round clock starts. Press **Tab** to reopen your loadout
while near your castle. The HUD and results show teams in map order, left to
right (top first for vertically aligned castles). Headless matches skip the countdown.

With an empty primary weapon slot, use the primary attack outside rune placement
to cast **Magic Wave**. It costs no mana, deals 5 damage and pushes enemies up to
one tile over about 0.17 seconds, slowing to a stop. It reaches 8 pixels farther than a sword and recharges in 1.5 seconds.
A sword or hammer replaces the wave. A grappling hook leaves it available.

Vases roll their loot tables without reserving equipment for the match. On death,
you drop your sword or hammer for either team to pick up. You keep your grappling
hook and potions, and respawn with Magic Wave.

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

Set to private network on windows 11
Settings -> Network & Internet -> Wi-Fi -> <current_net> -> Private network


Linux / Ubuntu
```
sudo apt update
sudo apt install -y build-essential cmake pkg-config libasound2-dev libx11-dev libxrandr-dev libxi-dev libgl1-mesa-dev libglu1-mesa-dev libxcursor-dev libxinerama-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build
cmake --build build -j4
./build/rune_arena
```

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

