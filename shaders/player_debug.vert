#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texcoord;
layout(location = 2) in vec4 color;
uniform vec2 viewport;
out vec2 uv;
out vec4 tint;

void main() {
    gl_Position = vec4((2.0 * position / viewport - 1.0) * vec2(1, -1), 0, 1);
    uv = texcoord;
    tint = color;
}
