#version 330 core
uniform vec4 uColor;
uniform vec2 uPhase; // Terminator position along each horizontal chord, lit side.
in vec2 vOffset;
in float vHeight;
out vec4 fragColor;

void main() {
    float radius = length(vOffset);
    float edge = max(0.5 * fwidth(radius), 1e-5);
    float coverage = 1.0 - smoothstep(1.0 - edge, 1.0 + edge, radius);
    if (uPhase.x < 1.0) {
        float chord = sqrt(max(0.0, 1.0 - vOffset.y * vOffset.y));
        float light = uPhase.y * vOffset.x + uPhase.x * chord;
        float softness = max(0.5 * fwidth(light), 1e-5);
        coverage *= smoothstep(-softness, softness, light);
    }
    vec3 disc = mix(uHorizon, uColor.rgb, skyTransmission(vHeight));
    fragColor = vec4(disc, uColor.a * coverage * smoothstep(0.0, 0.006, vHeight));
}
