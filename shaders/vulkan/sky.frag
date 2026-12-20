#version 450
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

layout(location=0) in vec3 ray;
layout(location=0) out vec4 result;
void main() {
    vec3 view = normalize(ray);
    vec3 sky = mix(horizon,vec3(.095,.33,.68),pow(max(view.y,0.0),.55));
    float sun = max(dot(view,frame.sunlight.xyz),0.0);
    sky += vec3(1,.87,.61) * (.36*pow(sun,48.0) + smoothstep(.99985,.99994,sun));
    result = vec4(displayColor(sky),1);
}
