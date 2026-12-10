#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aColor;
uniform mat4 uModel;
uniform vec4 uGroundCenter; // World center, inverse side in metres.
uniform int uKind;
out vec2 vUV;
out vec3 vTint;
out float vHeight;

void main() {
    vec2 xz;
    if (uKind == 3) {
        // Instanced trunk footprint, aPosition = (world X, world Z, radius).
        vUV = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
        xz = aPosition.xy + aPosition.z * vUV;
    } else {
        vec3 p = (uModel * vec4(aPosition, 1.0)).xyz;
        xz = p.xz;
        vHeight = (p.y - uGroundCenter.y) * uGroundCenter.w + .5;
        vUV = aUV;
        vTint = aColor.rgb;
    }
    gl_Position = vec4((xz - uGroundCenter.xz) * (2.0 * uGroundCenter.w), 0.0, 1.0);
}
