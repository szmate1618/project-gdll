#version 330 core
layout(location = 0) in ivec2 aCellOffset;
uniform mat4 uView;
uniform mat4 uProjection;
uniform vec3 uEye;
uniform sampler2D uGroundField;
uniform usampler2D uVergeRoots;
uniform vec4 uGroundCenter;
uniform int uCrateCount;
uniform vec4 uCrateBases[MAX_CRATE_BASES];
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorldPosition;

uint hash(uint h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    return h ^ (h >> 16);
}

void main() {
    gl_Position = vec4(2.,2.,2.,1.);
    uint clump = uint(gl_VertexID) / 15u;
    ivec2 cell = ivec2(floor(uEye.xz)) + aCellOffset;
    ivec2 local = cell - ivec2(uGroundCenter.xz) + FIELD_RESOLUTION / (2*TEXELS_PER_METRE);
    uint key = uint(cell.x)*0x9e3779b9u ^ uint(cell.y)*0x85ebca6bu;
    ivec2 subcell;
    uint seed;
    float wall = 0.;
    if (clump == 0u) {
        // One meadow candidate per metre, stable across field refreshes.
        seed = hash(key);
        uvec2 jitter = uvec2(seed, seed >> 8) & 255u;
        subcell = ivec2(jitter * uint(TEXELS_PER_METRE) / 256u);
    } else {
        // The extra slots contain only roots accepted by verge_roots.frag.
        int slot = int(clump) - 1;
        ivec2 address = ivec2(2*local.x + slot/4, local.y);
        uint code = texelFetch(uVergeRoots,address,0)[slot%4];
        if (code == 0u) return;
        wall = float(code >> 7);
        subcell = ivec2(code&7u, (code>>3)&7u);
        uint trial = uint(subcell.x + (subcell.y/2)*8 + 1);
        seed = hash(key ^ trial*0x27d4eb2du);
    }
    ivec2 pixel = local*TEXELS_PER_METRE + subcell;
    vec4 ground = texelFetch(uGroundField, pixel, 0);
    vec2 root = vec2(cell) + (vec2(subcell) + .5) / float(TEXELS_PER_METRE);
    float y = uGroundCenter.y + (ground.r - .5) * (float(FIELD_RESOLUTION) / float(TEXELS_PER_METRE));
    float distanceToEye = length(vec3(root.x, y, root.y) - uEye);
    if (distanceToEye >= float(TUFT_RADIUS) || ground.g > .9 || ground.b > 0. || ground.a > .45) return;
    if (clump == 0u && ground.g <= 0.) return;
    for (int i=0; i<uCrateCount; ++i) {
        vec4 base = uCrateBases[i];
        if (abs(base.y - y) < .20 && distance(base.xz, root) < base.w + .08) return;
    }
    float fade = 1.0 - smoothstep(10.0, float(TUFT_RADIUS), distanceToEye);
    float dry = float((seed >> 16) & 255u) / 255.0;
    uint blade = hash(seed + uint(gl_VertexID) % 15u / 3u);
    float angle = float(blade & 255u) * .02454369;
    vec2 dir = vec2(cos(angle), sin(angle));
    int corner = int(uint(gl_VertexID) % 3u);
    float h;
    vec2 offset;
    if (clump == 0u) {
        float size = 1.29 * fade * (.65 + float(seed >> 24) * .0028);
        h = size * (.085 + .095 * float((blade >> 8) & 255u)/255.0);
        offset = dir * (corner == 2 ? .54*h : .018*size);
        if (corner != 2) offset += vec2(-dir.y,dir.x) * (corner == 0 ? -.022 : .022) * size;
        vec3 tip = mix(vec3(.26,.39,.11),vec3(.56,.39,.13),dry);
        vec3 base = mix(vec3(.023,.046,.026),vec3(.068,.056,.031),dry);
        vColor = vec4((corner == 2 ? tip : base) * (.8 + .6*ground.g), 1.0);
    } else {
        float patchiness = .52 + .17*sin(1.38*root.x + 2.32*root.y)
                               + .24*sin(4.91*root.y - 3.1*root.x) + .14*sin(9.*root.x + 7.*root.y);
        float size = fade*(.36+.77*patchiness)*(.4+float(seed>>24)*.00385);
        h = size*(.076+.138*float((blade>>8)&255u)/255.);
        float reach = .41+.72*float((blade>>18u)&255u)/255.;
        vec2 width = vec2(-dir.y,dir.x)*(.008+.012*float((blade>>20)&255u)/255.)*sqrt(size);
        root += vec2(float((seed>>14u)&15u),float((seed>>20u)&15u))*.004-.03;
        offset = corner==2 ? dir*h*reach : dir*.018*size + (corner==0 ? -width:width);
        dry = clamp(.14+.88*dry-.39*wall-.21*patchiness,0.,1.);
        vec3 tip = mix(vec3(.183,.264,.063),vec3(.561,.368,.112),smoothstep(.2,.8,dry));
        vec3 base = mix(vec3(.018,.034,.009),vec3(.069,.048,.019),dry);
        vColor = vec4((corner==2 ? tip:base)*(.7+.43*float(blade>>24)/255.),1.);
    }
    vWorldPosition = vec3(root.x + offset.x, y + (corner == 2 ? h : -.022), root.y + offset.y);
    vNormal = normalize(vec3(dir.x*.35, 1.0, dir.y*.35));
    vUV = vec2(0.0);
    gl_Position = uProjection * uView * vec4(vWorldPosition, 1.0);
}
