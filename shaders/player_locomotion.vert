#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec4 bones;
layout(location = 3) in vec4 weights;
uniform mat4 joints[20];
uniform mat4 viewProjection;
out vec3 world;
out vec3 tint;

void main() {
    mat4 skin = mat4(0.0);
    for (int i = 0; i < 4; ++i) skin += weights[i] * joints[int(bones[i])];
    world = (skin * vec4(position, 1)).xyz;
    tint = color;
    gl_Position = viewProjection * vec4(world, 1);
}
