#version 330 core
in vec2 uv;
uniform vec3 plane;
uniform vec4 silt;
uniform vec4 projection;
uniform sampler2D sceneDepth;
out vec4 color;

void main() {
    vec2 ndc = uv * 2.0 - 1.0;
    float depth = dot(plane, vec3(ndc, 1.0));
    float pixels = depth / max(fwidth(depth), 1e-7);
    if (pixels < -0.5) discard;
    float z = projection.w / (texture(sceneDepth, uv).r + projection.z);
    float distanceToScene = z * length(vec3(ndc * projection.xy, 1.0));
    float haze = 1.0 - exp(-silt.a * distanceToScene);
    float wet = smoothstep(-0.5, 0.5, pixels);
    float meniscus = 1.0 - smoothstep(0.0, 2.5, abs(pixels));
    color = vec4(silt.rgb * (1.0 - 0.35 * meniscus), haze * wet);
}
