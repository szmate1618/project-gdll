#version 330 core
in vec2 vOffset;
flat in vec4 vTint;
flat in float vSmoke;
out vec4 fragColor;

void main() {
    float falloff = 1.0 - smoothstep(0.0, 1.0, dot(vOffset, vOffset));
    if (vSmoke > 0.0) {
        vec2 p = vOffset * 7.0 + vec2(5.0,-9.0) * vSmoke;
        falloff *= .85 + .25 * sin(p.x + sin(1.7*p.y)) * cos(p.y + sin(1.4*p.x));
    }
    fragColor = vec4(vTint.rgb, vTint.a * falloff);
}
