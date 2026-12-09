#version 330 core
layout(location = 0) in vec4 aPatch;
uniform mat4 uProjectionView;
uniform vec4 uEyeTime;

out vec2 vLocal;
out vec4 vNoise;
flat out float vOpacity;

void main() {
    vec2 delta = uEyeTime.xz - aPatch.xz;
    float distanceXZ = length(delta);
    // Fade before the edge of the rolling grid and keep the near field clear.
    float fade = smoothstep(7.0, 19.0, distanceXZ) * (1.0 - smoothstep(48.0, 72.0, distanceXZ));
    fade *= 1.0 - smoothstep(9.0, 30.0, abs(uEyeTime.y - aPatch.y));
    if (fade <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float t = uEyeTime.w;
    float phase = aPatch.w;
    vec2 right = vec2(delta.y, -delta.x) / distanceXZ;
    vLocal = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    vec3 point = aPatch.xyz;
    point.xz += vec2(3.0, 1.2) * sin(t * 0.19 + phase);
    point.xz += right * vLocal.x * (11.0 + 3.0 * cos(phase));
    point.y += 1.25 + vLocal.y * (1.6 + 0.45 * sin(phase));
    vNoise.xy = vLocal * vec2(0.39, 0.27) + vec2(phase - t * 0.024, phase);
    vNoise.zw = vLocal * vec2(0.85, 0.55) - vec2(phase + t * 0.042, t * 0.008);
    vOpacity = fade * (0.27 + 0.08 * sin(t * 0.31 + phase));
    gl_Position = uProjectionView * vec4(point, 1.0);
}
