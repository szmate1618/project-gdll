#version 330 core
uniform sampler2D uClouds;
uniform vec4 uDrift;
uniform vec3 uLight, uShade, uHighlight;
uniform vec4 uCover; // Lower and upper density limits, overcast and layer opacity.
in vec3 vRay;
out vec4 color;

void main() {
    vec3 ray = normalize(vRay);
    // Flatten the projection near the horizon to limit repetition, then
    // dissolve into the same horizon haze as the sky below.
    float height = max(0.0, ray.y);
    vec2 uv = ray.xz * (0.32 / (height + 0.20));
    vec4 low = texture(uClouds, uv + uDrift.xy);
    vec4 high = texture(uClouds, mat2(0.62, -0.51, 0.23, 1.65) * uv + uDrift.zw + 0.37);
    float wisps = clamp(4.0 * (high.r + 0.45 * (high.a - 0.5) - 0.48), 0.0, 1.0);
    float density = low.r + 0.12 * (high.r - 0.5);
    float cover = smoothstep(uCover.x, uCover.y, density);
    float veil = mix(0.40 * wisps, 0.68, uCover.z);
    float opacity = cover + (1.0 - cover) * veil;
    float facing = max(0.0, dot(ray, uLight));
    // Thick banks have darker bases. The other channels describe the
    // horizontal slopes and smaller billows lit from above.
    float relief = dot(low - 0.5, vec4(-1.0, 1.35 * uLight.xzy));
    float lit = clamp(0.68 + relief + 0.35 * facing * facing, 0.0, 1.0);
    vec3 tint = mix(uShade, uHighlight, mix(0.80, lit, cover));
    color = vec4(mix(uHorizon, tint, skyTransmission(height)),
                 uCover.w * opacity * smoothstep(0.012, 0.19, height));
}
