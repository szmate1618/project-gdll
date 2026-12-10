#version 330 core
in float vAcross;
in float vLight;
in float vHeight;
out vec4 color;

void main() {
    // Overlap the bands from inner violet through green to outer red.
    float t = vAcross;
    float red = 0.55 * (1.0 - smoothstep(0.07, 0.28, t)) + smoothstep(0.45, 0.70, t);
    float green = smoothstep(0.18, 0.46, t) * (1.0 - smoothstep(0.59, 0.84, t));
    float blue = 1.0 - smoothstep(0.30, 0.54, t);
    float fade = smoothstep(0.0, 0.26, t) * (1.0 - smoothstep(0.76, 1.0, t));
    color = vec4(vec3(red, green, blue) + 0.12, vLight * fade * smoothstep(0.0, 0.10, vHeight));
}
