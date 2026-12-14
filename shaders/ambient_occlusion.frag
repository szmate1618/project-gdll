#version 330 core
in vec2 uv;
uniform sampler2D sceneDepth;
uniform vec4 projection;
out vec2 result;

vec3 positionAt(vec2 coord, vec2 pixel) {
    coord = clamp(coord, 0.5 * pixel, 1.0 - 0.5 * pixel);
    float z = projection.w / (textureLod(sceneDepth, coord, 0.0).r + projection.z);
    return vec3((coord * 2.0 - 1.0) * projection.xy, -1.0) * z;
}

void main() {
    vec2 pixel = 1.0 / vec2(textureSize(sceneDepth, 0));
    vec2 center = (floor(uv / pixel) + 0.5) * pixel;
    vec3 p = positionAt(center, pixel);
    float z = -p.z;
    result = vec2(0.0, z);
    // At the viewport edge a clamped neighbor would collapse a tangent.
    if (z >= 35.0 || any(lessThan(min(center, 1.0 - center), pixel))) return;

    // Prefer neighbors on the same surface when estimating the normal at edges.
    vec3 right = positionAt(center + vec2(pixel.x, 0), pixel) - p;
    vec3 left = p - positionAt(center - vec2(pixel.x, 0), pixel);
    vec3 up = positionAt(center + vec2(0, pixel.y), pixel) - p;
    vec3 down = p - positionAt(center - vec2(0, pixel.y), pixel);
    vec3 normal = cross(abs(right.z) < abs(left.z) ? right : left, abs(up.z) < abs(down.z) ? up : down);
    if (dot(normal, normal) == 0.0) return;
    normal = normalize(normal);

    // Vary the starting angle by pixel, keeping the spiral stable over time.
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angle = noise * 6.2831853;
    vec2 direction = vec2(cos(angle), sin(angle));
    float radius = clamp(0.65 / (2.0 * pixel.y * projection.y * z), 3.0, 80.0);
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
    result.x = min(0.42, sum * (1.6 / float(taps))) * (1.0 - smoothstep(20.0, 35.0, z));
}
