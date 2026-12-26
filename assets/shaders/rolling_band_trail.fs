#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;
uniform sampler2D texture0;

void main() {
    // One source pixel of pale crystal light outside the actual wizard pose.
    // The main layer has transparent margins, including during melee swings.
    vec2 px = 1.0 / vec2(textureSize(texture0, 0));
    float body = texture(texture0, fragTexCoord).a;
    float rim = max(max(texture(texture0, fragTexCoord + vec2(px.x, 0)).a,
                        texture(texture0, fragTexCoord - vec2(px.x, 0)).a),
                    max(texture(texture0, fragTexCoord + vec2(0, px.y)).a,
                        texture(texture0, fragTexCoord - vec2(0, px.y)).a));
    // Let the outline linger as the fill thins over the moving stones.
    float outline = max(0.0, rim - body);
    vec3 rgb = mix(vec3(0.96, 0.86, 1.0), fragColor.rgb, body);
    finalColor = vec4(rgb, fragColor.a * body + sqrt(fragColor.a) * outline);
}
