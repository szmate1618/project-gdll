#version 330 core
uniform sampler2D color, depth;
uniform mat4 projection;
uniform bool reversed;
flat in ivec2 offset;
flat in vec2 depthBand;
out vec4 result;

void main() {
    ivec2 at = ivec2(gl_FragCoord.xy) + offset;
    float z = texelFetch(depth, at, 0).r;
    if (reversed ? z == 0.0 : z == 1.0) {
        result = vec4(0.0);
        return;
    }
    float ndc = reversed ? z : 2.0 * z - 1.0;
    float inverseZ = (ndc + projection[2][2]) / projection[3][2];
    float fraction = clamp((inverseZ - depthBand.x) / depthBand.y, 0.0, 1.0);
    // Zero alpha is empty. The other 255 codes cover this tile's depth band.
    result = vec4(texelFetch(color, at, 0).rgb, (1.0 + fraction * 254.0) / 255.0);
}
