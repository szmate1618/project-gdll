#version 330 core
uniform sampler2D atlas;
uniform mat4 projection;
uniform bool reversed;
in vec2 uv, flow;
in float cameraDepth;
flat in vec4 borders;
flat in vec2 depthBand;
flat in vec2 proxyMotion;
out vec4 result;

vec4 readTile(vec2 point) {
    vec2 coord = clamp(point, borders.xy, borders.zw);
    return texelFetch(atlas, ivec2(coord * vec2(textureSize(atlas, 0))), 0);
}

float inverseZ(vec4 pixel) {
    return depthBand.x + depthBand.y * (round(pixel.a * 255.0) - 1.0) / 254.0;
}

void main() {
    vec4 sample0 = readTile(uv);
    if (sample0.a == 0.0) discard;
    float proxy = proxyMotion.x, dz = proxyMotion.y;
    vec4 corrected = readTile(uv + flow * (inverseZ(sample0) - 1.0 / proxy));
    vec4 pixel = corrected.a > 0.0 ? corrected : sample0;
    result = vec4(pixel.rgb, 1.0);
    float z = cameraDepth * (1.0 / inverseZ(pixel) - dz) / (proxy - dz);
    float ndc = projection[3][2] / z - projection[2][2];
    gl_FragDepth = reversed ? ndc : ndc * .5 + .5;
}
