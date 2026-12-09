#version 330 core
in float vHeight;
uniform bool uGround;
out vec2 heights;

void main() {
    heights = uGround ? vec2(0.0, vHeight) : vec2(vHeight, 0.0);
}
