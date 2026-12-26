#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec4 uFrame; // atlas pixels, xy = top left, zw = size
uniform vec2 uSpan;
uniform int uArcane;
uniform float uFlash;

// Preserve the brightness structure of the original sprite using the violet
// shadow, facets and glints sampled from arcane_rune_object.
vec3 arcane(vec3 color) {
    float y = dot(color, vec3(0.2126, 0.7152, 0.0722));
    if (y < 0.22) return vec3(85, 19, 123) / 255.0;
    if (y < 0.42) return vec3(129, 34, 178) / 255.0;
    if (y < 0.62) return vec3(149, 44, 198) / 255.0;
    if (y < 0.79) return vec3(209, 103, 243) / 255.0;
    return vec3(255, 230, 255) / 255.0;
}

void main() {
    vec2 p = fragTexCoord * vec2(textureSize(texture0, 0));
    vec4 sum = vec4(0.0);
    float total = 0.0;
    // Integrate in premultiplied alpha to avoid a dark fringe. Outside the
    // original tile the sample is transparent, even over another atlas cell.
    for (int i = -12; i <= 12; ++i) {
        float s = float(i) / 12.0;
        // Favor the center so the small flame still reads at peak speed.
        float weight = (i == 0 ? 5.0 : 1.0) - 0.8 * abs(s);
        total += weight;
        vec2 q = p + (0.5 * s) * uSpan;
        if (all(greaterThanEqual(q, uFrame.xy)) && all(lessThan(q, uFrame.xy + uFrame.zw))) {
            vec4 texel = texelFetch(texture0, ivec2(q), 0);
            vec3 color = uArcane != 0 ? arcane(texel.rgb) : mix(texel.rgb, vec3(1.0), uFlash);
            sum += vec4(color * texel.a, texel.a) * weight;
        }
    }
    finalColor = (sum / total) * vec4(fragColor.rgb, 1.0) * fragColor.a;
}
