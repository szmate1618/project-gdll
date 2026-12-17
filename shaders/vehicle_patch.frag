#version 330 core
in vec2 vOffset;
flat in vec4 vTint;
out vec4 fragColor;

void main() {
    float falloff = 1.0 - smoothstep(0.0, 1.0, dot(vOffset, vOffset));
    fragColor = vec4(vTint.rgb, vTint.a * falloff);
}
