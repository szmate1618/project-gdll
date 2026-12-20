#version 450
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec4 color;
layout(location=4) in mat4 model;
layout(location=8) in vec4 tint;
layout(location=9) in vec4 material;
layout(location=10) in vec4 canopy;

layout(location=0) out vec2 texcoord;
layout(location=1) out vec4 paint;
layout(location=2) flat out vec4 surface;
#ifndef SHADOW
layout(location=3) out vec3 world;
layout(location=4) out vec3 worldNormal;
#endif

void main() {
    vec4 p = model * vec4(position,1);
    texcoord = uv;
    paint = tint * color;
    surface = material;
#ifdef SHADOW
    gl_Position = frame.lightProjection * p;
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
#else
    world = p.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    if (material.y == 2.0) {
        float height = (world.y - canopy.x) * canopy.y;
        paint.rgb *= mix(canopy.z, canopy.w, smoothstep(.20,.95,height));
    }
    gl_Position = frame.viewProjection * p;
#endif
}
