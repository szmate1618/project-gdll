#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in vec4 aBones;
layout(location = 4) in vec4 aWeights;
uniform bool uSkinned;
uniform mat4 uJoints[20];
uniform vec3 uTint;
uniform mat4 uTransform;
#ifdef STREETLIGHT_RECEIVER
uniform mat4 uStreetProjectionView;
#endif
out vec3 vColor;
void main() {
    mat4 skin = mat4(1.0);
    if (uSkinned) {
        skin = mat4(0.0);
        for (int i = 0; i < 4; ++i) skin += aWeights[i] * uJoints[int(aBones[i])];
    }
    vec3 normal = normalize(mat3(skin) * aNormal);
    float light = 0.46 + 0.54 * max(dot(normal, normalize(vec3(-0.5, 0.8, 0.6))), 0.0);
    vColor = aColor * light * uTint;
    gl_Position = uTransform * vec4((skin * vec4(aPosition, 1.0)).xyz, 1.0);
#ifdef STREETLIGHT_RECEIVER
    float lamp = streetlight(gl_Position.xyz, mat3(uTransform) * normal);
    vColor += aColor * vec3(0.82, 0.44, 0.15) * lamp;
    gl_Position = uStreetProjectionView * gl_Position;
#endif
}
