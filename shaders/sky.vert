#version 330 core
uniform mat3 uRays;
uniform vec3 uBand, uZenith;
uniform vec4 uGlow; // RGB halo and clear-air weight
uniform vec3 uLight;
uniform vec2 uGridStep;
out vec3 vColor;

void main() {
    // Each instance spans a row. Interpolate the broad color gradients
    // across the grid, leaving the sharp disc to its own small quad.
    vec2 grid = vec2(gl_VertexID / 2, gl_InstanceID + gl_VertexID % 2);
    vec2 corner = grid * uGridStep - 1.0;
    vec3 ray = normalize(uRays * vec3(corner, 1.0));
    float h = max(0.0, ray.y);
    vec3 delta = ray - uLight;
    float d2 = dot(delta, delta);
    float halo = 0.60 / (1.0 + 185.0 * d2) + 0.40 / (1.0 + 5.0 * d2);
    vec3 sky = mix(uBand, uZenith, 1.0 - exp(-3.7 * h)) + uGlow.rgb * halo;
    // Let haze scatter the low band all the way to the skyline. Without
    // distance haze, join the flat background below the horizon instead.
    float skyline = smoothstep(.024, .048, h + 60.0 * uSkyHaze.y);
    float visible = mix(skyTransmission(h), 1.0, uGlow.w) * skyline;
    vColor = mix(uHorizon, sky, visible);
    gl_Position = vec4(corner, 0.0, 1.0);
}
