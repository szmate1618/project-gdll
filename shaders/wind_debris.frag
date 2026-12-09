#version 330 core
in vec2 vLocal;
flat in vec4 vColor;
flat in int vKind;
out vec4 fragColor;

void main() {
    vec2 p = vLocal;
    fragColor = vColor;
    if (vKind == 0) {
        fragColor.a *= 1.0 - smoothstep(0.0, 1.0, dot(p, p));
        return;
    }
    if (vKind == 1) {
        // A pointed blade, small stem, toothed edges and pale central vein.
        float x = (p.x - 0.10) / 0.90;
        float width = (1.0 - x * x) * (0.88 + 0.10 * abs(sin(13.0 * p.x)));
        if (abs(p.y) > max(width, p.x < -0.5 ? 0.045 : 0.0)) discard;
        fragColor.rgb *= 1.0 + 0.24 * (1.0 - smoothstep(0.0, 0.075, abs(p.y)));
    } else {
        // A clipped corner, rough torn edge and faded print on one half.
        if (p.x + p.y > 1.50 || p.x < -0.92 + 0.06 * sin(16.0 * p.y)) discard;
        if (abs(p.x) < 0.68 && p.y > 0.2 && p.y < 0.8 && fract(p.y * 6.0) < 0.40)
            fragColor.rgb *= 0.72;
    }
    if (p.y < 0.0) fragColor.rgb *= 0.81;
}
