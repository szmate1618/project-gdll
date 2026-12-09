#version 330 core
uniform mat4 uProjectionView;
uniform vec3 uEye, uLightPosition, uLightDirection, uIntensity;
uniform vec2 uCone;
uniform float uTime, uPixelScale;
out vec3 vColor;

void main() {
    // An independently drifting, repeating volume. Wrapping happens outside
    // the visible radius so a step or turn never drags dust with the beam.
    vec3 seed = fract(float(gl_VertexID + 1) * vec3(0.1031, 0.1030, 0.0973));
    seed += dot(seed, seed.yzx + 33.33);
    vec3 phase = fract((seed.xxy + seed.yzz) * seed.zyx);
    float size = fract(seed.x * seed.z);
    vec3 drift = vec3(0.04 * uTime, -(0.028 + 0.04 * size) * uTime, 0.015 * uTime);
    drift += 0.09 * sin(phase.zxy * 31.0 + uTime * vec3(0.87, 0.63, 0.47));
    vec3 offset = mod(phase * 10.0 + drift - uEye + 5.0, 10.0) - 5.0;
    vec3 ray = offset - uLightPosition;
    float distance = length(offset);
    float cone = smoothstep(uCone.x, uCone.y, dot(ray, uLightDirection) / max(length(ray), 0.001));
    float fade = smoothstep(0.45, 1.2, distance) * (1.0 - smoothstep(2.6, 5.0, distance));
    if (cone * fade <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        gl_PointSize = 1.0;
        return;
    }
    gl_Position = uProjectionView * vec4(offset, 1.0);
    gl_PointSize = clamp(uPixelScale * (0.008 + 0.007 * size) / distance, 2.3, 6.5);
    vColor = uIntensity * cone * fade * (0.25 + 0.75 * size);
}
