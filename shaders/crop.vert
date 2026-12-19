#version 330 core
uniform mat4 uView;
uniform mat4 uProjection;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorldPosition;
#ifdef CROP_COLUMN
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
void main() {
    vWorldPosition = aPosition;
    vNormal = aNormal;
    vUV = aUV;
    vColor = aColor;
    gl_Position = uProjection*uView*vec4(vWorldPosition,1);
}
#else
layout(location=0) in vec4 aFrom;
layout(location=1) in vec4 aTo;
layout(location=2) in vec4 aShape;
uniform vec2 uCropWind;
uniform vec3 uEye;
void main() {
    float t = float((gl_VertexID % 6) / 2)*.5;
    float high = float(gl_VertexID % 2);
    int band = gl_VertexID / 6;
    vec4 p = mix(aFrom,aTo,t);
    vec2 tangent = normalize(aTo.xz-aFrom.xz);
    // Across in local east/north projects to (dz,-dx) in viewer XZ.
    vec2 across = vec2(tangent.y,-tangent.x);
    // Keep the closest leaves fully open. The top pass draws the whole
    // strip here, and the other two passes emit no triangles.
    bool close = abs(dot(uEye.xz-aFrom.xz,across)) < 1.10 && aShape.y>1.3;
    if (close && (band==1 || band==2)) {
        gl_Position = vec4(2.,2.,2.,1.);
        return;
    }
    if (!close) {
        if (band==1) high = mix(.27,.72,high);
        if (band==2) high *= .27;
        if (band==3) high = mix(.72,1.,high);
    }
    if (t==.5) {
        p.y = aShape.x;
        p.xz += across*aShape.w;
    }
    // Both backings stay fixed. Reeds (zero) have dense bases and can
    // keep the full plume cutout, farmland (negative) needs gap filling.
    bool seal = aShape.z <= 0.;
    // The short cereal keeps its opaque base. Only its seed heads
    // protrude through the roof, cutting the shaded area per strip.
    if (aShape.y<1.3) high = mix(.49,1.,high);
    if (!seal && high>0.) {
        float lean = sin(dot(p.xz,vec2(1.81,2.77)));
        p.xz += across*(.15*aShape.y*high*lean);
        p.y += .06*high*aShape.y*sin(dot(p.xz,vec2(.92,-2.62)));
        float gust = sin(1.48*uCropWind.x-dot(p.xz,vec2(.155,.071)));
        float flutter = sin(2.93*uCropWind.x+dot(p.xz,vec2(1.27,-.83)));
        p.xz += vec2(.85,.38)*uCropWind.y*aShape.y*(.033*gust+.012*flutter);
    }
    p.y += high*aShape.y;
    vWorldPosition = p.xyz;
    vNormal = vec3(across.x,0,across.y);
    vUV = vec2(p.w,1.-high);
    float shade = seal ? mix(.23,.94,high) : aShape.z*mix(.17,1.16,high);
    vColor = vec4(vec3(shade),aShape.z < 0. ? -1. : 1.);
    gl_Position = uProjection*uView*vec4(p.xyz,1);
}
#endif
