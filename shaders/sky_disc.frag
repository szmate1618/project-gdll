#version 330 core
uniform vec4 uColor;
in vec2 vOffset;
in float vHeight;
out vec4 fragColor;

void main() {
    float radius = length(vOffset);
    float edge = max(0.5 * fwidth(radius), 1e-5);
    float coverage = 1.0 - smoothstep(1.0 - edge, 1.0 + edge, radius);
    vec3 disc = mix(uHorizon, uColor.rgb, skyTransmission(vHeight));
    fragColor = vec4(disc, uColor.a * coverage * smoothstep(0.0, 0.006, vHeight));
}
