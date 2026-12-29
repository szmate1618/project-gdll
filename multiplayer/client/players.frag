#version 330 core
uniform vec3 uColor;
uniform sampler2DArray uAppearance;
uniform bool uTextured;
uniform bool uSkinned;
in vec3 vPosition;
uniform vec3 uDayNightTint;
#ifdef STREETLIGHT_RECEIVER
in float vStreetlight;
#endif
in vec2 vUV;
flat in int vFace;
flat in vec4 vGarment;
in vec3 vBindPosition;
#include "character_fabric.glsl"
out vec4 fragColor;
void main() {
    vec3 color = uTextured ? texture(uAppearance, vec3(vUV, vFace)).rgb : uColor;
    color = mix(color, fabric(vBindPosition), vGarment.a);
    if (uSkinned) {
        vec3 normal = normalize(cross(dFdx(vPosition), dFdy(vPosition)));
        color *= 0.72 + 0.32 * max(0.0, dot(normal, normalize(vec3(0.5, 0.9, 0.4)))) + 0.1 * normal.y;
    }
    vec3 tint = uDayNightTint;
#ifdef STREETLIGHT_RECEIVER
    tint += vec3(0.98, 0.66, 0.34) * vStreetlight;
#endif
    fragColor = vec4(color * tint, 1.0);
}
