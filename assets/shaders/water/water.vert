#version 330 core

in vec3 vertexPosition;
in vec2 vertexTexCoord;
out vec2 vFloorUV;
uniform mat4 mvp;
uniform vec3 uWorldGrid;
uniform float uTime;
uniform float uWaves;
out vec3 vWorldPos;
out vec3 vNormal;

void main() {
    vFloorUV = vertexTexCoord;
    // Map quads use top-down coordinates. The standalone plane is already in world space.
    bool map = uWorldGrid.z > 0.0;
    vec2 p = map ? uWorldGrid.xy + vertexPosition.xy * uWorldGrid.z : vertexPosition.xz;
    vec2 a = vec2(1.7, 0.8), b = vec2(-0.9, 2.4), c = vec2(3.1, -2.8);
    vec3 phase = vec3(dot(a,p), dot(b,p), dot(c,p)) + uTime * vec3(0.73, -0.91, 1.24);
    vec3 amp = uWaves * vec3(0.092, 0.056, 0.024);
    vec3 slope = amp * cos(phase);
    vec2 grad = a * slope.x + b * slope.y + c * slope.z;
    vNormal = normalize(vec3(-grad.x, 1.0, -grad.y));
    vWorldPos = vec3(p.x, dot(amp, sin(phase)), p.y);
    gl_Position = mvp * vec4(map ? vertexPosition : vWorldPos, 1.0);
}
