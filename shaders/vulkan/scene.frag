#version 450
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

layout(location=0) in vec2 texcoord;
layout(location=1) in vec4 paint;
layout(location=2) flat in vec4 surface;
layout(location=3) in vec3 world;
layout(location=4) in vec3 worldNormal;
layout(location=0) out vec4 result;

layout(set=0, binding=1) uniform sampler2DShadow shadowMap;
layout(set=0, binding=2) uniform sampler2D grass;
layout(set=1, binding=0) uniform sampler2D base;

float visibility(float d, float facing) {
    float texel = frame.settings.x;
    float end = frame.settings.w;
    if (texel == 0.0 || d >= end) return 1.0;
    vec3 st = (frame.lightProjection * vec4(world,1)).xyz * .5 + .5;
    st.z -= max(.00006,.0003*(1.0-facing));
    float lit = 0;
    for (int i=0; i<4; ++i) {
        vec2 delta = vec2(i&1,i>>1)-.5;
        lit += textureLod(shadowMap, st+vec3(delta*texel,0), 0);
    }
    return mix(.25*lit, 1.0, smoothstep(.75*end,end,d));
}

void main() {
    float d = distance(frame.eye.xyz, world);
    vec3 n = normalize(worldNormal);
    vec4 color = paint;
    if (surface.w != 0.0) {
        // Wall patterns encode variation rather than an albedo.
        vec2 wallUV = vec2(abs(n.z)>abs(n.x) ? world.x : world.z, world.y);
        float grain = texture(base,wallUV*.18).r;
        color.rgb *= .93 + .25*grain;
    } else {
        color *= texture(base,texcoord);
    }
    if (color.a < surface.x) discard;
    if (surface.y == 1.0) {
        vec4 fine = texture(grass,world.xz/3.5);
        float cover = smoothstep(.0,.055,color.g-min(color.r,color.b));
        float strength = cover * (1.0-smoothstep(25.0,65.0,d));
        float patches = texture(grass,world.xz/24.0).a;
        color.rgb *= 1.0+strength*((fine.r*2.0-1.0)*.55+.21*(patches-.5));
        n = normalize(n + strength*vec3(fine.g-.5,0,fine.b-.5));
    }
    float facing = max(dot(n,frame.sunlight.xyz),0.0);
    if (surface.z == 0.0) {
        float lit = visibility(d,facing);
        color.rgb *= frame.ambient.rgb + frame.sunColor.rgb * (facing*lit);
    }
    if (surface.y == 3.0) {
        float fresnel = 1.0-abs(dot(n,normalize(frame.eye.xyz-world)));
        color.rgb = mix(color.rgb,horizon,.35*pow(fresnel,4.0));
    }
    float fog = frame.settings.y * .83 * smoothstep(120.0,2300.0,d);
    result = vec4(displayColor(mix(color.rgb,horizon,fog)), color.a);
}
