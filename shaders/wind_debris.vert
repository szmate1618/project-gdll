#version 330 core
layout(location = 0) in vec4 aCenter; // World x/z, midpoint height, seed.
layout(location = 1) in vec4 aHeights;
layout(location = 2) in vec4 aSlope; // Crosswind gradients and path displacement.
uniform mat4 uProjectionView;
uniform vec4 uEyeTime;
uniform vec4 uTint;

out vec2 vLocal;
flat out vec4 vColor;
flat out int vKind; // 0 contact shadow, 1 leaf, 2 paper.

void main() {
    // Derive identity from the path and local piece, never the order in
    // which newly visible cells were packed into the instance buffer.
    int piece = (gl_InstanceID / 2) % PIECES_PER_PATH;
    bool shadow = (gl_InstanceID & 1) == 0;
    float seed = fract(aCenter.w + float(piece) * 0.381966);
    vec4 random = fract(seed * vec4(17.37, 37.73, 91.19, 53.41));
    bool paper = random.w > 0.88;
    float t = uEyeTime.w;
    float gust = sin(1.48 * t - dot(aCenter.xy, vec2(0.155, 0.071)));
    float cycle = t * (0.18 + 0.09 * random.y) + 0.055 * gust + seed;
    float age = fract(cycle) * 1.28;
    float fade = uTint.a * smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.80, 1.0, age));
    if (fade <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec2 wind = normalize(aSlope.zw);
    vec2 side = vec2(-wind.y, wind.x);
    float phase = 6.2831853 * seed + floor(cycle) * 2.4;
    float drift = 0.30 * sin(phase + age * 5.2) + 0.10 * sin(phase - age * 11.0);
    vec2 xz = aCenter.xy + (age - 0.5) * aSlope.zw + side * drift;

    // Follow the piecewise-linear ground profile, including its lateral tilt.
    float heights[5] = float[5](aHeights.x, aHeights.y, aCenter.z, aHeights.z, aHeights.w);
    int segment = int(age * 4.0);
    float crossSlope = mix(aSlope.x, aSlope.y, age);
    float ground = mix(heights[segment], heights[segment+1], fract(age * 4.0)) + drift * crossSlope;
    vec3 center = vec3(xz.x, ground, xz.y);
    float distance = length(center - uEyeTime.xyz);
    fade *= smoothstep(0.35, 1.1, distance) * (1.0 - smoothstep(11.0, 18.0, distance));
    if (fade <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    float bounce = abs(sin(phase + age * (9.5 + 6.0 * random.z)));
    float lift = bounce * (0.07 + 0.34 * random.x) * (0.73 + 0.27 * gust);
    float size = (paper ? 0.125 : 0.084) * (0.80 + 0.55 * random.z);
    vLocal = vec2(float(gl_VertexID & 1) * 2.0 - 1.0, float(gl_VertexID / 2) - 1.0);
    if (shadow) {
        vec2 delta = vLocal * vec2(1.22, 0.85) * (size + lift * 0.23);
        center.xz += wind * delta.x + side * delta.y;
        float alongSlope = (heights[segment+1] - heights[segment]) * 4.0 / length(aSlope.zw);
        center.y += 0.014 + dot(delta, vec2(alongSlope, crossSlope));
        vColor = vec4(0.04, 0.03, 0.02, fade * 0.32 * (1.0 - smoothstep(0.0, 0.34, lift)));
        vKind = 0;
    } else {
        // Spin about the vertical axis and roll over the long crease. A
        // small arch keeps the two halves distinct when viewed edge-on.
        float yaw = phase + age * (5.0 + 8.0 * random.x) + 0.45 * gust;
        vec2 heading = vec2(cos(yaw), sin(yaw));
        float roll = phase + age * (11.0 + 12.0 * random.y) + 0.6 * gust;
        vec3 along = vec3(heading.x, 0.0, heading.y);
        vec3 across = vec3(-heading.y * cos(roll), sin(roll), heading.x * cos(roll));
        float halfWidth = size * (paper ? 0.71 : 0.54);
        center.y += 0.026 + lift + halfWidth * abs(across.y);
        center += along * (vLocal.x * size) + across * (vLocal.y * halfWidth);
        center += cross(along, across) * (abs(vLocal.y) * size * 0.19);
        vec3 leaf = mix(vec3(0.48, 0.20, 0.075), vec3(0.90, 0.65, 0.20), random.x);
        if (random.z < 0.26) leaf = vec3(0.49, 0.51, 0.19);
        vec3 color = paper ? mix(vec3(0.69, 0.62, 0.50), vec3(0.93, 0.91, 0.83), random.x) : leaf;
        vColor = vec4(color * uTint.rgb * (0.76 + 0.24 * abs(cos(roll))), fade);
        vKind = paper ? 2 : 1;
    }
    gl_Position = uProjectionView * vec4(center, 1.0);
}
