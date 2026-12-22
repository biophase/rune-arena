#version 330 core
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
out vec4 tint;
uniform mat4 mvp;
out vec2 fragTexCoord;
out vec2 worldPixel;

void main() {
    fragTexCoord = vertexTexCoord;
    tint = vertexColor;
    worldPixel = vertexPosition.xy;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
