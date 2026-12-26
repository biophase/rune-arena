#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D elemental;
uniform vec3 tear; // native slice height, max displacement, signed power
uniform int padding;
uniform int pose;

void main() {
    ivec2 size = textureSize(texture0, 0);
    ivec2 p = ivec2(floor(fragTexCoord * vec2(size + 2 * padding))) - padding;
    bool runes = pose >= 3;
    int stepIndex = pose % 3;
    if (stepIndex != 0) {
        float slice = floor(float(p.y) / tear.x);
        float direction = runes ? 3.0 : 0.0;
        float frame = float(stepIndex);
        float x = (float(p.x) + 0.5) / float(size.x);
        float threshold = sin(slice * 9.0 + direction) * 0.26 + x * 0.55 + 0.21;
        if (threshold < frame / 3.0) runes = !runes;
        float r = sin(slice * 227.0 + direction * 90.0 + frame * 11.0);
        p.x += int(round(sign(r) * pow(abs(r), tear.z) * tear.y));
    }
    if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, size))) {
        finalColor = vec4(0.0);
        return;
    }
    vec4 c = runes ? texelFetch(elemental, p, 0) : texelFetch(texture0, p, 0);
    finalColor = vec4(c.rgb * c.a, c.a);
}
