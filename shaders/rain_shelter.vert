#version 330 core
layout(location = 0) in vec3 aPosition;
uniform mat4 uModel;
uniform vec4 uShelter; // World center, inverse side length.
out float vHeight;

void main() {
    vec3 world = (uModel * vec4(aPosition, 1.0)).xyz;
    vec3 local = (world - uShelter.xyz) * uShelter.w;
    gl_Position = vec4(local.xz * 2.0, 0.0, 1.0);
    vHeight = local.y + 0.5;
}
