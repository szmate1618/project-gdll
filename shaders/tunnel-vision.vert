#version 330 core

out vec2 vScreenPosition;

void main() {
    // One oversized triangle covers the viewport without a shared diagonal.
    vec2 position = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
    vScreenPosition = position;
    gl_Position = vec4(position, 0.0, 1.0);
}
