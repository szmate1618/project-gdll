#version 330 core
layout(location = 0) in vec4 aSeed;
uniform mat4 uView, uProjection;
uniform vec3 uEye;
uniform float uTime;
uniform sampler2D uShelterMap;
uniform vec4 uShelter;
out vec2 vUV;
out vec3 vWorldPosition;
out float vFade;
out float vAge;
out vec2 vSpray;

void main() {
    // Impacts are sampled independently of the falling streaks. Each short
    // animation stays at one world point, even when the camera is moving.
    float cycle = uTime * (3.4 * aSeed.w) + aSeed.z;
    vAge = fract(cycle);
    vec2 phase = fract(aSeed.xy + floor(cycle) * vec2(0.618034, 0.414214));
    vSpray = fract(phase.yx * vec2(17.31, 39.13));
    vec2 offset = mod(phase * 20.0 - uEye.xz + 10.0, 20.0) - 10.0;
    vec2 xz = uEye.xz + offset;
    vec2 uv = (xz - uShelter.xz) * uShelter.w + 0.5;
    vec2 cell = uv * vec2(textureSize(uShelterMap, 0)) - 0.5;
    ivec2 base = ivec2(cell);
    vec2 a = texelFetch(uShelterMap, base, 0).rg;
    vec2 b = texelFetchOffset(uShelterMap, base, 0, ivec2(1, 0)).rg;
    vec2 c = texelFetchOffset(uShelterMap, base, 0, ivec2(0, 1)).rg;
    vec2 d = texelFetchOffset(uShelterMap, base, 0, ivec2(1, 1)).rg;
    // The highest roof in the footprint shelters the impact. Interpolate
    // ground heights on slopes and reject holes at the edge of the map.
    float roof = max(max(a.r, b.r), max(c.r, d.r));
    float low = min(min(a.g, b.g), min(c.g, d.g));
    if (low <= roof || low >= 1.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec2 f = fract(cell);
    float ground = mix(mix(a.g, b.g, f.x), mix(c.g, d.g, f.x), f.y);
    float y = uShelter.y + (ground - 0.5) / uShelter.w;
    vWorldPosition = vec3(xz.x, y + 0.008, xz.y);
    float distance = length(vWorldPosition - uEye);
    vFade = smoothstep(0.35, 1.0, distance) * (1.0 - smoothstep(6.0, 10.0, distance));
    const vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(1,1),
                                    vec2(0,0), vec2(1,1), vec2(0,1));
    vUV = corners[gl_VertexID];
    vec4 center = uView * vec4(vWorldPosition, 1.0);
    center.xy += (vUV - vec2(0.5, 0.16)) * vec2(0.15, 0.082) * (0.74 + 0.55 * aSeed.x);
    gl_Position = uProjection * center;
}
