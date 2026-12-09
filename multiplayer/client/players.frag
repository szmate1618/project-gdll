#version 330 core
uniform vec3 uColor;
uniform sampler2DArray uAppearance;
uniform bool uTextured;
uniform vec3 uDayNightTint;
#ifdef STREETLIGHT_RECEIVER
in float vStreetlight;
#endif
in vec2 vUV;
flat in int vFace;
out vec4 fragColor;
void main() {
    vec3 color = uTextured ? texture(uAppearance, vec3(vUV, vFace)).rgb : uColor;
    vec3 tint = uDayNightTint;
#ifdef STREETLIGHT_RECEIVER
    tint += vec3(0.98, 0.66, 0.34) * vStreetlight;
#endif
    fragColor = vec4(color * tint, 1.0);
}
