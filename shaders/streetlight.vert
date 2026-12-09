#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aLocal;
layout(location = 2) in vec2 aTiming;

uniform mat4 uView, uProjection;
uniform float uTime, uBrightness;
uniform vec2 uHaze;
uniform vec4 uFog;
out vec2 vLocal;
flat out float vBulb;
out float vLight;

float flicker(float phase) {
    // Uneven, brief dropouts separated by several seconds of steady light.
    float t = uTime * (.85 + .3 * phase) + 37.0 * phase;
    float cycle = floor(t / 5.0);
    float start = 2.5 * fract(sin(cycle * 17.7 + phase * 113.0) * 4375.3);
    float dt = mod(t, 5.0) - start;
    if (dt < 0.0 || dt > .62) return 1.0;
    float noise = fract(sin(floor(dt * 16.0) * 71.3 + phase * 91.0 + cycle) * 1543.7);
    return .03 + .97 * smoothstep(.18, .72, noise);
}

void main() {
    vec4 p = uView * vec4(aPosition, 1.0);
    float distance = length(p.xyz);
    if (aLocal.z > .5) {
        p.xy += aLocal.xy * 1.6;
        // Put the luminous face just in front of the pole cap.
        p.z += .22;
    }
    gl_Position = uProjection * p;
    vLocal = aLocal.xy;
    vBulb = aLocal.z;
    float haze = max(distance - uHaze.x, 0.0) * uHaze.y;
    float layer = clamp(1.0 - (aPosition.y - uFog.x) * uFog.y, 0.0, 1.0);
    float fog = max(distance - uFog.w, 0.0) * uFog.z * layer;
    float fade = 1.0 - smoothstep(100.0, 150.0, distance);
    vLight = uBrightness * fade * exp(-haze - fog * mix(.65, .35, vBulb));
    if (aTiming.y > .5) vLight *= flicker(aTiming.x);
}
