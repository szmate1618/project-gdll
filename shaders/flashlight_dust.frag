#version 330 core
in vec3 vColor;
out vec4 fragColor;

void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float weight = max(0.0, 1.0 - dot(p, p));
    fragColor = vec4(vColor * weight * weight, 0.0);
}
