#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D sharp;
uniform int vertical;
uniform float strength;

void main() {
    ivec2 p = ivec2(fragTexCoord * vec2(textureSize(texture0, 0)));
    ivec2 axis = vertical == 0 ? ivec2(1, 0) : ivec2(0, 1);
    vec3 glow = vec3(0.0);
    float total = 0.0;
    for (int i = -15; i <= 15; ++i) {
        float w = exp(-float(i*i) / 50.0);
        ivec2 q = p + i * axis;
        if (all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, textureSize(texture0, 0))))
            glow += texelFetch(texture0, q, 0).rgb * w;
        total += w;
    }
    glow /= total;
    if (vertical == 0) {
        finalColor = vec4(glow, 1.0);
        return;
    }
    // Premultiplied blending makes the halo additive behind the original art.
    vec4 art = texelFetch(sharp, p, 0);
    finalColor = vec4(art.rgb + strength * glow * (1.0 - art.a), art.a);
}
