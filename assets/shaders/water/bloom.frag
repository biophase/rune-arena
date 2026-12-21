#version 330 core

in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uStep;

vec3 bright(vec2 uv) {
    vec3 c = texture(texture0, uv).rgb;
    float peak = max(c.r, max(c.g, c.b));
    return c * smoothstep(0.65, 1.55, peak);
}

void main() {
    vec2 uv = fragTexCoord;
    vec3 glow;
    if (uStep == vec2(0.0)) {
        // Threshold before reducing resolution to keep thin highlights.
        vec2 d = 0.5 / vec2(textureSize(texture0, 0));
        glow = 0.25 * (bright(uv + d) + bright(uv - d)
                     + bright(uv + vec2(d.x,-d.y)) + bright(uv + vec2(-d.x,d.y)));
    } else {
        // Symmetric Gaussian, pairing adjacent samples with bilinear filtering.
        glow = texture(texture0, uv).rgb * 0.227027;
        glow += (texture(texture0, uv + 1.384615 * uStep).rgb
               + texture(texture0, uv - 1.384615 * uStep).rgb) * 0.316216;
        glow += (texture(texture0, uv + 3.230769 * uStep).rgb
               + texture(texture0, uv - 3.230769 * uStep).rgb) * 0.070270;
    }
    finalColor = vec4(glow, 1.0);
}
