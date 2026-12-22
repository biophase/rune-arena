# Water floor maps

Both 128×128 PNG sequences follow the Aseprite `water_floor` tag. Frame 01 is the deep basin and frame 16 is the shallow shelf. For frames 02–15 the mask is the frame number minus one. Its shallow corners use bits 1, 2, 4 and 8 clockwise from top left.

Open `normal/normal-01.png` as a sequence in Aseprite and do the same for `depth/depth-01.png`. Copy the cels into separate RGB layers starting on frame 1. Keep both data layers hidden when viewing the base art. Preserve the byte values by avoiding palette conversion and color adjustments.

- **Depth** uses equal RGB channels. Black is the shallow shelf, white is the deepest water. Values are relative estimates from the painting. They have no physical units.
- **Normal** uses the OpenGL convention. Red points right, green points toward the top of the image and blue points vertically up from the water floor. Flat is (128, 128, 255). Sample as linear data and normalize after decoding.

The game and editor use this conversion. The ground plane is XZ and positive Z points down the map.

```glsl
vec3 n = normalize(texture(normalMap, uv).rgb * 2.0 - 1.0);
vec3 floorNormal = vec3(n.x, n.z, -n.y);
float depth = texture(depthMap, uv).r;
float strength = pow(max(1.0 - depth, 0.0), 1.55) * mix(0.68, 1.0, floorNormal.y);
```

The shader lowers the 3D caustic sample by 2.6 noise units at full depth and offsets it horizontally along the floor normal. Run `assets/build_modular.sh water` from the project root after editing the Aseprite layers.
