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
    if (aTiming.y > .5) vLight *= streetlightFlicker(aTiming.x, uTime);
}
