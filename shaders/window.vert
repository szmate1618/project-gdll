#version 330 core
layout(location = 0) in vec4 aLow;
layout(location = 1) in vec4 aHigh;
layout(location = 2) in uint aCorners;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat3 uNormalMatrix;

out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorldPosition;

void main() {
    // Five bits for each source corner, plus bit 30 for a Y-up normal.
    uint bits = aCorners >> (5 * gl_VertexID);
    vec3 position = mix(aLow.xyz, aHigh.xyz, notEqual(bits & uvec3(1, 2, 4), uvec3(0)));
    vec3 normal = (aCorners & (1u << 30)) == 0u ? vec3(aLow.w, aHigh.w, 0.0)
                                                : vec3(aLow.w, 0.0, aHigh.w);
    vec4 worldPosition = uModel * vec4(position, 1.0);
    gl_Position = uProjection * uView * worldPosition;
    vWorldPosition = worldPosition.xyz;
    vNormal = uNormalMatrix * normal;
    vUV = vec2((bits >> 3) & 1u, (bits >> 4) & 1u);
    vColor = vec4(1.0);
}
