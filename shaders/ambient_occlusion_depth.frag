#version 330 core
uniform sampler2D sceneDepth;
uniform sampler2D foliageDepth;
uniform vec2 depthCoefficients;
out float viewDepth;

void main() {
    // Keep an actual surface from each 2x2 block. Averaging depth across
    // a silhouette would invent an occluder between the two surfaces.
    // The first texel also exists in the last block of an odd-sized image.
    ivec2 pixel = 2 * ivec2(gl_FragCoord.xy);
    float depth = texelFetch(sceneDepth, pixel, 0).r;
    float leaf = texelFetch(foliageDepth, pixel, 0).r;
    // Match the full-size estimator's one-step D24 tolerance and far sentinel.
    viewDepth = abs(depth - leaf) <= 1.0 / 16777215.0
        ? 60000.0 : depthCoefficients.y / (depth + depthCoefficients.x);
}
