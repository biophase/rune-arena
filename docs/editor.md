# Rune Arena map editor

The `editor` CMake target builds a standalone raylib window with the game's map
loader, object definitions, sprite metadata and terrain rules. See the
[build instructions](../README.md#map-editor). Use the same working directory
for the editor and game so they see the same maps.

## Create a playable map

1. Choose **New** for a grass board between 8 and 256 tiles on each side.
   To start with a shipped map, choose **Open** and then **Save as**. Single PNG
   maps are imported as layered copies when saved.
2. Select **Terrain** and paint grass, water or stone. Four neighboring corners
   determine each transition. The shoreline art is grass against water, so a
   stone path touching water gets a grassy edge. The stone tile remains land.
3. In **Gameplay**, place two **Team spawn** markers on accessible land.
   Place the first blue castle and second red castle using the colored preview
   as a guide. The game scans rows from top to bottom and left to right.
   Use **Mirror X** or **Mirror Y** for symmetric layouts.
4. For Castle Charge, place an **Altar** and one or more **Altar slot** tiles.
   Each slot belongs to the nearest altar within eight tiles along both axes.
   Select either altar asset to see the connections. Red outlines mark slots
   outside the range of every altar. **Map checks** reports unassigned slots
   and missing spawns or altars.
5. Add vases, plants, columns and rocks. Objects occupy a separate layer with
   one object per tile. Painting terrain keeps the objects on top. Right-drag
   with an object selected to remove objects. Erasing terrain restores grass.
6. **Save** the map. A star beside its name means there are unsaved changes.
   Host a new lobby and choose the map, or run a short match from the project
   root after building the game. Replace `River` with the name you saved.

```sh
cmake --build build --target rune_arena --config Release -j4
./build/rune_arena --headless --mode castle --map River --seconds 60 --seed 35
```

Classic is retired from the map picker and the default bot rotation. Its PNG
remains available to historical tests and explicit headless runs.

## Controls

| Action | Input |
| --- | --- |
| Browse assets | Scroll the left panel, click headings to collapse, or use Ctrl+F to search |
| Brush, eraser, fill, filled rectangle | B, E, F, R |
| Pick an asset | I then click, or Alt+click. Hold Shift to pick the terrain underneath |
| Adjust brush size | [ and ] |
| Pan | Middle-drag, Space+drag, H for the hand tool, or drag the overview |
| Zoom, fit, actual size | Wheel at the cursor, 0, 1 |
| Grid, object visibility | G, eye button |
| Undo and redo | Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Shortcuts | F1 |

Command works in place of Ctrl on macOS. A brush stroke, fill, resize or drop
table change is one undo step. Resizing keeps the top left corner and crops the
right and bottom edges when shrinking.

## Customize vase drops

Select a vase in **Vases** or pick it from the map. Choose **Edit drops** on
the right. All instances of that variant on this map use the same table.
A gold dot in the palette marks a custom table.

- **Draws per vase** controls the number of rolls. A count of zero means an
  empty vase. The shared table rolls zero, one or two times with probabilities
  of 45%, 45% and 10%.
- **Outcomes** lists the possible results of each roll. Weights are relative to
  the other rows in that column. Weights of 3 and 1 give chances of 75% and 25%.
  Hold Shift to change a weight by ten. The chance column updates as you edit.
- **Items in outcome** lists everything a selected outcome gives together.
  Use the arrows to choose an item and set the inclusive minimum and maximum
  quantities. For a guaranteed pair of swords, leave one draw row with count 1
  and one outcome with a sword and both quantities set to 2. Give both rows
  positive weights.
- **No drops** sets the draw count to zero. **Apply** updates the map in memory.
  **Restore defaults** removes this variant's override. Save the map to keep
  either change.

The host rolls each vase using its table weights. Unchanged variants use
the shared table in `assets/loot_tables.json`. There are no match-wide
equipment quotas by default.

## Files and asset management

The editor opens Twinlane by default. Use `--map NAME` to choose another listed
map or `--assets PATH` to point to a complete assets directory. By default it
looks in the working directory first and beside the executable second. Running
from the repository root edits project assets. Launching from the build
directory can edit a separate copy. Rebuilds preserve locally modified map
exports there.

A map named `River` uses the following files.

```text
assets/maps/River/exports/
    River-terrain.png
    River-objects.png
    River-loot.json
```

Each PNG pixel is one tile, encoded with the object's RGB `map_key`. Transparent
pixels on the object layer are empty. The JSON file exists only while there
are custom tables. Include it with both PNGs when sharing an edited map.
The editor stages and reloads the layers before installing them. It leaves
Aseprite source files alone. Re-exporting the same map from Aseprite can
overwrite the edited PNGs, so use **Save as** for a separate version.

The palette reads `assets/objects.json`. To add a variant, give it a unique ID,
an unused RGB `map_key` and an idle animation defined on its sprite sheet.
Set `editor_group` for the palette section and optionally `editor_name` for
a short label. Objects without a map key stay out of the placement palette.
Consumables appear as drop choices.

A family can share defaults through a single entry in `templates`. The six
vases use `"template": "vase"`. Object fields override nested template fields
and arrays replace whole arrays. For a new vase, also add its ID to
`bindings` in `assets/loot_tables.json` so it starts with a shared drop table.
Restart the editor after changing the catalog or sprites.
