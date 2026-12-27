#version 330 core
in vec2 uv;
uniform sampler2D uGroundField;
out vec4 edges;

// The centre is snapped to metres and each sample is 12.5 cm apart.
// Probe the full-resolution exclusion codes before filtering them. Tracks,
// water and even the brightest grass must never seed a foundation.
float foundationWear(vec2 offset) {
    float a = max(textureLod(uGroundField, uv + offset, 0.).g,
                  textureLod(uGroundField, uv - offset, 0.).g);
    float b = max(textureLod(uGroundField, uv + offset.yx, 0.).g,
                  textureLod(uGroundField, uv - offset.yx, 0.).g);
    return clamp((max(a,b) - .95)*20., 0., 1.);
}

void main() {
    // Reuse the filtered road union and root/crop coverage in B/A. Widen
    // the transition in R without introducing seams at road intersections.
    vec2 mask = textureLod(uGroundField, uv, 2.).ba;
    vec2 texel = vec2(1. / float(textureSize(uGroundField, 0).x), 0.);
    vec2 reach = 3.56 * texel;
    float road = textureLod(uGroundField, uv + reach, 2.).b
               + textureLod(uGroundField, uv - reach, 2.).b
               + textureLod(uGroundField, uv + reach.yx, 2.).b
               + textureLod(uGroundField, uv - reach.yx, 2.).b;
    float wall = .23 * foundationWear(2. * texel) + .31 * foundationWear(4. * texel)
               + .30 * foundationWear(6. * texel) + .16 * foundationWear(8. * texel);
    edges = vec4(.48 * mask.x + .13 * road, wall, mask);
}
