#version 330 core

in vec2 fragTexCoord;
in vec2 worldPixel;
in vec4 tint;
uniform int uPass; // Plants, shore, scenery shadow, sunlight occlusion.
uniform sampler2D uContacts;
uniform int uMasks[30];
uniform float uWaterShadowDrop;
uniform vec4 uShadowFrame;
uniform vec2 uOrigin;
uniform vec3 uWind;
uniform int uRevealCount;
uniform vec2 uRevealParams;
uniform vec4 uRevealData[8];
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec3 uFoam;    // Time, glint strength, ripple reach.
uniform vec3 uShadow;  // Opacity, sun offset, distortion.

// Red is distance to the bank, normalized over eight pixels. Blue is
// visible water. Pure land and water tiles need no atlas lookup.
vec2 shoreSample(vec2 p) {
    ivec2 tile = clamp(ivec2(floor((p-uOrigin)/32.)), ivec2(0), ivec2(4,5));
    int mask = uMasks[tile.y*5 + tile.x];
    if (mask == 0) return vec2(1.);
    if (mask == 15) return vec2(0.);
    ivec2 origin = ivec2(mask%8, mask/8)*96 + 32;
    return texelFetch(uContacts, origin + ivec2(mod(p-uOrigin,32.)), 0).rb;
}

vec4 surfaceShadow(vec2 p, vec2 drift, vec2 texel) {
    // Ease down from the bank so narrow silhouettes stay attached.
    vec2 shore = shoreSample(p);
    bool wet = shore.y > .5;
    if (!wet && uPass == 3) return vec4(0.);
    float height = wet ? uWaterShadowDrop * smoothstep(0., 1., shore.x) : 0.;
    vec2 drop = vec2(0., round(height));
    vec2 uv = fragTexCoord - drop*texel;
    // The quad extends below the sprite. Never wrap onto the opposite edge.
    float y = (uv.y/texel.y - uShadowFrame.y)/uShadowFrame.w;
    if (y < 0. || y >= 1.) return vec4(0.);
    // A shadow already received by land must not appear again below the bank.
    if (wet && shoreSample(p - drop).y < .5) return vec4(0.);
    float wave = sin(uFoam.x*uWind.y + dot(p-drop,vec2(.065,.03125)) + y*5.5);
    float sway = round(wave*uWind.x*(1.-smoothstep(uWind.z,1.,y)));
    uv.x -= sway*texel.x;
    float x = uv.x/texel.x - uShadowFrame.x;
    if (x < 0. || x >= uShadowFrame.z) return vec4(0.);
    if (!wet) return texture(texture0, uv)*tint;
    vec2 q = uv + texel * drift;
    vec2 tap = .65*texel;
    float a = texture(texture0,q).a*.4;
    a += .15*(texture(texture0,q+tap).a + texture(texture0,q-tap).a
             + texture(texture0,q+vec2(tap.x,-tap.y)).a + texture(texture0,q+vec2(-tap.x,tap.y)).a);
    if (uPass == 3) return vec4(0., 0., 0., a*tint.a);
    return vec4(.025,.12,.17,a*.90)*tint;
}

void main() {
    // All fragments of a magnified sprite pixel share one wave sample.
    vec2 texel = 1.0 / vec2(textureSize(texture0, 0));
    vec2 atlas = floor(fragTexCoord / texel) + 0.5;
    // Keep ripples continuous across adjacent shore masks and atlas frames.
    vec2 p = floor(worldPixel) + 0.5;
    // Integer harmonics give the two transparent layers a seamless six-second loop.
    float t = 6.2831853 * (uFoam.x / 6.0);
    vec2 swell = sin(p * vec2(.37,.69) + p.yx * vec2(.23,-.17) + t * vec2(2.,-2.));
    vec2 drift = swell + 0.45 * sin(p.yx * vec2(1.7,.45) + t*3.);
    drift *= vec2(1.,.56)*uShadow.z;
    if (uPass == 2 || uPass == 3) {
        finalColor = surfaceShadow(p, drift, texel);
        // Keep the ordinary tree reveal when a player or pickup passes behind it.
        if (uRevealCount > 0) {
            vec2 screen = vec2(gl_FragCoord.x, uRevealParams.x-gl_FragCoord.y);
            const int bayer[16] = int[16](0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5);
            ivec2 ij = ivec2(atlas)%4;
            float threshold = float(bayer[ij.x + 4*ij.y])/16.;
            for (int i=0; i<uRevealCount; ++i) {
                vec4 circle = uRevealData[i];
                float reveal = 1.-smoothstep(circle.z, circle.w, distance(screen,circle.xy));
                if (reveal > threshold) {
                    finalColor.a *= uRevealParams.y;
                    break;
                }
            }
        }
        return;
    }
    vec3 contact = texture(texture0, atlas * texel).rgb;
    float d = contact.r * 8.0;
    float shade = 0.;
    if (uPass == 0) {
        vec2 q = atlas - vec2(1.0,-.58) * uShadow.y + drift;
        shade = texture(texture0, q * texel).b * .40;
        const vec2 taps[4] = vec2[4](vec2(1,0), vec2(-1,0), vec2(0,1), vec2(0,-1));
        for (int i=0; i<4; ++i) shade += 0.15 * texture(texture0, (q + taps[i]) * texel).b;
        shade = max(shade, .34 * contact.g * (1.0 - smoothstep(.8,3.2,d))) * uShadow.x;
    }

    // Break the meniscus into short glints. A fainter second wave moves away
    // from the footprint and dies before the end of the distance band.
    float crest = 0.52 * swell.x + 0.34 * swell.y + 0.28 * sin(p.x*1.21 - p.y*.43 - t*2.);
    float rim = (1.0 - smoothstep(1.15, 2.2, d)) * smoothstep(-.30, .58, crest);
    float phase = fract(.5*uFoam.x + .018*p.x + .007*p.y + .05*swell.y);
    float radius = 1.4 + phase * 4.0 * uFoam.z;
    float wake = 1.0 - smoothstep(.22, 1.04, abs(d - radius + .22 * swell.x));
    wake *= sin(phase * 3.14159) * smoothstep(-.24,.62,-crest);
    float foam = contact.g * uFoam.y * max(rim, .42 * wake);
    if (uPass == 1) foam = contact.g * contact.b * (.39*rim + .115*wake);
    float shadow = shade * (1.0 - foam);
    float alpha = foam + shadow;
    vec3 rgb = vec3(.63,.91,.85) * foam + vec3(.025,.16,.22) * shadow;
    finalColor = vec4(rgb / max(alpha, .0001), alpha);
}
