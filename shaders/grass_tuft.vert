#version 330 core
layout(location = 0) in ivec2 aCellOffset;
uniform mat4 uView;
uniform mat4 uProjection;
uniform vec3 uEye;
uniform sampler2D uGroundField;
uniform vec4 uGroundCenter;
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
    // One candidate per square metre. Snap the root to the exact terrain
    // sample, with a stable location even when the capture moves.
    ivec2 cell = ivec2(floor(uEye.xz)) + aCellOffset;
    uint seed = hash(uint(cell.x) * 0x9e3779b9u ^ uint(cell.y) * 0x85ebca6bu);
    // The field centre is snapped to whole metres. Quantize each jitter
    // byte directly to a texel within the cell, independent of field motion.
    uvec2 jitter = uvec2(seed, seed >> 8) & 255u;
    ivec2 subcell = ivec2(jitter * uint(TEXELS_PER_METRE) / 256u);
    ivec2 pixel = (cell - ivec2(uGroundCenter.xz)) * TEXELS_PER_METRE + FIELD_RESOLUTION / 2 + subcell;
    vec4 ground = texelFetch(uGroundField, pixel, 0);
    vec2 root = vec2(cell) + (vec2(subcell) + .5) / float(TEXELS_PER_METRE);
    float y = uGroundCenter.y + (ground.r - .5) * (float(FIELD_RESOLUTION) / float(TEXELS_PER_METRE));
    float distanceToEye = length(vec3(root.x, y, root.y) - uEye);
    if (distanceToEye >= float(TUFT_RADIUS) || ground.g <= 0.0 || ground.g > .9 || ground.b > 0.0 || ground.a > .45) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float fade = 1.0 - smoothstep(10.0, float(TUFT_RADIUS), distanceToEye);
    uint blade = hash(seed + uint(gl_VertexID) / 3u);
    float angle = float(blade & 255u) * .02454369;
    vec2 dir = vec2(cos(angle), sin(angle));
    float size = 1.29 * fade * (.65 + float(seed >> 24) * .0028);
    float h = size * (.085 + .095 * float((blade >> 8) & 255u)/255.0);
    int corner = int(uint(gl_VertexID) % 3u);
    vec2 offset = dir * (corner == 2 ? .54*h : .018*size);
    if (corner != 2) offset += vec2(-dir.y,dir.x) * (corner == 0 ? -.022 : .022) * size;
    vWorldPosition = vec3(root.x + offset.x, y + (corner == 2 ? h : -.022), root.y + offset.y);
    vNormal = normalize(vec3(dir.x*.35, 1.0, dir.y*.35));
    vUV = vec2(0.0);
    // A clump shares one dry/green tint. Vertex interpolation paints each
    // blade from a cool root to a straw tip without per-pixel noise.
    float dry = float((seed >> 16) & 255u) / 255.0;
    vec3 tip = mix(vec3(.26,.39,.11),vec3(.56,.39,.13),dry);
    vec3 base = mix(vec3(.023,.046,.026),vec3(.068,.056,.031),dry);
    vColor = vec4((corner == 2 ? tip : base) * (.8 + .6*ground.g), 1.0);
    gl_Position = uProjection * uView * vec4(vWorldPosition, 1.0);
}
