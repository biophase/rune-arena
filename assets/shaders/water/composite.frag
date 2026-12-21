#version 330 core

in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0, uBloom;
uniform float uBloomStrength;
uniform vec2 uNoiseOrigin;
uniform vec3 uPixelGrid; // Preview width, height and block size in screen pixels.

vec3 sampleLight(vec2 uv) {
    vec3 light = texture(texture0, uv).rgb;
    if (uBloomStrength > 0.0) light += texture(uBloom, uv).rgb * uBloomStrength;
    return light;
}

void main() {
    vec2 noisePos = gl_FragCoord.xy + uNoiseOrigin;
    vec3 hdr;
    if (uPixelGrid.z > 1.0) {
        // Anchor at the top left. Clip partial blocks at the right and bottom.
        vec2 size = uPixelGrid.xy;
        vec2 pixel = vec2(gl_FragCoord.x, size.y - gl_FragCoord.y);
        vec2 block = floor(pixel / uPixelGrid.z);
        vec2 start = block * uPixelGrid.z;
        vec2 extent = min(vec2(uPixelGrid.z), size - start);
        vec2 uv = (start + 0.5 * extent) / size;
        uv.y = 1.0 - uv.y;
        // Sample all four quadrants so thin moving highlights shimmer less.
        vec2 d = 0.25 * extent / size;
        hdr = 0.25 * (sampleLight(uv + d) + sampleLight(uv - d)
                    + sampleLight(uv + vec2(d.x,-d.y)) + sampleLight(uv + vec2(-d.x,d.y)));
        noisePos = block;
    } else {
        hdr = sampleLight(fragTexCoord);
    }
    vec3 mapped = max(hdr, vec3(0.0)) / (1.0 + max(hdr, vec3(0.0)));
    vec3 color = pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2));
    float noise = fract(52.982 * fract(dot(noisePos, vec2(0.06711, 0.005838))));
    finalColor = vec4(color + (noise - 0.5) / 255.0, 1.0);
}
