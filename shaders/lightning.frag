#version 330 core

in vec2 vLocal;
flat in float vLength;
flat in float vStrength;
in float vLight;
out vec4 fragColor;

void main() {
    vec2 delta = vec2(vLocal.x - clamp(vLocal.x, 0.0, vLength), vLocal.y);
    float d = length(delta);
    float pixel = max(fwidth(vLocal.y), .00001);
    float width = .0018 * vStrength;
    float core = 1.0 - smoothstep(width - .5 * pixel, width + .5 * pixel, d);
    float glow = exp(-d / (.0045 * vStrength));
    vec3 color = mix(vec3(.39, .64, 1.0), vec3(.99, 1.0, 1.0), core);
    float alpha = mix(.48 * glow, 1.25, core) * vLight * sqrt(vStrength);
    fragColor = vec4(color, min(alpha, 1.0));
}
