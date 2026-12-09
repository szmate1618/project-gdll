#version 330 core
in vec2 vLocal;
flat in float vBulb;
in float vLight;
out vec4 fragColor;

void main() {
    float r2 = dot(vLocal, vLocal);
    vec3 light;
    if (vBulb > .5) {
        // Compact warm-white emitter with a much softer amber halo.
        float core = 1.0 - smoothstep(.065, .12, length(vLocal * vec2(.56, 1.3)));
        float halo = .57 * exp(-14.0 * r2) + .17 * exp(-4.5 * r2);
        light = vec3(1.7, 1.35, .85) * core + vec3(1.0, .54, .17) * halo;
    } else {
        float falloff = max(0.0, 1.0 - r2);
        light = vec3(.57, .33, .125) * falloff * falloff;
    }
    fragColor = vec4(light * vLight, 0.0);
}
