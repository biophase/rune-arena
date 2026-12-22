# Water study

This standalone C++17 preview uses the project's Raylib desktop backend (GLFW, GLAD and OpenGL 3.3). It requires a graphics context with RGBA16F render targets. The target is opt-in and loads the GLSL files directly from this checkout.

From the repository root, run

```sh
cmake -S . -B build
cmake --build build --target water_demo
./build/water_demo
```

The demo opens on Twinlane using the live game preset. The game renderer draws the terrain, foliage, objects and shadows without running a match. Drag the map or use the arrow keys to pan, scroll over the map to zoom, and press Home to restore the starting view.

Click **Twinlane**, **Water only** or **Plants** to switch backgrounds while keeping your water settings. M switches between the map and open water. P opens the pond. Launch with `--plane` to start on the open surface. D restores defaults. Edits stay in the demo.

In Twinlane, press **Space** to freeze the map and **F8** to compare original and projected scenery shadows. Projected scenery shadows are on by default. Launch with `--original-shadows` to capture the original version. Shadows ease down to a 16-pixel offset over the first eight pixels of water. The shoreline mask prevents the land shadow from repeating below the bank.

Press **F9** on Twinlane to compare caustics in shade while keeping the shadows
visible. Dimming starts enabled. Use `--no-shadow-caustics` for a capture with
full light. At full coverage, trees transmit about 25% of the caustic light
and solid scenery about 10%. The water pass reuses the bloom scratch texture
to draw the rippled silhouettes before shading. It scales only the caustic
light before bloom and skips the mask when no scenery shadows reach water.

## Plant contact study

Run `./build/water_demo --plants` to see the 24 plants over the game's shallow water. Hold **B** for the original sprites, press **F** to toggle foam or **S** to toggle shadows. Press **Space** to freeze time and compare the same frame. Scroll to zoom, drag to pan, and press **Home** to fit the pond. R reloads the shaders and modular sheets in `assets/water_plants_modular/exports/`.

The demo builds a distance field from each plant's opaque pixels. Floating leaves use their outline, stems use their bottom rows, and submerged fronds cast faint shadows without surface foam. Small glints and expanding arcs follow that field. The plant's silhouette also projects up and right like the tree canopies with extra displacement for taller stems. The shader softens and distorts that shadow. This approximates a shallow floor of constant depth. The overlay darkens the rendered water including its caustics.

**Reach** changes how far ripples travel. **Motion** sets the speed of both effects. **Offset** moves the projected shadows and **Refraction** changes their wobble. Effects run at 320×192 regardless of window size and share the water update rate. The demo caches the mask until reload and the overlay between updates. Wind bends upright plants by up to two pixels at the tips. Their bases stay fixed. Hold **B** to stop the sway and hide contacts.

[Open the layered Aseprite example](../assets/water_plants_modular/water-contacts.aseprite) to inspect the two transparent effects separately. It has a four-column grid of 80×80 cells and a six-second loop at 10 fps. Rows contain pads and lotuses, other floating plants, duckweed and pollen, tall reeds and flowers, shorter shore plants, then submerged grasses. This sample is independent of the live shader.

For a fixed-time comparison, run

```sh
./build/water_demo --plants --clean --time 2 --capture after.png
./build/water_demo --plants --clean --time 2 --no-foam --no-shadows --capture before.png
```

## Capture options

For a repeatable comparison, capture the same time with different options. Captures use a hidden window and still need a working display.

```sh
./build/water_demo --clean --time 3 --capture twinlane.png
./build/water_demo --clean --time 3 --solid --capture solid.png
./build/water_demo --plane --clean --time 3 --capture flat.png
./build/water_demo --clean --time 3 --no-bloom --capture no-bloom.png
./build/water_demo --clean --time 3 --waves --half --capture waves.png
./build/water_demo --clean --time 3 --pixel-size 6 --capture pixel-water.png
```

## Tuning

Drag a slider or scroll over it. Hold left Shift while scrolling for finer adjustments. Space pauses animation, Tab hides the panel and R reloads shaders and the water tile. On a shader error the last working programs stay active. Check the terminal for compiler messages. Settings last for the current session.

- **Waves** adds three sine waves and analytic normals. Twinlane keeps a vertical camera to preserve the shoreline. Water only tilts the camera over a 240 × 112 grid.
- **Scale** sets cell density. **Jitter** moves features away from their cell centers. **Sharpness** narrows the filaments. **Detail** controls the smaller web.
- **Pixel size** ranges from 1 to 16 study pixels. In Water only these are screen pixels. On Twinlane 5 study pixels equal one sprite pixel, with a minimum block size of one screen pixel at the current zoom. Scroll one step per pixel. Water, glow and dithering share the grid. Half res reduces the water shading resolution without changing terrain detail.
- **Drift X/Z** moves the pattern across the plane. **Y** moves the slice through the volume, changing the shapes. Changing velocity preserves the current phase.
- **Min clamp** cuts dim light before compression. **Log mix** brings up fine lines and **Gain** drives emission. RGB sliders use linear values. The Bloom button bypasses the glow passes while retaining the strength setting.

## Shallow water texture

The game and all previews load the first frame tagged `shallow_water` in `assets/sprite_sheet_aseprite.json`. The 32 × 32 tile repeats once per terrain tile, anchored in world space. Its RGB values feed the same shading and tone mapping as the color sliders. The final pixel size and caustics can soften its fine details.

**Texture mix** blends the Base RGB sliders (0) with the painted tile (1, the default). Press T to compare the two or start with `--solid`. Transparent pixels and missing tiles use the solid color. For a clear view of the artwork, set Gain and noise Strength to zero, then set Pixel size to 5 in Twinlane.

## Water FPS

The **Water FPS** slider sets the update rate for the water surface, background and bloom. The default is 60 updates per second. Scroll for single steps from 1 to 60 or move all the way left for **Live** (0 in `--water-fps`). The FPS counter at the top still measures the whole application.

The water samples elapsed time at fixed intervals. At 8 FPS it holds each image for 125 ms and skips missed samples when necessary. Changing this rate preserves the speed of the drift. Between updates the renderer reuses the finished texture. A margin lets the camera pan over that texture. If the camera leaves the cached area, the renderer refreshes it at the same sampled time. Edits and shader reloads can also trigger a redraw while paused.

## Background noise

A smooth slice of 3D value noise varies the brightness of the blended base. This layer moves independently of the caustic web and the Waves switch. Waves also adds shading from the tilted surface normals.

- **Strength** controls contrast around 90% brightness. Set it to zero to remove the noise.
- **Spacing** controls the size of the patches. Larger values give broader, lower-frequency variations.
- **Rotation** turns the pattern and its direction of travel in degrees.
- **Speed** multiplies the noise motion. Zero freezes the background in place and negative values reverse it.

To inspect just the background, turn Waves off and set Gain to zero. To see the caustics against a uniform base, turn Waves off and set both Strength and Texture mix to zero.

## Shader choices and cost

`water.vert` passes world position and normal to `water.frag`. Each octave searches a 3 × 3 × 3 neighborhood for the two closest jittered points. The bounded search approximates the full distance field, especially at high jitter. The shader sharpens the inverted F2 − F1 gap to connect the ridges and uses F1 to vary their brightness. The secondary field runs at 2.13× frequency with a different phase and asymmetric drift. Sine distortion, thresholds, emission and drift ratios are artistic choices in place of exact Blender node values.

Two octaves evaluate 54 candidate points per water pixel. Set Detail to zero to skip 27 of them. Half res halves each dimension, cutting water fragment count by about 75% and softening fine lines. The shader limits sharpness using screen derivatives, clamps power inputs and protects logarithms with a positive floor.

`bloom.frag` thresholds the HDR image and applies horizontal and vertical Gaussian passes at half the scene resolution. `composite.frag` adds the glow, applies a Reinhard curve, approximates display gamma and dithers the output. This is a screen-space approximation of Blender glare with its own tone mapping. There is no ray-traced light transport or Blender view transform.

## In-game scale

The game and study share the shaders in `assets/shaders/water/` and the HDR passes in `src/render/water_pipeline.cpp`. The game uses a flat, world-aligned surface. The game and all demo views share the defaults in `src/render/water_pipeline.h`. Increasing scale makes the web finer.

Five study pixels map to one world pixel. At scale 1.40 the primary cell spacing is about 11 world pixels, or 22 screen pixels at normal zoom. At the saved Pixel size of 6, each water texel spans 1.2 sprite pixels (2.4 screen pixels on average at normal zoom). Set Pixel size to 5 for exact sprite-pixel alignment. Each texel uses four field samples and a reduced-resolution bloom pass. The block grid stays fixed on the map when the camera moves. If the shaders or HDR targets are unavailable, the game falls back to the original animated tiles.
