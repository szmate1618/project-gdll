#version 330 core
in vec2 vUV;
#ifdef RUNOFF_SIDE
// Only runoff changes height and fade along a streak.
in vec3 vWorldPosition;
in float vFade;
#else
flat in vec3 vWorldPosition;
flat in float vFade;
#endif
#ifdef RAIN_SPLASH
flat in float vAge;
flat in vec2 vSpray;
#endif
uniform float uNightBlend;
uniform int uBeamCount;
uniform vec4 uBeamPositions[MAX_RAIN_BEAMS];  // World position and distance fade.
uniform vec4 uBeamDirections[MAX_RAIN_BEAMS]; // Direction and headlight flag.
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
#elif defined(TIRE_SPRAY)
    vec2 p = vUV * 2.0 - 1.0;
    float mist = max(0.0, 1.0 - dot(p, p));
    float alpha = 0.080 * mist * mist * vFade;
#else
    float across = max(1.0 - abs(vUV.x * 2.0 - 1.0), 0.0);
    float along = smoothstep(0.0, 0.15, vUV.y) * (1.0 - smoothstep(0.75, 1.0, vUV.y));
    float alpha = 0.45 * across * along * vFade;
#endif
    if (alpha < 0.002) discard;
    vec3 color = mix(vec3(0.24, 0.30, 0.38), vec3(0.003, 0.005, 0.008), uNightBlend);
    if (uNightBlend > 0.0) {
        for (int i = 0; i < uBeamCount; ++i) {
            vec3 fromLight = vWorldPosition - uBeamPositions[i].xyz;
            float distanceFromLight = length(fromLight);
            float alignment = dot(fromLight, uBeamDirections[i].xyz) / max(distanceFromLight, 0.001);
            // Match the scene's beam profiles. Drops scatter a fraction of
            // the incident light without a surface normal or a shadow lookup.
            bool car = uBeamDirections[i].w > 0.5;
            vec3 profile = car ? vec3(60.0, 0.9781, 0.9063) : uFlashlightCone;
            float cone = smoothstep(profile.z, profile.y, alignment);
            float fade = 1.0 - smoothstep(profile.x * 0.75, profile.x, distanceFromLight);
            float falloff = car ? 0.012 : 0.025;
            vec3 tint = car ? vec3(7.0, 6.7, 5.8) : uFlashlightColor;
            float strength = uNightBlend * uBeamPositions[i].w * (car ? 0.065 : 0.12);
            color += tint * (strength * cone * fade / (1.0 + falloff * distanceFromLight * distanceFromLight));
        }
    }
    vec3 srgb = mix(12.92 * color, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055,
                    step(vec3(0.0031308), color));
    fragColor = vec4(srgb, alpha);
}
