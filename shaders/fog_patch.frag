#version 330 core
uniform sampler2D uNoise;
uniform vec4 uColor;
in vec2 vLocal;
in vec4 vNoise;
flat in float vOpacity;
out vec4 fragColor;

void main() {
    float cloud = 0.7 * texture(uNoise, vNoise.xy).r + 0.3 * texture(uNoise, vNoise.zw).r;
    float edge = 1.0 - dot(vLocal, vLocal);
    float density = smoothstep(0.0, 0.55, edge) * smoothstep(0.22, 0.92, cloud + 0.33 * (edge - 0.5));
    fragColor = vec4(uColor.rgb, uColor.a * vOpacity * density);
}
