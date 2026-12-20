#version 450
layout(location=0) in vec2 texcoord;
layout(location=1) in vec4 paint;
layout(location=2) flat in vec4 surface;
layout(set=1, binding=0) uniform sampler2D base;
void main() {
    if (surface.x > 0.0 && texture(base,texcoord).a * paint.a < surface.x) discard;
}
