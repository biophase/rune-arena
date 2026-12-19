#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;
uniform mat4 mvp;
uniform vec4 uBoltRect;
uniform vec2 uFadeAxis;
out vec2 trailUV;
out vec2 boltLocal;
out float trailWeight;

void main() {
    gl_Position = mvp * vec4(vertexPosition, 1.0);
    trailUV = vertexTexCoord;
    boltLocal = (vertexPosition.xy - uBoltRect.xy) / uBoltRect.zw;
    // Clamp after interpolation so the fade spans a fixed distance across segments.
    trailWeight = dot((boltLocal - 0.5) * uBoltRect.zw, uFadeAxis);
}
