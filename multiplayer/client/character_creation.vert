#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aFace;
layout(location = 5) in vec4 aGarment;
layout(location = 6) in float aFabric;
flat out int vFabric;
uniform mat4 uMatrix;
out vec3 vPosition;
out vec2 vUV;
flat out int vFace;
flat out vec4 vGarment;
void main() {
    vPosition = aPosition;
    vUV = aUV;
    vFace = int(aFace);
    vGarment = aGarment;
    vFabric = int(aFabric);
    gl_Position = uMatrix * vec4(aPosition, 1);
}
