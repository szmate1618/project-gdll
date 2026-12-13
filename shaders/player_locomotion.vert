#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec3 skin;
uniform mat4 joints[14];
uniform mat4 viewProjection;
out vec3 world;
out vec3 tint;

void main() {
    vec4 p = vec4(position, 1);
    world = mix(joints[int(skin.x)] * p, joints[int(skin.y)] * p, skin.z).xyz;
    tint = color;
    gl_Position = viewProjection * vec4(world, 1);
}
