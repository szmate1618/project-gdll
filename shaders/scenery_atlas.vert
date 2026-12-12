#version 330 core
layout(location = 0) in vec4 origin;
layout(location = 1) in vec4 base;
layout(location = 2) in vec4 dx;
layout(location = 3) in vec4 dy;
layout(location = 4) in vec4 region;
uniform mat4 view, projection;
uniform vec3 eye;
uniform sampler2D atlas;
out vec2 uv, flow;
out float cameraDepth;
flat out vec4 borders;
flat out vec2 depthBand;
flat out vec2 proxyMotion;

void main() {
    vec2 k = vec2(gl_VertexID % 2, gl_VertexID / 2);
    vec3 ray = base.xyz + k.x * dx.xyz + k.y * dy.xyz;
    vec3 motion = eye - origin.xyz;
    float dz = dot(motion, normalize(cross(dy.xyz, dx.xyz)));
    float proxy = origin.w;
    // UV displacement per unit of inverse-depth error at the proxy plane.
    vec3 d = (motion - ray * dz) * proxy / (proxy - dz);
    flow = region.zw * vec2(dot(d, dx.xyz) / dot(dx.xyz, dx.xyz),
                            dot(d, dy.xyz) / dot(dy.xyz, dy.xyz));
    uv = region.xy + k * region.zw;
    vec2 guard = .5 / vec2(textureSize(atlas, 0));
    borders = vec4(region.xy + guard, region.xy + region.zw - guard);
    depthBand = vec2(base.w, dx.w);
    proxyMotion = vec2(proxy, dz);
    vec4 point = view * vec4(origin.xyz, 1.0) + (view * vec4(ray, 0.0)) * proxy;
    cameraDepth = -point.z;
    gl_Position = projection * point;
}
