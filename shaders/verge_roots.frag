#version 330 core
// Resolve up to 32 trial positions per square metre only when the terrain
// field changes. Two interleaved groups keep either side of a cell eligible.
uniform sampler2D uGroundField;
uniform ivec2 uOrigin;
out uvec4 roots;

uint hash(uint h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    return h ^ (h >> 16);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 local = ivec2(pixel.x / 2, pixel.y);
    ivec2 cell = uOrigin + local;
    uint key = uint(cell.x)*0x9e3779b9u ^ uint(cell.y)*0x85ebca6bu;
    // Shuffle the traversal so a full list doesn't favour one compass side.
    uint start = hash(key) + uint(pixel.x & 1);
    int count = 0;
    roots = uvec4(0u);
    ivec2 extent = textureSize(uGroundField, 0);
    for (uint i=0u; i<16u && count<4; ++i) {
        uint k = (start + 14u*i) & 31u;
        uint seed = hash(key ^ (k+1u)*0x27d4eb2du);
        ivec2 subcell = ivec2(k%8u, (k/8u)*2u + (seed&1u));
        ivec2 p = local*8 + subcell;
        if (any(lessThan(p,ivec2(3))) || any(greaterThanEqual(p,extent-3))) continue;
        vec4 field = texelFetch(uGroundField,p,0);
        if (field.r == 0. || field.b > 0. || field.g > .9 || field.a > .45) continue;
        // A 37.5 cm reach at this resolution. Test the original coverage
        // codes so soil under a trunk, tracks and water cannot seed tufts.
        vec2 x = max(texelFetchOffset(uGroundField,p,0,ivec2(3,0)).gb,
                     texelFetchOffset(uGroundField,p,0,ivec2(-3,0)).gb);
        vec2 z = max(texelFetchOffset(uGroundField,p,0,ivec2(0,3)).gb,
                     texelFetchOffset(uGroundField,p,0,ivec2(0,-3)).gb);
        // Thin out the extra weeds as the facade gets cleaner. A road
        // beside a pristine building still gets its ordinary shoulder.
        float wear = (max(x.x,z.x) - .95)*20.;
        bool wall = wear > (float((seed>>16u)&255u)+.5)/256.;
        if (!wall && max(x.y,z.y) == 0.) continue;
        vec2 root = vec2(cell) + (vec2(subcell)+.5)/8.;
        float density = .575 + .17*sin(1.38*root.x + 2.32*root.y)
                             + .24*sin(4.91*root.y - 3.1*root.x) + .14*sin(9.*root.x + 7.*root.y);
        if (float((seed>>8u)&255u)/255. > density + (wall ? .18 : 0.)) continue;
        // Zero marks a vacant slot. Six bits address the sample, one
        // marks a wall and one distinguishes the first sample from empty.
        roots[count++] = uint(subcell.x + 8*subcell.y) | 64u | (wall ? 128u : 0u);
    }
}
