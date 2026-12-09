#version 330 core

layout(location = 0) in vec4 aEnds;
layout(location = 1) in float aStrength;
uniform mat4 uTransform;
uniform float uIntensity;
uniform vec3 uFog; // Layer base and height in plane units, optical depth at the base.

out vec2 vLocal;
flat out float vLength;
flat out float vStrength;
out float vLight;

void main() {
    vec2 d = aEnds.zw - aEnds.xy;
    vLength = length(d);
    vec2 tangent = d / max(vLength, 1e-7);
    // Expand both ends for round joints and a soft halo in the same draw.
    float radius = .017 * aStrength;
    vLocal = vec2(gl_VertexID < 2 ? -radius : vLength + radius,
                  (gl_VertexID & 1) == 0 ? -radius : radius);
    vec2 p = aEnds.xy + tangent * vLocal.x + vec2(-tangent.y, tangent.x) * vLocal.y;
    vec4 clip = uTransform * vec4(p, 0.0, 1.0);
    gl_Position = vec4(clip.xy, 0.0, clip.w);

    float layer = clamp(1.0 - (p.y - uFog.x) / max(uFog.y, 1e-5), 0.0, 1.0);
    float fade = smoothstep(-.06, .015, p.y) * (1.0 - smoothstep(.74, .95, p.y));
    vLight = uIntensity * exp(-uFog.z * layer) * fade;
    vStrength = aStrength;
}
