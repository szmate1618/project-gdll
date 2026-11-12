#version 330 core
in vec3 vNormal;
in vec4 vColor;
uniform vec3 uAmbient;
out vec4 fragColor;
void main() {
    float light=0.45+0.55*max(dot(normalize(vNormal),normalize(vec3(0.3,0.8,0.4))),0.0);
    fragColor=vec4(vColor.rgb*clamp(uAmbient,vec3(0.15),vec3(1.0))*light,vColor.a);
}
