#version 330 core
in vec2 uv;
uniform sampler2D sceneDepth;
uniform sampler2D foliageDepth;
uniform mat4 vehicleFromView;
uniform vec4 vehicleExtents; // Half dimensions and fade distance, zero for whole-scene AO.
uniform vec4 projection;
out vec2 result;

vec3 positionAt(vec2 coord, vec2 pixel) {
    coord = clamp(coord, 0.5 * pixel, 1.0 - 0.5 * pixel);
    float depth = textureLod(sceneDepth, coord, 0.0).r;
#ifdef BALANCED_AO
    float z = depth; // Already linear and masked by the half-size depth pass.
#else
    float leaf = textureLod(foliageDepth, coord, 0.0).r;
    // Allow one 24-bit depth step. A closer opaque object replaces the
    // depth but leaves the earlier foliage record behind.
    float z = abs(depth - leaf) <= 1.0 / 16777215.0 ? 60000.0 : projection.w / (depth + projection.z);
#endif
    return vec3((coord * 2.0 - 1.0) * projection.xy, -1.0) * z;
}

void main() {
    vec2 pixel = 1.0 / vec2(textureSize(sceneDepth, 0));
#ifdef BALANCED_AO
    // Choose the same member of each 2x2 block even when UV rounding
    // would otherwise move the sample across a texel boundary.
    vec2 center = (2.0 * floor(gl_FragCoord.xy) + 1.5) * pixel;
#else
    vec2 center = (floor(uv / pixel) + 0.5) * pixel;
#endif
    vec3 p = positionAt(center, pixel);
    float z = -p.z;
    result = vec2(0.0, z);
    // At the viewport edge a clamped neighbor would collapse a tangent.
    if (z >= 35.0 || any(lessThan(min(center, 1.0 - center), pixel))) return;
    float coverage = 1.0;
#ifndef BALANCED_AO
    if (vehicleExtents.w > 0.0) {
        vec3 local = (vehicleFromView * vec4(p, 1.0)).xyz;
        float outside = length(max(abs(local) - vehicleExtents.xyz, 0.0));
        coverage = 1.0 - smoothstep(.1, vehicleExtents.w, outside);
        if (coverage == 0.0) return;
    }
#endif

    // Prefer neighbors on the same surface when estimating the normal at edges.
    vec3 right = positionAt(center + vec2(pixel.x, 0), pixel) - p;
    vec3 left = p - positionAt(center - vec2(pixel.x, 0), pixel);
    vec3 up = positionAt(center + vec2(0, pixel.y), pixel) - p;
    vec3 down = p - positionAt(center - vec2(0, pixel.y), pixel);
#ifdef BALANCED_AO
    // Thin edges can lose both neighbours on one axis at half size. Fade
    // unreliable normals as the nearest depth jump grows from 2% to 8%
    // of view distance, with a 10 cm tolerance on close surfaces.
    float jump = max(min(abs(right.z), abs(left.z)), min(abs(up.z), abs(down.z)));
    coverage = 1.0 - smoothstep(0.02, 0.08, jump / max(z, 5.0));
#endif
    vec3 normal = cross(abs(right.z) < abs(left.z) ? right : left, abs(up.z) < abs(down.z) ? up : down);
    if (dot(normal, normal) == 0.0) return;
    normal = normalize(normal);

    // Vary the starting angle by pixel, keeping the spiral stable over time.
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angle = noise * 6.2831853;
    vec2 direction = vec2(cos(angle), sin(angle));
    // Clamp to 3–80 full-resolution pixels in both depth grids.
#ifdef BALANCED_AO
    const vec2 limits = vec2(1.5, 40.0);
#else
    const vec2 limits = vec2(3.0, 80.0);
#endif
    float radius = clamp(0.65 / (2.0 * pixel.y * projection.y * z), limits.x, limits.y);
    float sum = 0.0;
    const int taps = 4;
    for (int i = 0; i < taps; ++i) {
        vec2 offset = round(direction * radius * (float(i) + 0.7) / float(taps));
        vec3 delta = positionAt(center + offset * pixel, pixel) - p;
        float distance2 = dot(delta, delta);
        float cosine = dot(normal, delta) * inversesqrt(max(distance2, 0.000001));
        sum += max(0.0, cosine - 0.055) * max(0.0, 1.0 - distance2 / 0.64);
        direction = mat2(-0.73737, 0.67549, -0.67549, -0.73737) * direction;
    }
    result.x = coverage * min(0.42, sum * (1.6 / float(taps))) * (1.0 - smoothstep(20.0, 35.0, z));
}
