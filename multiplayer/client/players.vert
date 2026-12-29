#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aFace;
layout(location = 3) in vec4 aBones;
layout(location = 4) in vec4 aWeights;
layout(location = 5) in vec4 aGarment;
layout(location = 6) in float aFabric;
flat out int vFabric;
out vec3 vBindPosition;
uniform mat4 uMatrix;
uniform mat4 uLean;
uniform bool uSkinned;
uniform mat4 uJoints[20];
#ifdef STREETLIGHT_RECEIVER
uniform mat4 uStreetProjectionView;
out float vStreetlight;
#endif
out vec2 vUV;
out vec3 vPosition;
flat out int vFace;
flat out vec4 vGarment;
void main() {
    vec4 position = vec4(aPosition, 1.0);
    mat4 skin = mat4(1.0);
    if (uSkinned) {
        skin = mat4(0.0);
        for (int i = 0; i < 4; ++i) skin += aWeights[i] * uJoints[int(aBones[i])];
        position = vec4((skin * position).xyz, 1.0);
    } else if (aPosition.y > 0.0) {
        // Keep the lower corners planted while the upper box leans.
        position = uLean * position;
    }
    gl_Position = uMatrix * position;
    vPosition = position.xyz;
    vUV = aUV; vFace = int(aFace);
    vGarment = aGarment;
    vFabric = int(aFabric);
    vBindPosition = aPosition;
#ifdef STREETLIGHT_RECEIVER
    const vec3 normals[6] = vec3[6](vec3(0,0,1), vec3(0,0,-1), vec3(1,0,0),
                                     vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0));
    vStreetlight = streetlight(gl_Position.xyz, mat3(uMatrix) * mat3(skin) * normals[vFace]);
    gl_Position = uStreetProjectionView * gl_Position;
#endif
}
