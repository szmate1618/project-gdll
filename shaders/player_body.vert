#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uTransform;
#ifdef STREETLIGHT_RECEIVER
uniform mat4 uStreetProjectionView;
#endif
out vec3 vColor;
void main() {
    float light = 0.40 + 0.60 * max(dot(normalize(aNormal), normalize(vec3(-0.5, 0.8, 0.6))), 0.0);
    vColor = aColor * light;
    gl_Position = uTransform * vec4(aPosition, 1.0);
#ifdef STREETLIGHT_RECEIVER
    float lamp = streetlight(gl_Position.xyz, mat3(uTransform) * aNormal);
    vColor += aColor * vec3(0.82, 0.44, 0.15) * lamp;
    gl_Position = uStreetProjectionView * gl_Position;
#endif
}
