#version 450
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

layout(location=0) out vec3 ray;
void main() {
    vec2 p = vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2)*2.0-1.0;
    gl_Position = vec4(p,0,1);
    vec4 farPoint = frame.inverseViewProjection * gl_Position;
    ray = farPoint.xyz - frame.eye.xyz*farPoint.w;
}
