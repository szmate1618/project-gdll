#version 330 core
uniform mat4 uProjectionView;
uniform vec4 uSun; // World direction toward the sun, then strength.
out float vAcross;
out float vLight;
out float vHeight;

void main() {
    // Sweep the upper half of a cone centered opposite the sun. Project
    // directions only, so the band stays fixed as the camera moves.
    vec3 axis = -uSun.xyz;
    vec3 right = normalize(cross(axis, vec3(0, 1, 0)));
    vec3 up = cross(right, axis);
    float angle = radians(180.0 * float(gl_VertexID / 2) / 128.0 - 90.0);
    vAcross = float(gl_VertexID & 1);
    float radius = radians(mix(39.2, 43.0, vAcross));
    vec3 ray = cos(radius) * axis + sin(radius) * (cos(angle) * up + sin(angle) * right);
    // The local rain is closer than the sky. Use half its optical depth.
    vHeight = ray.y;
    vLight = uSun.w * sqrt(skyTransmission(ray.y));
    gl_Position = uProjectionView * vec4(ray, 0.0);
    gl_Position.z = 0.0;
}
