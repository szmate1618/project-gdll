#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aFace;
uniform mat4 uMatrix;
uniform mat4 uLean;
out vec2 vUV;
flat out int vFace;
void main() {
    // Keep the lower corners planted; the upper box follows the waist lean.
    vec4 position = vec4(aPosition, 1.0);
    if (aPosition.y > 0.0) position = uLean * position;
    gl_Position = uMatrix * position;
    vUV = aUV; vFace = int(aFace);
}
