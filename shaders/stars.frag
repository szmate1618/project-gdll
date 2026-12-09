#version 330 core
in vec3 vColor;
out vec4 fragColor;
void main() {
    vec2 offset = gl_PointCoord * 2.0 - 1.0;
    float falloff = max(0.0, 1.0 - dot(offset, offset));
    fragColor = vec4(vColor * falloff * falloff, 0.0);
}
