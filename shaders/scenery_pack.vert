#version 330 core
layout(location = 1) in vec4 base;
layout(location = 2) in vec4 dx;
layout(location = 3) in vec4 dy;
layout(location = 4) in vec4 region;
uniform int side, pageSide, columns;
flat out ivec2 offset;
flat out vec2 depthBand;

void main() {
    vec2 k = vec2(gl_VertexID % 2, gl_VertexID / 2);
    int slot = int(dy.w);
    offset = ivec2(slot % columns, slot / columns) * pageSide - ivec2(region.xy * side);
    depthBand = vec2(base.w, dx.w);
    gl_Position = vec4((region.xy + k * region.zw) * 2.0 - 1.0, 0.0, 1.0);
}
