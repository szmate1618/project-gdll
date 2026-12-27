#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in float aPump;
uniform mat4 uTransform;
uniform mat4 uPose;
uniform float uPumpTravel;
uniform vec3 uLightDirection;
uniform vec3 uLightTint;
out vec3 vColor;
out vec3 vEyePosition;
out vec3 vEyeNormal;
out vec3 vBaseColor;
void main() {
    vec3 n = normalize(mat3(uPose) * aNormal);
    float facing = max(dot(n, normalize(uLightDirection)), 0.0);
    vec3 light = mix(vec3(.325,.399,.51), vec3(.964,.853,.736), facing);
    vColor = (aColor * light + vec3(.012,.021,.033)) * uLightTint;
    vBaseColor = aColor;
    vec3 position = aPosition + vec3(0.0, 0.0, aPump * uPumpTravel);
    vEyePosition = vec3(uPose * vec4(position, 1.0));
    vEyeNormal = n; // Weapon poses are rigid.
    gl_Position = uTransform * vec4(position, 1.0);
}
