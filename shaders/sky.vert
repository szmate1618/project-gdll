#version 330 core
uniform mat3 uRays;
uniform vec3 uZenith;
uniform vec4 uGlow; // RGB halo and clear daylight fraction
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
    // Low clear air also scatters warm light. Let the band reach down
    // towards the skyline without breaking the fog colour at eye level.
    float warmth = .98 * uGlow.w * smoothstep(.014, .047, h);
    vec3 horizon = mix(uHorizon, vec3(.99,.862,.715), warmth);
    vec3 sky = mix(horizon, uZenith, 1.0 - exp(-3.7 * h)) + uGlow.rgb * halo * smoothstep(0.0, 0.085, h);
    float thinAir = 1.0 - smoothstep(.10, .48, max(uSkyGround.z, 120.0 * uSkyHaze.y));
    float clear = mix(skyTransmission(h), 1.0, .84 * warmth * thinAir);
    vColor = mix(uHorizon, sky, clear);
    gl_Position = vec4(corner, 0.0, 1.0);
}
