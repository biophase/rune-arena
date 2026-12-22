#version 330 core

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vFloorUV;
uniform bool uWaterFloor, uFloorMaps;
out vec4 finalColor;
uniform float uTime, uScale, uRandomness, uSharpness, uGain, uLogMix, uMinClamp, uDetail;
uniform vec3 uDrift, uDriftOffset, uBaseColor, uCausticColor;
uniform vec3 uNoiseTransform, uNoiseDrift;
uniform sampler2D texture0;
uniform sampler2D uNormal, uDepth, uOcclusion;
uniform vec3 uOcclusionUV;
uniform float uTextureMix, uWorldPixelsPerUnit;

// Unsigned arithmetic keeps feature points stable across frames and negative cells.
vec3 hash3(ivec3 cell) {
    uvec3 h = uvec3(cell) * 1664525u + 1013904223u;
    h.x += h.y * h.z;
    h.y += h.z * h.x;
    h.z += h.x * h.y;
    h ^= h >> 16u;
    h.x += h.y * h.z;
    h.y += h.z * h.x;
    h.z += h.x * h.y;
    return vec3(h >> 8u) * (1.0 / 16777216.0);
}

// Track squared F1 and F2 together. Only the final pair needs square roots.
vec2 voronoi(vec3 p) {
    ivec3 cell = ivec3(floor(p));
    vec3 local = fract(p) - 0.5;
    vec2 best = vec2(100.0);
    for (int z = -1; z <= 1; ++z)
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
        ivec3 offset = ivec3(x,y,z);
        vec3 jitter = (hash3(cell + offset) - 0.5) * clamp(uRandomness, 0.0, 1.0);
        vec3 d = vec3(offset) + jitter - local;
        float d2 = dot(d,d);
        best = vec2(min(best.x, d2), min(best.y, max(best.x, d2)));
    }
    return sqrt(max(best, vec2(0.0)));
}

float ridge(vec2 distances, float sharpness) {
    // F1 modulates the light. F2-F1 vanishes along cell boundaries.
    float gap = distances.y - distances.x;
    float width = max(fwidth(gap), 0.0001);
    float target = clamp(sharpness, 1.0, 64.0);
    float power = min(target, max(1.0, 1.25 / width));
    float web = pow(clamp(1.0 - gap, 0.0, 1.0), power);
    return web * (power / target) * smoothstep(0.22, 0.83, distances.x);
}

vec2 bend(vec3 p) {
    return 0.16 * sin(1.8 * p.zx + p.y) + 0.064 * sin(3.5 * p.xz + 1.7 * p.zx);
}

// Smoothly interpolate random values in a slowly changing 3D slice.
float noiseLayer(ivec3 cell, vec2 f) {
    float a = mix(hash3(cell).x, hash3(cell + ivec3(1,0,0)).x, f.x);
    float b = mix(hash3(cell + ivec3(0,0,1)).x, hash3(cell + ivec3(1,0,1)).x, f.x);
    return mix(a, b, f.y);
}

float backgroundNoise(vec3 p) {
    ivec3 cell = ivec3(floor(p));
    vec3 f = smoothstep(vec3(0.0), vec3(1.0), fract(p));
    float n = mix(noiseLayer(cell, f.xz), noiseLayer(cell + ivec3(0,1,0), f.xz), f.y);
    return 2.0 * n - 1.0;
}

float backgroundShade(vec3 normal) {
    float shade = 0.90 + 0.55 * normal.z;
    if (uNoiseTransform.z > 0.0) {
        float c = uNoiseTransform.x, s = uNoiseTransform.y;
        vec2 pos = mat2(c, -s, s, c) * vWorldPos.xz;
        vec3 field = (vec3(pos.x, 0.0, pos.y) + uNoiseDrift) * 0.14;
        // Rotate the sampling lattice away from the tile axes.
        field.xz = mat2(0.8, 0.6, -0.6, 0.8) * field.xz;
        shade += uNoiseTransform.z * backgroundNoise(field);
    }
    return max(shade, 0.0);
}

vec3 caustics(vec3 normal, float depth) {
    if (uGain <= 0.0) return vec3(0.0);
    vec3 drift = uTime * uDrift + uDriftOffset;
    vec3 p = vWorldPos * uScale + drift;
    if (uFloorMaps) {
        p.y -= depth * 2.6;
        // Shear the web down each cliff face. Growing the offset with depth
        // also distorts faces where the painted normal is nearly constant.
        float slope = 1.0 - normal.y;
        float cliff = smoothstep(0.10, 0.80, slope);
        p.xz += normal.xz * slope * 0.22;
        p.xz += normal.xz * (2.0 * depth * cliff);
    }
    // A continuous bend keeps the cell edges from looking like straight polygons.
    p.xz += bend(p);
    p.xz += 0.22 * normal.xz;
    vec2 first = voronoi(p);
    vec3 q = 2.13 * p + vec3(5.3, 11.7, -3.4) - drift * vec3(2.8, 1.1, 3.2);
    float primary = ridge(first, uSharpness);
    float detail = 0.0;
    if (uDetail > 0.0) detail = uDetail * ridge(voronoi(q), uSharpness * 0.73);
    float light = primary + detail * (0.11 + 2.2 * primary) + 0.035 * first.x;
    float floorValue = clamp(uMinClamp, 0.0, 0.95);
    light = clamp(light - floorValue, 0.0, 3.0) / (1.0 - floorValue);
    float compressed = log(max(1e-5, 1.0 + 8.0 * light)) / log(9.0);
    light = mix(light, compressed, clamp(uLogMix, 0.0, 1.0)) * max(uGain, 0.0);
    float facing = 1.0 + (uFloorMaps ? 0.18 : 0.7) * normal.x;
    return uCausticColor * light * facing * (1.0 + 0.36 * light);
}

void main() {
    vec3 normal = normalize(vNormal);
    vec3 floorNormal = normal;
    float depth = 0.0;
    if (uFloorMaps) {
        // The normal map's +Y points up the image, toward world -Z.
        vec3 n = normalize(texture(uNormal, vFloorUV).rgb * 2.0 - 1.0);
        floorNormal = vec3(n.x, n.z, -n.y);
        depth = texture(uDepth, vFloorUV).r;
    }
    vec3 emission = caustics(floorNormal, depth);
    // The painted tile stays anchored to the map while caustics drift above it.
    vec3 base = uBaseColor;
    if (uWaterFloor) {
        vec3 floorColor = texture(texture0, vFloorUV).rgb;
        // Undo the composite pass's display transform for the painted floor.
        vec3 linear = pow(floorColor, vec3(2.2));
        base = mix(base, linear / max(1.0 - linear, vec3(0.01)), uTextureMix);
        emission *= uFloorMaps
            ? pow(max(1.0 - depth, 0.0), 1.55) * mix(0.68, 1.0, floorNormal.y)
            : smoothstep(0.31, 0.54, floorColor.g);
    } else if (uTextureMix > 0.0) {
        vec2 uv = vWorldPos.xz * uWorldPixelsPerUnit / vec2(textureSize(texture0, 0));
        vec4 tile = texture(texture0, uv);
        base = mix(base, tile.rgb, tile.a * uTextureMix);
    }
    // Only focused sunlight is blocked. Bloom then follows the remaining light.
    if (uOcclusionUV.x > 0.0)
        emission *= 1.0 - texture(uOcclusion, gl_FragCoord.xy * uOcclusionUV.xy + vec2(0., uOcclusionUV.z)).a;
    vec3 hdr = base * backgroundShade(normal) + emission;
    finalColor = vec4(max(hdr, vec3(0.0)), 1.0);
}
