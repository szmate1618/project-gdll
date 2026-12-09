float streetlightFlicker(float phase, float seconds) {
    // Uneven, brief dropouts separated by several seconds of steady light.
    float t = seconds * (.85 + .3 * phase) + 37.0 * phase;
    float cycle = floor(t / 5.0);
    float start = 2.5 * fract(sin(cycle * 17.7 + phase * 113.0) * 4375.3);
    float dt = mod(t, 5.0) - start;
    if (dt < 0.0 || dt > .62) return 1.0;
    float noise = fract(sin(floor(dt * 16.0) * 71.3 + phase * 91.0 + cycle) * 1543.7);
    return .03 + .97 * smoothstep(.18, .72, noise);
}

#ifdef STREETLIGHT_RECEIVER
uniform sampler2DArray uStreetField;
uniform vec4 uStreetGrid; // Origin XZ, samples per meter and dusk brightness.
uniform vec4 uStreetEyeTime;

float streetlight(vec3 world, vec3 normal) {
    vec3 fromEye = world - uStreetEyeTime.xyz;
    float d2 = dot(fromEye, fromEye);
    if (d2 >= 2500.0) return 0.0;
    ivec2 cell = ivec2((world.xz - uStreetGrid.xy) * uStreetGrid.z);
    vec4 pool = texelFetch(uStreetField, ivec3(cell, 0), 0);
    float height = world.y - pool.z;
    if (pool.w == 0.0 || height < -0.5 || height > 4.0) return 0.0;
    vec4 bulb = texelFetch(uStreetField, ivec3(cell, 1), 0);
    vec2 offset = world.xz - pool.xy;
    float falloff = max(0.0, 1.0 - dot(offset, offset) * pool.w);
    float intensity = uStreetGrid.w * falloff * falloff * (1.0 - smoothstep(40.0, 50.0, sqrt(d2)));
    if (bulb.w >= 0.0) intensity *= streetlightFlicker(bulb.w, uStreetEyeTime.w);
    vec3 toBulb = bulb.xyz - world;
    float facing = max(dot(normalize(normal), toBulb / max(length(toBulb), 0.01)), 0.0);
    return intensity * (0.18 + 0.82 * facing) * (1.0 - smoothstep(3.0, 4.0, height));
}
#endif
