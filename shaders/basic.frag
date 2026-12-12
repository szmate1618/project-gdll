#version 330 core
#ifndef TOWN_GEOMETRY
#define TOWN_GEOMETRY 0
#endif
#ifndef ZOMBIE_WOUNDS
#define ZOMBIE_WOUNDS 1
#endif

#ifdef STREETLIGHT_RECEIVER
in float vStreetlight;
#endif
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec3 vWorldPosition;
#ifdef ACTOR_EYESIGHT
flat in float vActorOpacity;
flat in float vActorSaturation;
uniform float uActorFogScale;
#endif
uniform vec3 uForestVisibility; // World X/Z center, horizontal radius; zero disables.
#if !TOWN_GEOMETRY
in vec4 vBodyStain;
in float vCanopyHeight;
flat in vec2 vCanopyLight;
#endif
#if ZOMBIE_WOUNDS
flat in int vWoundBase;
uniform usamplerBuffer uZombieWounds;
uniform int uZombieTriangleOffset;
uniform bool uZombieCullBackfaces;
#endif

uniform vec4 uBaseColor;
uniform sampler2D uBaseTexture;
uniform bool uHasTexture;
#if TOWN_GEOMETRY && defined(PACKED_BUILDINGS) && !defined(OPAQUE_TERRAIN)
#define WALL_FINISHES
// WallFinish in model.hpp: ordinary material, plaster, panels, metal, blocks.
uniform int uWallFinish;
in vec4 vWallPattern;
uniform float uWallFloor;
#else
const int uWallFinish = 0;
#endif
#if TOWN_GEOMETRY && !defined(GRASS_TUFTS)
uniform int uGroundSurface; // 0 off, 1 grass, 2 asphalt, 3 dirt, 4 gravel, 5 water
#ifndef OPAQUE_TERRAIN
in vec3 vWaterPhase;
in vec4 vWaterAxes;
#endif
uniform sampler2D uGroundTexture;
uniform sampler2D uGroundField;
uniform vec4 uGroundCenter;
#endif
#ifdef OPAQUE_TERRAIN
// The direct daylight terrain draw has no masks or per-pixel clipping.
const bool uUnlit = false;
const int uAlphaMode = 0;
const bool uShadowPass = false;
#elif defined(TREE_CARDS)
// uploadTrees requires unlit, alpha-masked materials for every card.
const bool uUnlit = true;
const int uAlphaMode = 1;
#if defined(TREE_WIND) && !defined(INDEXED_TREES)
uniform bool uShadowPass;
#else
const bool uShadowPass = false;
#endif
#else
uniform bool uUnlit;
uniform int uAlphaMode; // 0 = opaque, 1 = mask, 2 = blend, 3 = packed building solids
uniform bool uShadowPass;
#endif
uniform float uAlphaCutoff;
uniform float uMinifiedAlphaCutoff; // Zero keeps the material's fixed cutoff.
uniform bool uShadows;
uniform sampler2DShadow uShadowMap;
uniform mat4 uSunMatrix;
uniform vec3 uEye;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;
uniform float uShadowDistance;
uniform float uShadowFadeStart;
// Closed sun-shadow shell of the camera's resident house; zero width disables.
// xy: horizontal unit axis, zw: projected bounds, in world metres.
uniform vec4 uInteriorShellU;
uniform vec4 uInteriorShellV;
uniform vec2 uInteriorShellHeights; // Floor, final ceiling, in world metres.
uniform int uInteriorShellVertexCount; // Zero keeps the rectangular fast path.
uniform vec2 uInteriorShellVertices[128]; // Outer boundary and courtyard rings.
uniform int uInteriorShellNext[128]; // Next vertex within the same closed ring.
uniform vec3 uHazeColor;
uniform float uHazeDensity;
uniform float uHazeStart;
uniform vec4 uGroundFog; // Base Y, inverse layer height, base density, clear distance.
uniform float uNightBlend;
uniform vec3 uUnlitLight;
uniform int uHeadlightVehicleCount;
uniform vec3 uHeadlightPositions[16]; // Two emitters per car, at most eight cars.
uniform vec3 uHeadlightDirections[8];
uniform vec3 uFlashlightPosition;
uniform vec3 uFlashlightDirection;
uniform bool uFlashlightShadows;
uniform sampler2DShadow uFlashlightShadowMap;
uniform mat4 uFlashlightMatrix;
uniform vec3 uFlashlightShadowDistances; // Near plane, fade start, shadow distance, in meters.
uniform vec3 uFlashlightColor;
uniform vec3 uFlashlightCone; // Range in meters, cosine of inner/outer half angles.
uniform int uRemoteFlashlightCount;
uniform vec3 uRemoteFlashlightPositions[8];
uniform vec3 uRemoteFlashlightDirections[8];
uniform vec3 uRemoteFlashlightColor;
uniform vec3 uMuzzleFlashPosition;
uniform vec3 uMuzzleFlashColor;
uniform float uMuzzleFlashRange;
uniform int uExplosionCount;
uniform vec3 uExplosionPositions[8];
uniform vec3 uExplosionColors[8];
uniform float uExplosionRanges[8];

out vec4 fragColor;

float groundFogDepth(float distanceFromEye) {
    float fogLength = max(distanceFromEye - uGroundFog.w, 0.0);
    if (uGroundFog.z <= 0.0 || fogLength <= 0.0) return 0.0;
    // Integrate only the ray segment beyond the clear foreground. Work in
    // normalized layer heights: density is clamp(1 - height, 0, 1).
    float startY = mix(uEye.y, vWorldPosition.y, uGroundFog.w / distanceFromEye);
    float a = (startY - uGroundFog.x) * uGroundFog.y;
    float b = (vWorldPosition.y - uGroundFog.x) * uGroundFog.y;
    float low = min(a, b), high = max(a, b);
    float span = high - low;
    float average;
    if (span < 0.0001) {
        // Horizontal and nearly horizontal rays have a finite limit; avoid
        // dividing two tiny differences and creating a band at the horizon.
        average = clamp(1.0 - (a + b) * 0.5, 0.0, 1.0);
    } else {
        float belowFraction = clamp(-low / span, 0.0, 1.0);
        float rampLow = clamp(low, 0.0, 1.0);
        float rampHigh = clamp(high, 0.0, 1.0);
        float rampFraction = (rampHigh - rampLow) / span;
        // The ramp is linear, so its endpoint average is the exact integral.
        average = belowFraction + rampFraction * (1.0 - (rampLow + rampHigh) * 0.5);
    }
    return uGroundFog.z * fogLength * average;
}

float sunlightVisibility(float sunFacing, float distanceFromEye) {
    if (!uShadows || sunFacing <= 0.0) return 1.0;
#ifndef TOWN_DAYLIGHT
    // Sun casters use solid walls across doors/windows. Every point inside
    // that closed shell is shadowed, without depth bias or PCF edge leakage.
    // A millimetre covers float32 projection rounding at shared wall vertices.
    const float shellTolerance = 0.001;
    if (uInteriorShellU.w > uInteriorShellU.z && vWorldPosition.y >= uInteriorShellHeights.x - shellTolerance &&
        vWorldPosition.y <= uInteriorShellHeights.y + shellTolerance) {
        float u = dot(vWorldPosition.xz, uInteriorShellU.xy), v = dot(vWorldPosition.xz, uInteriorShellV.xy);
        if (u >= uInteriorShellU.z - shellTolerance && u <= uInteriorShellU.w + shellTolerance &&
            v >= uInteriorShellV.z - shellTolerance && v <= uInteriorShellV.w + shellTolerance)
        {
            bool inside = uInteriorShellVertexCount == 0;
            for (int i = 0; i < uInteriorShellVertexCount; ++i) {
                vec2 a = uInteriorShellVertices[i], b = uInteriorShellVertices[uInteriorShellNext[i]];
                vec2 edge = b - a, delta = vWorldPosition.xz - a;
                vec2 nearest = delta - edge * clamp(dot(delta, edge) / dot(edge, edge), 0.0, 1.0);
                if (dot(nearest, nearest) <= shellTolerance * shellTolerance) return 0.0;
                if ((a.y > vWorldPosition.z) != (b.y > vWorldPosition.z) &&
                    vWorldPosition.x < a.x + (b.x - a.x) * (vWorldPosition.z - a.y) / (b.y - a.y)) inside = !inside;
            }
            if (inside) return 0.0;
        }
    }
#endif
    if (distanceFromEye >= uShadowDistance) return 1.0;
    // The directional sun uses an orthographic projection with w = 1.
    vec3 coord = (uSunMatrix * vec4(vWorldPosition, 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) return 1.0;
    // Slope-aware receiver bias complements polygon offset on the caster pass.
    float bias = max(0.00006, 0.0003 * (1.0 - sunFacing));
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    float visibility = 0.0;
    // Four hardware-filtered depth comparisons keep edges soft at low cost.
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            visibility += texture(uShadowMap, vec3(coord.xy + (vec2(x, y) - 0.5) * texel,
                                                    coord.z - bias));
    if (distanceFromEye <= uShadowFadeStart) return visibility * 0.25;
    float fade = smoothstep(uShadowFadeStart, uShadowDistance, distanceFromEye);
    return mix(visibility * 0.25, 1.0, fade);
}

float flashlightVisibility(float facing, float distanceFromLight) {
    if (!uFlashlightShadows || distanceFromLight >= uFlashlightShadowDistances.z) return 1.0;
    vec4 clip = uFlashlightMatrix * vec4(vWorldPosition, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 coord = clip.xyz / clip.w * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) return 1.0;
    // Perspective depth is nonlinear. Convert a small world-space receiver bias
    // to depth units; a fixed normalized bias would erase distant spot shadows.
    float meters = max(0.002, 0.01 * (1.0 - facing));
    float near = uFlashlightShadowDistances.x;
    float far = uFlashlightShadowDistances.z;
    float bias = (far * near / (far - near)) * meters / (clip.w * max(clip.w - meters, near));
    vec2 texel = 1.0 / vec2(textureSize(uFlashlightShadowMap, 0));
    float visibility = 0.0;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            visibility += texture(uFlashlightShadowMap,
                vec3(coord.xy + (vec2(x, y) - 0.5) * texel, coord.z - bias));
    float fade = smoothstep(uFlashlightShadowDistances.y, far, distanceFromLight);
    return mix(visibility * 0.25, 1.0, fade);
}

vec3 flashlightBeam(vec3 normal, vec3 position, vec3 direction, vec3 color, bool shadows) {
    if (all(equal(color, vec3(0.0)))) return vec3(0.0);
    float distanceFromLight = length(vWorldPosition - position);
    if (distanceFromLight >= uFlashlightCone.x) return vec3(0.0);
    vec3 fromLight = (vWorldPosition - position) / max(distanceFromLight, 0.001);
    float cone = smoothstep(uFlashlightCone.z, uFlashlightCone.y,
                           dot(fromLight, direction));
    float rangeFade = 1.0 - smoothstep(uFlashlightCone.x * 0.75, uFlashlightCone.x, distanceFromLight);
    float falloff = 1.0 / (1.0 + 0.025 * distanceFromLight * distanceFromLight);
    // Impostor normals describe a card rather than the photographed canopy.
    float facing = uUnlit ? 1.0 : max(dot(normal, -fromLight), 0.0);
    if (cone <= 0.0 || facing <= 0.0) return vec3(0.0);
    float visibility = shadows ? flashlightVisibility(facing, distanceFromLight) : 1.0;
    return color * (uNightBlend * cone * rangeFade * falloff * facing * visibility);
}

vec3 flashlight(vec3 normal) {
    if (uNightBlend <= 0.0) return vec3(0.0);
    vec3 light = flashlightBeam(normal, uFlashlightPosition, uFlashlightDirection, uFlashlightColor, true);
    for (int i = 0; i < uRemoteFlashlightCount; ++i)
        light += flashlightBeam(normal, uRemoteFlashlightPositions[i], uRemoteFlashlightDirections[i],
                                uRemoteFlashlightColor, false);
    return light;
}

vec3 pointLight(vec3 normal, vec3 position, vec3 color, float range) {
    if (all(equal(color, vec3(0.0)))) return vec3(0.0);
    vec3 toLight = position - vWorldPosition;
    float distanceFromLight = length(toLight);
    if (distanceFromLight >= range) return vec3(0.0);
    float rangeFade = 1.0 - smoothstep(range * 0.75, range, distanceFromLight);
    float facing = uUnlit ? 1.0 : max(dot(normal, toLight / max(distanceFromLight, 0.001)), 0.0);
    return color * (rangeFade * facing / (1.0 + distanceFromLight * distanceFromLight));
}

vec3 headlights(vec3 normal) {
    if (uHeadlightVehicleCount == 0 || uNightBlend <= 0.0) return vec3(0.0);
    vec3 light = vec3(0.0);
    for (int i = 0; i < uHeadlightVehicleCount * 2; ++i) {
        vec3 offset = vWorldPosition - uHeadlightPositions[i];
        float distanceSquared = dot(offset, offset);
        if (distanceSquared >= 3600.0) continue; // Outside the 60 m beam range.
        float distance = sqrt(distanceSquared);
        vec3 ray = offset / max(distance, 0.001);
        float cone = smoothstep(0.9063, 0.9781, dot(ray, uHeadlightDirections[i / 2]));
        float facing = uUnlit ? 1.0 : max(dot(normal, -ray), 0.0);
        float fade = 1.0 - smoothstep(45.0, 60.0, distance);
        light += vec3(7.0, 6.7, 5.8) * (uNightBlend * cone * facing * fade / (1.0 + 0.012 * distance * distance));
    }
    return light;
}

float alphaMaskCutoff() {
    if (!uHasTexture || uMinifiedAlphaCutoff <= 0.0) return uAlphaCutoff;
    // Screen-space footprint also accounts for zoom and oblique views. Preserve
    // the close-up mask, then recover diluted wires as filtering averages gaps.
    vec2 texels = vec2(textureSize(uBaseTexture, 0));
    vec2 dx = dFdx(vUV) * texels;
    vec2 dy = dFdy(vUV) * texels;
    float footprintSquared = max(dot(dx, dx), dot(dy, dy));
    float lod = 0.5 * log2(max(footprintSquared, 1.0));
    return mix(uAlphaCutoff, min(uAlphaCutoff, uMinifiedAlphaCutoff), smoothstep(1.0, 4.0, lod));
}

#ifdef WET_ASPHALT
uniform vec2 uWetness; // Road water and current rainfall.
#endif
#ifdef RAIN_PUDDLES
uniform sampler2D uShelterMap;
uniform vec4 uShelter;
uniform float uRainTime;

// World-space value noise keeps puddle outlines fixed as the camera moves.
float rainHash(vec2 cell) {
    vec3 p = fract(cell.xyx * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float roadNoise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = smoothstep(vec2(0.0), vec2(1.0), fract(p));
    return mix(mix(rainHash(cell), rainHash(cell + vec2(1, 0)), f.x),
               mix(rainHash(cell + vec2(0, 1)), rainHash(cell + vec2(1, 1)), f.x), f.y);
}

float ripple(vec2 p, float footprint) {
    // Randomize each impact within a cell, leaving room for the expanding
    // crest to dissipate before the boundary. Fade subpixel rings away.
    vec2 cell = floor(p);
    float cycle = uRainTime * 1.6 + rainHash(cell);
    vec2 seed = cell + floor(cycle) * vec2(7.0, 13.0);
    vec2 center = 0.29 + 0.42 * vec2(rainHash(seed), rainHash(seed + vec2(2, 5)));
    float age = fract(cycle);
    float d = length(fract(p) - center) - 0.25 * age;
    float width = max(0.012, footprint);
    float crest = 1.0 - smoothstep(0.0, width, abs(d));
    float trough = 1.0 - smoothstep(0.0, width, abs(d + 0.023));
    return (crest - trough) * (1.0 - age) * smoothstep(0.0, 0.12, age)
         * (1.0 - smoothstep(0.02, 0.065, footprint));
}

vec3 puddles(vec3 road, float distanceFromEye, float grazing, float slope) {
    vec2 p = vWorldPosition.xz;
    float footprint = length(fwidth(p));
    if (distanceFromEye >= 18.0 || slope <= 0.97) return road;
    vec3 local = (vWorldPosition - uShelter.xyz) * uShelter.w + 0.5;
    if (textureLod(uShelterMap, local.xz, 0.0).r >= local.y) return road;
    vec2 axis = mat2(0.8, 0.6, -0.6, 0.8) * p;
    float pools = 0.62 * roadNoise(axis * vec2(0.65, 0.88))
                + 0.27 * roadNoise(p * 2.1) + 0.11 * roadNoise(axis * 6.2);
    // As water recedes, the deepest parts of each pool dry last.
    float coverage = smoothstep(0.59, 0.64, pools - 0.26 * (1.0 - uWetness.x)) * smoothstep(0.97, 0.995, slope)
                   * (1.0 - smoothstep(12.0, 18.0, distanceFromEye));
    if (coverage <= 0.0) return road;
    float wave = uWetness.y > 0.0 ? uWetness.y * ripple(p * 1.38, footprint * 1.38) : 0.0;
    // Approximate the reflected overcast sky with the live horizon color.
    float reflection = 0.14 + 0.60 * grazing * grazing + 0.24 * wave;
    return mix(road, mix(road * 0.65, uHazeColor, clamp(reflection, 0.0, 1.0)), coverage);
}
#endif

#if !TOWN_GEOMETRY && !defined(TREE_CARDS)
// Four lattice values at once, interpolated in bind space. No extra texture
// bindings or dependencies on the palette UVs used by the polyart models.
float stainNoise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f *= f * (3.0 - 2.0*f);
    vec4 h = dot(cell, vec2(37.0, 113.0)) + vec4(0.0, 37.0, 113.0, 150.0);
    h = fract(h * .1031);
    h *= h + 33.33;
    h = fract(h * (h + h));
    return mix(mix(h.x,h.y,f.x), mix(h.z,h.w,f.x), f.y);
}
#endif

#ifdef WALL_FINISHES
// vUV holds the facade bay coordinate and metres below the local roofline.
vec3 wallColor(vec3 paint, vec3 outward, float distanceFromEye) {
    // Grain, mottling, bonded masonry and runoff share a mipmapped tile.
    // Sample before the distance cutoff so implicit derivatives are valid.
    vec4 fine = texture(uBaseTexture, vWallPattern.xy);
    vec4 broad = texture(uBaseTexture, vWallPattern.zw);
    float height = vWorldPosition.y - uWallFloor;
    float eave = 1.0 - smoothstep(.035, .36, vUV.y);
    float shade = 1.0 - .38 * eave;
    float facing = 1.0;
    if (height < .55) {
        float footing = .53 + .13 * smoothstep(0.0, .38, height);
        facing = smoothstep(.42, .445, height);
        shade *= mix(footing, 1.0, facing) * mix(.81, 1.0, smoothstep(.45, .55, height));
    }
    // Approximate the original sRGB foundation and eave profile in linear light.
    paint *= shade * shade * (.72 + .28 * shade);

    // A unit across vUV.x spans one window column. Compare its screen
    // derivative with metres along the wall to recover the actual width.
    float x = dot(vWorldPosition.xz, vec2(outward.z, -outward.x));
    float footprint = fwidth(x);
    float bayWidth = footprint / max(fwidth(vUV.x), .00001);
    float vertical = fwidth(height);
    float fromCenter = abs(fract(vUV.x) - .5) * bayWidth;
    if (distanceFromEye >= 100.0 || abs(outward.y) > .5) return paint;
    float fade = 1.0 - smoothstep(48.0, 100.0, distanceFromEye);
    float wear = vColor.a;
    float grain = fine.r - .5;
    float patches = .64 * broad.g + .36 * fine.g;
    float exposure = clamp((patches - .40) * 4.0, 0.0, 1.0);
    float runs = smoothstep(.53, .88, .68 * broad.a + .32 * fine.a);
    float dirt = wear * (.08 + .32 * exposure + .25 * eave);
    vec3 surface = paint * (1.0 + .26 * grain + (.22 + .62 * wear) * (patches - .5)) * (1.0 - dirt * runs);
    float wet = 0.0;
    if (height < 1.4) {
        // Runoff at the lower corners of the generated 1.2 m openings.
        float below = .90 - height;
        float drip = clamp(1.0 - 6.0 * abs(fromCenter - .60), 0.0, 1.0)
                   * clamp(min(below * 16.0, 1.0 - 1.2 * below), 0.0, 1.0);
        wet = 1.0 - smoothstep(.20, .87, height + .74 * (.5 - patches) - .18 * runs);
        surface *= 1.0 - wear * (wet * (vec3(.34, .22, .39) + .24 * runs) + drip * (.09 + .24 * runs));
    }
    if (uWallFinish == 1) {
        // Worn paint exposes the gray undercoat and then red brick.
        float erosion = patches + .095 * grain + .06 * runs
                      + .09 * wet + .07 * eave + .30 * wear;
        if (erosion > .974) {
            float chipped = smoothstep(.974, 1.003, erosion) * facing;
            float exposed = smoothstep(1.016, 1.042, erosion);
            vec3 brick = mix(vec3(.48, .43, .35), vec3(.53, .22, .105), smoothstep(.31, .45, fine.b));
            vec3 substrate = mix(vec3(.56, .51, .43), brick * (.32 + 1.25 * fine.b), exposed);
            surface = mix(surface, substrate * (1.0 + .36 * grain) * shade * shade, chipped);
        }
    } else if (uWallFinish == 2) {
        // Precast concrete. Soften narrow joints to their pixel footprint.
        float joint = min(.5 * bayWidth - fromCenter, abs(mod(height + 1.5, 3.0) - 1.5));
        float pixel = max(footprint, vertical);
        float seam = clamp((.021 + pixel - joint) / (.015 + pixel), 0.0, 1.0);
        surface *= 1.0 - facing * (.48 * seam / (1.0 + 26.0 * pixel) + .09 * runs);
    } else if (uWallFinish == 3) {
        // Folded sheet metal, with a bright and dark bevel on each rib.
        float t = fract(x / .19);
        float rib = max(0.0, 1.0 - 11.0 * abs(t - .13)) - max(0.0, 1.0 - 11.0 * abs(t - .39));
        float resolved = 1.0 - smoothstep(.009, .050, footprint);
        surface *= 1.0 + facing * resolved * (.30 * rib - .09 * (1.0 - smoothstep(.1, .2, abs(t - .26))));
    } else if (uWallFinish == 4) {
        surface *= 1.0 + facing * 1.18 * (fine.b - .5);
    }
    return mix(paint, surface, fade);
}
#endif

#if TOWN_GEOMETRY && !defined(GRASS_TUFTS)
void groundDetail(inout vec3 color, inout vec3 normal, float distanceFromEye) {
    vec2 p = vWorldPosition.xz;
    // Keep derivatives defined across distance and green-coverage boundaries.
    vec2 dx = dFdx(p), dy = dFdy(p);
    if (distanceFromEye >= 65.0) return;
    bool grass = uGroundSurface == 1;
    vec2 mask = vec2(0.0);
    if (distanceFromEye < 24.0) {
        vec2 uv = (p - uGroundCenter.xz)*uGroundCenter.w + .5;
        mask = textureLod(uGroundField, uv, 2.0).ba;
    }
    float fade = 1.0 - smoothstep(25.0, 65.0, distanceFromEye);
    float strength = fade;
    if (grass) {
        float green = (color.g - max(color.r,color.b)) / max(color.g,.0001);
        strength *= smoothstep(.02,.22,green);
        // The town draws terrain before its fitted overlays. Skip the
        // expensive detail lookups beneath continuous road coverage.
        if (mask.x == 1.0 || (strength == 0.0 && mask == vec2(0.0))) return;
    }
    float scale = grass ? 1.4 : (uGroundSurface == 2 ? 4.7 : 2.15);
    vec4 fine = textureGrad(uGroundTexture, p/scale, dx/scale, dy/scale);
    // Broad variation is band-limited at bake time. Roads can reuse the
    // sub-metre pattern already packed with their grit.
    float patchiness = grass ? textureLod(uGroundTexture, p/28.0, 2.0).a : fine.a;
    if (grass) {
        float dry = smoothstep(.52,.75,patchiness + .10*(fine.r-.5));
        color = mix(color, vec3(color.g*1.12, color.g*.88, color.b*.8 + color.g*.11), .6*dry*strength);
    }
    color *= 1.0 + strength * ((fine.r*2.0-1.0)*(grass ? .55 : .91) + .21*(patchiness-.5));
    // The stored slopes are in world X/Z. Preserve the underlying terrain
    // gradient and let the normal mips converge to a flat surface.
    normal = normalize(normal + vec3(fine.g-.5, 0.0, fine.b-.5)*(.53*strength));
    if (distanceFromEye < 24.0) {
        float local = 1.0 - smoothstep(16.0,24.0,distanceFromEye);
        if (grass) {
            float soil = local * smoothstep(.04,.94,mask.y + .18*(fine.r-.5)*mask.y);
            color = mix(color, vec3(.66,.44,.28)*color.g, .8*soil);
        }
        // Filtered union coverage finds the outer shoulder, including where
        // strips overlap at intersections. Break it up with grain and dust.
        float edge = grass ? mask.x : 1.0-mask.x;
        float dust = local * smoothstep(.015,.39,edge) * clamp(1.65*fine.a + fine.r - .55,0.0,1.0);
        color = mix(color, vec3(.29,.194,.103) * (.52+fine.r), .68*dust);
    }
}
#endif

#if TOWN_GEOMETRY && !defined(GRASS_TUFTS) && !defined(OPAQUE_TERRAIN)
vec3 waterReflection(vec3 body, vec3 normal, float distanceFromEye, float sunVisibility) {
    // Radians per pixel. Damp each wave before its crests can alias at grazing angles.
    float bend = sin(vWaterPhase.z);
    vec2 phase = vWaterPhase.xy + vec2(1.8, -2.3) * bend;
    float broad = sin(phase.x);
    phase.y += 1.6 * broad;
    vec2 footprint = fwidth(phase);
    vec2 resolved = vec2(1.0);
    if (any(greaterThan(footprint, vec2(.35))))
        resolved -= smoothstep(vec2(.35), vec2(2.5), footprint);
    float fine = sin(phase.y);
    vec2 tilt = .042 * resolved.x * broad * vWaterAxes.xy + .065 * resolved.y * fine * vWaterAxes.zw;
    vec3 waveNormal = normalize(normal + vec3(tilt.x, 0.0, tilt.y) * sign(normal.y));
    body *= mix(vec3(1.0), vec3(2.85, 1.08, .58), clamp(vUV.y, 0.0, 1.0));
    body *= 1.0 + .50 * sunVisibility * dot(waveNormal - normal, uSunDirection);

    vec3 toEye = (uEye - vWorldPosition) / max(distanceFromEye, .001);
    vec3 reflected = reflect(-toEye, waveNormal);
    float height = clamp(reflected.y, 0.0, 1.0);
    vec3 sky = mix(uHazeColor, uSkyAmbient * vec3(.40, .65, 1.0), height * (2.0 - height));
    float grazing = 1.0 - clamp(abs(dot(waveNormal, toEye)), 0.0, 1.0);
    float squared = grazing * grazing;
    float fresnel = .035 + .92 * squared * squared * grazing;
    float glint = clamp((dot(reflected, uSunDirection) - .994) / .006, 0.0, 1.0);
    return mix(body, sky * (.70 + .30 * sunVisibility), fresnel) + uSunColor * (sunVisibility * glint * glint * .72);
}
#endif

void main() {
#ifdef ACTOR_EYESIGHT
    // Zero-alpha actors must not write depth and hide scenery/other actors.
    if (vActorOpacity <= 0.0) discard;
#endif
#if ZOMBIE_WOUNDS
    uint wound = 0u;
    if (!uShadowPass && vWoundBase > 0)
        wound = texelFetch(uZombieWounds, vWoundBase - 1 + uZombieTriangleOffset + gl_PrimitiveID).r;
    if ((wound & 1u) != 0u) discard;
    bool cavityInterior = !gl_FrontFacing && (wound & 2u) != 0u;
    if (!gl_FrontFacing && uZombieCullBackfaces && !cavityInterior) discard;
#endif
#ifndef OPAQUE_TERRAIN
    if (uForestVisibility.z > 0.0) {
        vec2 offset = vWorldPosition.xz - uForestVisibility.xy;
        if (dot(offset, offset) > uForestVisibility.z * uForestVisibility.z) discard;
    }
#endif
#ifdef PACKED_BUILDINGS
    // Packed opaque triangles use vertex alpha for sidedness in both color
    // and shadow passes. Ordinary materials retain hardware face culling.
    if (uAlphaMode == 3 && !gl_FrontFacing && vColor.a < 0.5) discard;
#endif
#ifdef GRASS_TUFTS
    vec4 color = vColor;
#else
    vec4 color = uBaseColor * vColor;
    if (uHasTexture && uWallFinish == 0 && (!uShadowPass || uAlphaMode == 1)) color *= texture(uBaseTexture, vUV);
#endif
#if ZOMBIE_WOUNDS
    if (cavityInterior) color = vec4(0.231, 0.00792, 0.0132, 1.0);
#endif
    if (uAlphaMode == 1 && color.a < alphaMaskCutoff()) discard;
    if (uShadowPass) {
        fragColor = vec4(0.0);
        return;
    }
    float distanceFromEye = length(vWorldPosition - uEye);
    vec3 normal = normalize(vNormal);
#ifdef WALL_FINISHES
    if (uWallFinish != 0) color.rgb = wallColor(color.rgb, normal, distanceFromEye);
#endif
#ifndef GRASS_TUFTS
    if (!gl_FrontFacing) normal = -normal;
#endif
#if !TOWN_GEOMETRY && !defined(TREE_CARDS)
    if (vBodyStain.w > .001 && distanceFromEye < 50.0) {
        float coverage = .54 * vBodyStain.w;
        if (distanceFromEye < 22.0) {
            vec3 p = vBodyStain.xyz;
            vec2 surface = vec2(p.x + .73*p.z, p.y - .37*p.z);
            float pattern = .57*stainNoise(surface * vec2(17,9))
                          + .29*stainNoise(surface * vec2(48,23))
                          + .14*stainNoise(surface * 137.0);
            // A saturated region stays soaked even between the darker flecks.
            float stain = mix(.24*vBodyStain.w, 1.0,
                              smoothstep(.60, .685, pattern + .255*vBodyStain.w));
            coverage = mix(.87*stain*smoothstep(0.0,.22,vBodyStain.w), coverage,
                           smoothstep(13.0,22.0,distanceFromEye));
        }
        vec3 soaked = color.rgb * vec3(.32,.052,.068) + vec3(.115,.002,.004);
        color.rgb = mix(color.rgb, soaked, coverage * (1.0-smoothstep(35.0,50.0,distanceFromEye)));
    }
#endif
#if TOWN_GEOMETRY && !defined(GRASS_TUFTS)
    if (uGroundSurface > 0 && uGroundSurface < 5) groundDetail(color.rgb, normal, distanceFromEye);
#endif
    float sunFacing = max(dot(normal, uSunDirection), 0.0);
    vec3 ambient = mix(uGroundAmbient, uSkyAmbient, normal.y * 0.5 + 0.5);
#if !TOWN_GEOMETRY
    float canopyLight = mix(vCanopyLight.x, vCanopyLight.y, smoothstep(0.20, 0.95, vCanopyHeight));
#else
    const float canopyLight = 1.0;
#endif
    // Static canopy cover affects daylight only. Keep the night palette and
    // add the flashlight afterwards so the beam can illuminate forest interiors.
    float sunVisibility = uUnlit ? 1.0 : sunlightVisibility(sunFacing, distanceFromEye);
    vec3 light = uUnlit ? uUnlitLight * mix(canopyLight, 1.0, uNightBlend)
                        : ambient + uSunColor * sunFacing * sunVisibility;
#ifndef TOWN_DAYLIGHT
    light += flashlight(normal);
    light += pointLight(normal, uMuzzleFlashPosition, uMuzzleFlashColor, uMuzzleFlashRange);
    for (int i = 0; i < uExplosionCount; ++i)
        light += pointLight(normal, uExplosionPositions[i], uExplosionColors[i], uExplosionRanges[i]);
    light += headlights(normal);
#endif
#ifdef STREETLIGHT_RECEIVER
    light += vec3(1.15, 0.62, 0.21) * vStreetlight;
#endif
    vec3 linearColor = max(color.rgb * light, vec3(0.0));
#ifdef WET_ASPHALT
    // A wet road looks darker head-on and picks up more of the horizon
    // at shallow angles. Use the same linear sky color as fog and lightning.
    vec3 toEye = (uEye - vWorldPosition) / max(distanceFromEye, 0.001);
    float grazing = 1.0 - clamp(abs(dot(normal, toEye)), 0.0, 1.0);
    float sheen = 0.48 * grazing * grazing * grazing;
    vec3 wetColor = mix(linearColor * 0.54, uHazeColor, sheen);
#ifdef RAIN_PUDDLES
    wetColor = puddles(wetColor, distanceFromEye, grazing, abs(normal.y));
#endif
    linearColor = mix(linearColor, wetColor, uWetness.x);
#endif
#if TOWN_GEOMETRY && !defined(GRASS_TUFTS) && !defined(OPAQUE_TERRAIN)
    if (uGroundSurface == 5)
        linearColor = waterReflection(linearColor, normal, distanceFromEye, sunVisibility);
#endif
    // Haze affects unlit tree cards too, after alpha discard and lighting but
    // before output encoding. Keep material alpha intact for blended surfaces.
    if (uHazeDensity > 0.0 || uGroundFog.z > 0.0) {
        float transmission = 1.0;
        if ((uHazeDensity > 0.0 && distanceFromEye > uHazeStart) ||
            (uGroundFog.z > 0.0 && distanceFromEye > uGroundFog.w)) {
            float opticalDepth = max(uHazeDensity, 0.0) * max(distanceFromEye - uHazeStart, 0.0)
                               + groundFogDepth(distanceFromEye);
            transmission = exp(-opticalDepth);
        }
#ifdef ACTOR_EYESIGHT
        // Eyesight attenuates the fog contribution, retaining the scene's
        // density and height profile for every other surface.
        transmission = mix(1.0, transmission, uActorFogScale);
#endif
        linearColor = mix(uHazeColor, linearColor, transmission);
    }
#ifdef ACTOR_EYESIGHT
    float luminance = dot(linearColor, vec3(0.2126, 0.7152, 0.0722));
    linearColor = max(mix(vec3(luminance), linearColor, vActorSaturation), vec3(0.0));
#endif
    // Base-color textures are uploaded as sRGB and decoded by the sampler.
    // Encode explicitly so offscreen and native framebuffers look the same.
    vec3 srgb = mix(12.92 * linearColor,
                    1.055 * pow(linearColor, vec3(1.0 / 2.4)) - 0.055,
                    step(vec3(0.0031308), linearColor));
    fragColor = vec4(srgb, uAlphaMode == 2 ? color.a : 1.0);
#ifdef ACTOR_EYESIGHT
    fragColor.a *= vActorOpacity;
#endif
}
