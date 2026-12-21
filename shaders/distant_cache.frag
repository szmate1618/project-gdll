#version 330 core
in vec2 vUV;
uniform sampler2D uColor;
uniform vec2 uUsed;
out vec4 fragColor;
void main() {
    // Ordinary captures can occupy a subrectangle of a wider allocation.
    // Clamp filtering to the last populated texel on the top and right.
    vec2 last = uUsed - 0.5 / vec2(textureSize(uColor, 0));
    fragColor = texture(uColor, min(vUV * uUsed, last));
}
