#version 330 core
in vec2 vUV;
in vec3 vWorldPosition;
in float vFade;
#ifdef RAIN_SPLASH
in float vAge;
in vec2 vSpray;
#endif
uniform vec3 uEye;
uniform vec3 uFlashlightPosition;
uniform float uNightBlend;
uniform vec3 uFlashlightDirection;
uniform vec3 uFlashlightColor;
uniform vec3 uFlashlightCone;
out vec4 fragColor;

void main() {
#ifdef RAIN_SPLASH
    // Two uneven jets rise from a short-lived spreading crown.
    vec2 p = vec2(vUV.x * 2.0 - 1.0, vUV.y - 0.16);
    vec2 seed = p.x < 0.0 ? vSpray : 1.0 - vSpray;
    p.x = abs(p.x);
    vec2 tip = vec2((0.08 + 0.79 * vAge) * (0.45 + 0.55 * seed.x),
                    (0.85 + 1.95 * seed.y) * vAge * (1.0 - vAge));
    float t = clamp(dot(p, tip) / dot(tip, tip), 0.0, 1.0);
    float crown = max(0.0, 1.0 - length(p - tip * t) * 10.0) * (1.0 - smoothstep(0.14, 0.48, vAge));
    float bead = max(0.0, 1.0 - length(p - tip) * 7.5);
    float base = max(0.0, 1.0 - abs(p.y) * 8.0) * (1.0 - smoothstep(0.0, 0.25 + 0.75 * vAge, p.x));
    float alpha = (0.35 * crown + 0.49 * bead + 0.36 * base) * (1.0 - vAge) * vFade;
#else
    float across = max(1.0 - abs(vUV.x * 2.0 - 1.0), 0.0);
    float along = smoothstep(0.0, 0.15, vUV.y) * (1.0 - smoothstep(0.75, 1.0, vUV.y));
    float alpha = 0.45 * across * along * vFade;
#endif
    if (alpha < 0.002) discard;
    vec3 color = mix(vec3(0.24, 0.30, 0.38), vec3(0.003, 0.005, 0.008), uNightBlend);
    if (uNightBlend > 0.0) {
        vec3 fromLight = vWorldPosition - uFlashlightPosition;
        float distanceFromLight = length(fromLight);
        float cone = smoothstep(uFlashlightCone.z, uFlashlightCone.y,
                               dot(fromLight / max(distanceFromLight, 0.001), uFlashlightDirection));
        float rangeFade = 1.0 - smoothstep(uFlashlightCone.x * 0.75, uFlashlightCone.x, distanceFromLight);
        color += uFlashlightColor * (uNightBlend * 0.12 * cone * rangeFade / (1.0 + 0.025 * distanceFromLight * distanceFromLight));
    }
    vec3 srgb = mix(12.92 * color, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055,
                    step(vec3(0.0031308), color));
    fragColor = vec4(srgb, alpha);
}
