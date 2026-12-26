#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec4 uFrame; // Center UV, then atlas dimensions in pixels.

void main() {
    // Use the body cel's alpha as a mask. The sweep follows its rotation
    // and leaves the equipment and the gaps around the hat untouched.
    float coverage = texture(texture0, fragTexCoord).a;
    float t = fragColor.a;
    vec2 p = (fragTexCoord - uFrame.xy) * uFrame.zw;
    float stripe = abs(p.y + p.x * 0.53 - mix(22.0, -26.0, t));
    float crest = 1.0 - smoothstep(1.0, 5.0, stripe);
    float fade = 1.0 - smoothstep(0.52, 1.0, t);
    vec3 shine = mix(fragColor.rgb, vec3(1.0), 0.65 * crest);
    finalColor = vec4(shine, coverage * fade * (0.36 + 0.56 * crest));
}
