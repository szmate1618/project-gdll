#version 330 core
flat in uint vFirstTriangle;
layout(location = 0) out uint winner;

void main() {
    // Zero leaves the existing scene untouched. Preserve two-sided normals.
    uint triangle = 1u + vFirstTriangle + uint(gl_PrimitiveID);
    winner = triangle | (gl_FrontFacing ? 0u : 0x80000000u);
}
