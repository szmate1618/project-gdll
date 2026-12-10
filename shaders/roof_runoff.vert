#version 330 core
uniform mat4 uView, uProjection;
uniform vec3 uEye;
uniform vec4 uShelter; // World center, inverse side length.
uniform sampler2D uShelterMap;
uniform float uTime, uIntensity;
out vec2 vUV;
out vec3 vWorldPosition;
out float vFade;

void main() {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    // Test both axes of a world-aligned grid. Each segment spans four
    // texels, leaving room to refine just the ones crossing an eave.
    int mapSize = textureSize(uShelterMap, 0).x;
    float scale = float(mapSize) * uShelter.w;
    int id = gl_InstanceID / 2;
    ivec2 grid = ivec2(floor(uEye.xz * (scale * 0.25)))
               + ivec2(id % RUNOFF_SIDE, id / RUNOFF_SIDE) - RUNOFF_SIDE / 2;
    ivec2 stepAxis = (gl_InstanceID & 1) == 0 ? ivec2(1, 0) : ivec2(0, 1);
    ivec2 origin = ivec2(round(uShelter.xz * scale)) - mapSize / 2;
    ivec2 a = 4 * grid - origin;
    ivec2 b = a + 4 * stepAxis;
    vec2 h0 = texelFetch(uShelterMap, a, 0).rg;
    vec2 h1 = texelFetch(uShelterMap, b, 0).rg;
    float roof = max(h0.r, h1.r);
    float below = max(min(h0.r, h1.r), max(h0.g, h1.g));
    if (roof >= 1.0 || roof - below < 1.5 * uShelter.w) return;

    ivec2 high = h0.r > h1.r ? a : b;
    ivec2 low = h0.r > h1.r ? b : a;
    for (int i = 0; i < 2; ++i) {
        ivec2 mid = (high + low) / 2;
        if (texelFetch(uShelterMap, mid, 0).r > (roof + below) * 0.5) high = mid;
        else low = mid;
    }
    float top = texelFetch(uShelterMap, high, 0).r;
    vec2 floorHeights = texelFetch(uShelterMap, low, 0).rg;
    float drop = (top - max(floorHeights.r, floorHeights.g)) / uShelter.w;
    if (floorHeights.g <= 0.0 || drop < 1.5) return;

    // Keep the drips on the open side of the edge as the map recenters.
    vec2 xz = (vec2(low + origin) + 0.5 + 0.35 * vec2(low - high)) / scale;
    float eyeDistance = length(xz - uEye.xz);
    if (eyeDistance >= 11.0) return;
    vec3 seed = fract(xz.xyx * vec3(0.1031, 0.1030, 0.0973));
    seed += dot(seed, seed.yzx + 33.33);
    seed = fract((seed.xxy + seed.yzz) * seed.zyx);
    float flow = smoothstep(0.0, 0.2, uIntensity - 0.8 * seed.x);
    // A fixed cadence per eave keeps falling drops continuous while rain
    // strength changes or the height texture is requantized on a refresh.
    float duration = sqrt(2.0 * (round(drop * 4.0) * 0.25) / 9.81);
    float cycle = duration + 0.06 + 0.34 * seed.y;
    float age = mod(uTime + seed.z * cycle, cycle) / duration;
    if (flow <= 0.0 || age >= 1.0) return;

    float fall = drop * age * age;
    float streakLength = min(fall, 0.045 + 0.26 * age);
    float y = uShelter.y + (top - 0.5) / uShelter.w - fall;
    vUV = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vWorldPosition = vec3(xz.x, y + streakLength * vUV.y, xz.y);
    vFade = 1.4 * flow * (1.0 - smoothstep(8.0, 11.0, eyeDistance))
          * smoothstep(0.25, 0.85, length(vWorldPosition - uEye));
    vec4 view = uView * vec4(vWorldPosition, 1.0);
    view.x += (vUV.x - 0.5) * 0.034;
    gl_Position = uProjection * view;
}
