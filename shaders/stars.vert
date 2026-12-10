#version 330 core
uniform mat4 uProjectionView;
uniform float uBrightness;
uniform vec4 uMoon; // Direction and illuminated fraction.
out vec3 vColor;

// A fixed catalogue generated from vertex IDs, uniform in azimuth and height.
float random(uint seed) {
    seed ^= seed >> 16u;
    seed *= 0x7feb352du;
    seed ^= seed >> 15u;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16u;
    return float(seed) / 4294967296.0;
}

void main() {
    uint seed = uint(gl_VertexID) * 4u;
    float angle = 6.2831853 * random(seed);
    float y = random(seed + 1u);
    float r = sqrt(max(0.0, 1.0 - y*y));
    vec3 direction = vec3(r * cos(angle), y, r * sin(angle));
    float brightness = random(seed + 2u);
    brightness *= brightness * brightness;
    vec3 color = mix(vec3(0.68, 0.80, 1.0), vec3(1.0, 0.88, 0.71), random(seed + 3u));
    float visible = smoothstep(0.04, 0.35, y) * (1.0 - uMoon.w * smoothstep(0.995, 0.9998, dot(direction, uMoon.xyz)));
    vColor = color * (0.25 + 0.75 * brightness) * visible * uBrightness * skyTransmission(y);
    gl_Position = uProjectionView * vec4(direction, 0.0);
    gl_Position.z = 0.0;
    gl_PointSize = 1.6 + 1.25 * brightness;
}
