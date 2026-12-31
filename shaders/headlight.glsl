// One beam per car, shared by surfaces and rain. Shape.xyz points down
// perpendicular to the beam. Shape.w widens the base for two lamps (m²).
const vec3 headlightColor = vec3(7.0, 6.7, 5.8);
const float headlightOuter = 0.9063; // cos(25 degrees)
const float headlightInner = 0.9781; // cos(12 degrees)

float nearHeadlight(vec3 offset, float distanceFromLight, float forward, vec4 shape) {
    // Open the cone towards the road, with much less light above the lamps.
    // At 8 m both axes return to the ordinary circular cone.
    float t = distanceFromLight / 8.0;
    float aperture = 1.0 - t * t;
    aperture *= aperture;
    float vertical = dot(offset, shape.xyz);
    float forward2 = forward * forward;
    float lateral2 = max(dot(offset, offset) - forward2 - vertical * vertical, 0.0);
    float height2 = forward2 + (vertical < 0.0 ? 0.64 : 36.0) * aperture;

    // Taper the extra width gradually to avoid pinching the outer edge.
    float base = 7.0 + 2.0 * min(abs(vertical), 1.6);
    float width = forward + sqrt(base + shape.w) * (1.0 - t) * (1.0 - 0.56 * t);
    float slope2 = lateral2 / max(width * width, 1e-6) + vertical * vertical / height2;
    float cone = smoothstep(headlightOuter, headlightInner, inversesqrt(1.0 + slope2));

    // Spread the pair's energy over the wider footprint and ease the light
    // onto the pavement without a separate bright pool under the bumper.
    float single = forward2 + base * aperture;
    float gain = sqrt(single / (single + shape.w * aperture));
    float road = 1.0 - 0.26 * smoothstep(0.35, 1.35, vertical) * aperture;
    return cone * gain * road * smoothstep(-0.5, 3.8, forward);
}

float headlightBeam(vec3 offset, vec3 direction, vec4 shape, float range, vec3 normal, bool unlit) {
    float d2 = dot(offset, offset);
    if (d2 >= range * range) return 0.0;
    float forward = dot(offset, direction);
    if (forward <= -0.5) return 0.0;
    float d = sqrt(d2);
    float cone;
    if (d < 8.0) {
        cone = nearHeadlight(offset, d, forward, shape);
    } else {
        if (forward <= headlightOuter * d) return 0.0;
        cone = smoothstep(headlightOuter, headlightInner, forward / d);
    }
    float facing = unlit ? 1.0 : max(dot(normal, -offset) / max(d, 0.001), 0.0);
    // The short spill starts fading sooner to soften its edge at the bumper.
    float fade = 1.0 - smoothstep((range <= 2.0 ? 0.53 : 0.75) * range, range, d);
    return cone * facing * fade / (1.0 + 0.012 * d2);
}
