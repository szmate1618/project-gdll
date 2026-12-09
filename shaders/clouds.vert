#version 330 core
uniform mat3 uRays;
out vec3 vRay;

void main() {
    vec2 corner = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vRay = uRays * vec3(corner, 1.0);
    gl_Position = vec4(corner, 0.0, 1.0);
}
