#version 330

in vec2 trailUV;
in vec2 boltLocal;
in float trailWeight;
uniform sampler2D texture0;
uniform vec4 uBoltFrame;
out vec4 finalColor;

void main() {
    vec4 trail = texture(texture0, trailUV);
    // The tinted bolt is already underneath. Standard alpha blending performs
    // the color mix while preserving holes and soft edges in the trail itself.
    if (trailWeight < 1.0 && all(greaterThanEqual(boltLocal, vec2(0.0))) &&
        all(lessThan(boltLocal, vec2(1.0)))) {
        float boltAlpha = texture(texture0, uBoltFrame.xy + boltLocal * uBoltFrame.zw).a;
        if (boltAlpha == 1.0) trail.a *= max(trailWeight, 0.0);
    }
    finalColor = trail;
}
