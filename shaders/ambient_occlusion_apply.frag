#version 330 core
in vec2 uv;
uniform sampler2D sceneDepth;
uniform sampler2D foliageDepth;
uniform sampler2D occlusion;
uniform vec2 depthCoefficients;
out vec4 color;

void main() {
    float depth = texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    float z = depthCoefficients.y / (depth + depthCoefficients.x);
    color = vec4(1.0);
    float leaf = texelFetch(foliageDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (z >= 35.0 || abs(depth - leaf) <= 1.0 / 16777215.0) return;

    vec2 size = vec2(textureSize(occlusion, 0));
#ifdef BALANCED_AO
    // Four equally weighted bilinear samples avoid rebuilding the box
    // kernel at every output pixel. Keep full-size depth rejection below.
    vec2 offset = vec2(0.72) / size;
    vec2 lo = uv - offset;
    vec2 hi = uv + offset;
    // A weak match at a silhouette should fade instead of flashing at full strength.
    const float minimumWeight = 0.75;
#else
    // Combine a 3x3 box filter and bilinear upsampling in four filtered
    // reads. Each axis has four weights proportional to (1-f, 1, 1, f).
    vec2 base = floor(uv * size - 0.5) + 0.5;
    vec2 f = uv * size - base;
    vec2 lo = (base - 1.0 + 1.0 / (2.0 - f)) / size;
    vec2 hi = (base + 1.0 + f / (1.0 + f)) / size;
    const float minimumWeight = 9.0 / 16.0;
#endif
    float sum = 0.0, weights = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 side = vec2(i & 1, i >> 1);
#ifdef BALANCED_AO
        const vec2 spatial = vec2(1.0);
#else
        vec2 spatial = mix(2.0 - f, 1.0 + f, side);
#endif
        vec2 sampleAO = textureLod(occlusion, mix(lo, hi, side), 0.0).rg;
        float difference = (sampleAO.y - z) * 18.0 / max(1.0, z);
        float weight = spatial.x * spatial.y / (1.0 + difference * difference);
        sum += weight * sampleAO.x;
        weights += weight;
    }
    // Fade to clear when all four reads contain unrelated depths.
    color.rgb *= 1.0 - sum / max(minimumWeight, weights);
}
