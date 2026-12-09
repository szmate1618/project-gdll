#version 330 core
uniform mat4 uProjectionView;
uniform vec4 uLight; // Unit direction and angular radius in radians
out vec2 vOffset;
out float vHeight;

void main() {
    // Project the whole tangent quad, including when its center is offscreen.
    vec3 n = uLight.xyz;
    vec3 axis = abs(n.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    vec3 right = normalize(cross(axis, n));
    vec3 up = cross(n, right);
    vOffset = (vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0) * 1.4;
    vec3 ray = n + uLight.w * (vOffset.x * right + vOffset.y * up);
    vHeight = ray.y;
    gl_Position = uProjectionView * vec4(ray, 0.0);
    gl_Position.z = 0.0;
}
