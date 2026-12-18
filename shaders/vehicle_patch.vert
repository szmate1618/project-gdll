#version 330 core
layout(location = 0) in vec4 aCenterOpacity;
layout(location = 1) in vec3 aAcross;
layout(location = 2) in vec4 aAlong;
uniform mat4 uProjectionView;
uniform vec3 uSky;
out vec2 vOffset;
flat out vec4 vTint;
flat out float vSmoke;

void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    vOffset = aAlong.w > 0.0 ? vec2(0) : corner;
    vSmoke = -aAlong.w;
    vec3 tint = vSmoke > 0.0 ? vec3(.026,.024,.022) + uSky * .095 :
                uSky * vec3(.73,.88,1.0) * aAlong.w;
    vTint = vec4(tint, aCenterOpacity.w);
    vec3 position = aCenterOpacity.xyz + corner.x * aAcross + corner.y * aAlong.xyz;
    gl_Position = uProjectionView * vec4(position, 1.0);
}
