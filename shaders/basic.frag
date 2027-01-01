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
#if defined(VISIBILITY_RESOLVE) || defined(SURFACE_RESOLVE)
in vec2 uv;
#ifdef VISIBILITY_RESOLVE
uniform usampler2D uVisibility;
uniform samplerBuffer uRecords;
#else
uniform usampler2D uSurface;
uniform sampler2D uSurfaceDepth;
uniform vec3 uDepthParams;
#endif
uniform mat3 uViewRay;
uniform float uActorFogScale;
vec3 vNormal, vWorldPosition = vec3(0.0);
float vActorSaturation;
const float vActorOpacity = 1.0;
const vec2 vUV = vec2(0.0);
#else
in vec3 vNormal;
in vec2 vUV;
#ifdef SPRAY_PAINT
flat in vec2 vBrush;
#endif
in vec4 vColor;
in vec3 vWorldPosition;
#ifdef VEHICLE_BODY
in vec3 vChassisPosition;
uniform vec4 uWheelWell;
flat in vec4 vVehicleFinish;
in float vPanelDamage;
uniform vec4 uVehicleDamageFit;
uniform sampler2D uVehicleFinishMap; // Linear dust, oxide, chips, panel light.
uniform vec4 uVehicleFinishUV;
uniform sampler2D uVehicleNoise;
uniform vec4 uVehicleWindows; // Y and Z bounds, zero outside vehicle bodies.
uniform vec4 uHeadlightLens, uBrakeLens, uReverseLens;
uniform vec4 uHeadlightLenses[16]; // Actual lamp positions and individual enable flags.
uniform vec2 uRearPanel; // Lateral center and minimum Z of the rear lenses.
#ifndef SOLID_VEHICLE
uniform vec3 uVehiclePass; // Cut row count, selected part, minimum source Y.
uniform vec4 uVehicleCuts[80]; // Up to 10 panes, 8 door surfaces and two lid surfaces.
bool vehiclePanelVisible() {
    if (vChassisPosition.y < uVehiclePass.z) return false;
    vec4 p = vec4(vChassisPosition, 1.0);
    for (int i = 0; i < int(uVehiclePass.x); i += 4) {
        float v = dot(uVehicleCuts[i+1], p);
        if (v < 0.0 || v > 1.0 || abs(dot(uVehicleCuts[i+2], p)) > 1.0) continue;
        float u = dot(uVehicleCuts[i], p);
        vec3 cut = uVehicleCuts[i+3].xyz;
        if (u >= v*cut.x && u <= 1.0+v*cut.y) return cut.z == uVehiclePass.y;
    }
    return uVehiclePass.y == 0.0;
}
#endif
#endif
#ifdef ACTOR_EYESIGHT
flat in float vActorOpacity;
flat in float vActorSaturation;
uniform float uActorFogScale;
#endif
#endif
uniform vec3 uForestVisibility; // World X/Z center, horizontal radius; zero disables.
#if !TOWN_GEOMETRY
in vec4 vBodyStain;
in float vCanopyHeight;
flat in vec2 vCanopyLight;
#if !defined(ACTOR_EYESIGHT) && !defined(ACTOR_INSTANCES) && !defined(TREE_CARDS) && !defined(SOLID_VEHICLE)
// The general wound and streetlight programs can also draw props and cars.
uniform bool uAnimated;
#endif
#endif
#if ZOMBIE_WOUNDS
flat in int vWoundBase;
uniform usamplerBuffer uZombieWounds;
uniform int uZombieTriangleOffset;
uniform bool uZombieCullBackfaces;
#endif

#ifdef PROP_HIGHLIGHTS
uniform bool uPropHighlights;
#endif
uniform vec4 uBaseColor;
uniform sampler2D uBaseTexture;
#ifdef CROP_COLUMN
uniform float uWheatRows; // Rows per repeat, zero on overhead-only wheat and other surfaces.
#endif
#ifdef DAYLIGHT_TREES
// Renderer::chooseDaylightTreeColor and uploadTreeRecords guarantee these inputs.
const bool uHasTexture = true;
const float uMinifiedAlphaCutoff = 0.;
const bool uAerialPerspective = true;
const float uNightBlend = 0.;
const bool groundFogFromEye = true;
#else
uniform bool uHasTexture;
uniform float uMinifiedAlphaCutoff; // Zero keeps the material's fixed cutoff.
uniform bool uAerialPerspective; // Use sky light in the air above water.
uniform float uNightBlend;
const bool groundFogFromEye = false;
#endif
#ifdef CLEAR_DAY_TREE_DETAIL
const float uClearSkyWeight = 1.;
const int uRemoteFlashlightCount = 0;
#else
uniform float uClearSkyWeight; // Fade the clear-air colour into the local weather.
uniform int uRemoteFlashlightCount;
uniform int uRearLampGroupCount;
#endif
#if defined(TREE_CARDS) && !TOWN_GEOMETRY && !defined(CROP_SURFACE) && !defined(TREE_DEPTH)
#define CANOPY_COLOR
uniform bool uTreeCanopyShading;
#ifndef DAYLIGHT_TREES
uniform vec3 uMoonFoliage;
#endif
#endif
// CosmeticDetail in graphics_settings.hpp. Cached and Full share close-up
// surface finishes. Full also varies the crown light in world space.
const int DETAIL_OFF = 0;
const int DETAIL_LOW = 1;
const int DETAIL_FULL = 3;
#ifdef COSMETICS_OFF
// Fold the finish branches away while retaining paint, damage, lamps and water.
const int uCosmeticDetail = DETAIL_OFF;
#elif defined(CLEAR_DAY_TREE_DETAIL)
const int uCosmeticDetail = CLEAR_DAY_TREE_DETAIL;
#else
uniform int uCosmeticDetail;
#endif
#if defined(WORLD_WALLS) || defined(WORLD_GROUND)
in vec2 vPageUV;
#ifndef WORLD_BAKE
uniform sampler2DArray uMaterialPages;
#endif
#endif
#ifdef WORLD_WALLS
flat in float vWallLayer;
#endif
#ifdef WORLD_GROUND
uniform vec4 uGroundPage;
#endif
#if TOWN_GEOMETRY && defined(PACKED_BUILDINGS) && !defined(OPAQUE_TERRAIN)
#define WALL_FINISHES
// WallFinish in model.hpp: ordinary material, plaster, panels, metal, blocks.
uniform int uWallFinish;
#ifndef COSMETICS_OFF
in vec4 vWallPattern;
#endif
uniform float uWallFloor;
uniform sampler2D uFoundation;
#else
const int uWallFinish = 0;
#endif
#if TOWN_GEOMETRY && !defined(TOWN_BUILDINGS) && !defined(VISIBILITY_RESOLVE) && !defined(CROP_SURFACE)
#define GROUND_SURFACES
uniform int uGroundSurface; // 0 off, 1 grass, 2 asphalt, 3 dirt, 4 gravel, 5 water
#if !defined(OPAQUE_TERRAIN) && !defined(SURFACE_RESOLVE)
#define WATER_SURFACE
in vec3 vWaterPhase;
in vec4 vWaterAxes;
#endif
uniform sampler2D uGroundTexture;
uniform sampler2D uGroundEdges;
uniform sampler2D uGravel;
#ifdef TERRAIN_UPSAMPLE
uniform sampler2D uTerrainColor;
uniform vec2 uScreenTexel;
#endif
#endif
#if defined(GROUND_SURFACES) || defined(WALL_FINISHES)
uniform sampler2D uGroundField;
uniform vec4 uGroundCenter; // W is zero when ground detail is disabled.
#endif
#ifdef OPAQUE_TERRAIN
// The daylight terrain draw has no masks or per-pixel clipping.
const bool uUnlit = false;
const int uAlphaMode = 0;
const bool uShadowPass = false;
#elif defined(VISIBILITY_RESOLVE) || defined(SURFACE_RESOLVE)
bool uUnlit = false;
const int uAlphaMode = 0;
uniform bool uShadowPass;
#elif defined(OPAQUE_CROWD)
uniform bool uUnlit;
const int uAlphaMode = 0;
uniform bool uShadowPass;
#elif defined(TREE_CARDS)
// uploadTrees requires unlit, alpha-masked materials for every card.
const bool uUnlit = true;
const int uAlphaMode = 1;
#ifdef TREE_DEPTH
// Use the shadow mask test without adding a branch to the colour shader.
const bool uShadowPass = true;
#elif !defined(INDEXED_TREES) && !defined(CROP_SURFACE)
// The streamed tree program also casts sun and flashlight shadows.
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
uniform bool uShadows;
uniform sampler2DShadow uShadowMap;
uniform vec2 uShadowHalfTexel; // Half a texel in UV space for the square sun and flashlight maps.
uniform mat4 uSunMatrix;
uniform vec3 uEye;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;
#ifndef TREE_CARDS
uniform sampler2D uCanopyMap;
uniform vec4 uCanopyUV; // World X/Z origin and inverse extent. Zero scale disables sampling.
uniform vec2 uCanopyHeight;
uniform vec3 uCanopySky, uCanopyGround;
#endif
uniform float uShadowDistance;
uniform float uShadowFadeStart;
// Closed sun-shadow shell of the camera's resident house; zero width disables.
// xy: horizontal unit axis, zw: projected bounds, in world metres.
uniform vec4 uInteriorShellU;
uniform vec4 uInteriorShellV;
uniform vec2 uInteriorShellHeights; // Floor, final ceiling, in world metres.
uniform sampler2D uInteriorSunMask;
uniform vec4 uInteriorSunGrid; // X/Z origin in metres, texels per metre. Zero scale disables.
uniform int uInteriorShellVertexCount; // Zero keeps the rectangular fast path.
uniform vec2 uInteriorShellVertices[128]; // Outer boundary and courtyard rings.
uniform int uInteriorShellNext[128]; // Next vertex within the same closed ring.
uniform vec3 uHazeColor;
uniform float uHazeDensity;
uniform float uHazeStart;
uniform vec4 uGroundFog; // Base Y, inverse layer height, base density, clear distance.
uniform vec3 uUnlitLight;
uniform float uBeamExposure;
uniform vec3 uBeamRanges; // Eye distances in meters: flashlight far, vehicle lights near and far.
uniform int uHeadlightVehicleCount;
// Three vec4s per car, matching SceneBeams::HeadlightBeam.
uniform vec4 uHeadlightBeams[24]; // Origin/range, direction/power, down/spread.
uniform vec4 uRearLampBounds[8]; // World centre and squared radius.
uniform vec4 uRearLamps[32]; // Brake L/R, reverse L/R. W holds direction XYZ then the active mask.
uniform vec3 uFlashlightPosition;
uniform vec3 uFlashlightDirection;
uniform bool uFlashlightShadows;
uniform sampler2DShadow uFlashlightShadowMap;
uniform mat4 uFlashlightMatrix;
uniform vec3 uFlashlightShadowDistances; // Near plane, fade start, shadow distance, in meters.
uniform vec3 uFlashlightColor;
uniform vec3 uFlashlightCone; // Range in meters, cosine of inner/outer half angles.
uniform vec3 uRemoteFlashlightPositions[8];
uniform vec3 uRemoteFlashlightDirections[8];
uniform vec3 uRemoteFlashlightColor;
uniform vec3 uMuzzleFlashPosition;
uniform vec3 uMuzzleFlashColor;
uniform vec2 uMuzzleFlashRange; // Radius from muzzle, furthest possible receiver from eye (metres).
uniform int uExplosionCount;
uniform vec3 uExplosionPositions[8];
uniform vec3 uExplosionColors[8];
uniform float uExplosionRanges[8];

#ifdef SURFACE_WRITE
// RG32UI. The first word stores three 10-bit square-root encoded color
// channels, unlit and prelit. The second stores the octahedral normal,
// actor saturation (or two 5-bit lamp intensities) and two flags.
layout(location = 0) out uvec2 packedSurface;
vec4 fragColor;
void storeSurface(vec3 albedo, vec3 normal, bool grass, bool prelit) {
    uvec3 rgb = uvec3(round(sqrt(clamp(albedo,0.0,4.0))*511.5));
    uint color = rgb.x | (rgb.y << 10u) | (rgb.z << 20u);
    if (uUnlit) color |= 0x40000000u;
    if (prelit) color |= 0x80000000u;
    vec3 n = normal / max(dot(abs(normal),vec3(1)),1e-12);
    if (n.z < 0.0) n.xy = (1.0-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
    uvec2 oct = uvec2(round((n.xy+1.0)*511.5));
    uint info = oct.x | (oct.y << 10u);
    if (grass) info |= 0x40000000u;
#ifdef ACTOR_EYESIGHT
    info |= 0x80000000u | (uint(round(clamp(vActorSaturation,0.0,4.0)*255.0)) << 20u);
#endif
    packedSurface = uvec2(color,info);
}
#else
layout(location = 0) out vec4 fragColor;
#if defined(TREE_CARDS)
layout(location = 1) out float foliageDepth;
#endif
#endif

float groundFogDepth(float distanceFromEye) {
#ifdef DAYLIGHT_TREES
    float fogLength = distanceFromEye;
    float startY = uEye.y;
#else
    float fogLength = max(distanceFromEye - uGroundFog.w, 0.0);
    if (uGroundFog.z <= 0.0 || fogLength <= 0.0) return 0.0;
    // Integrate only the ray segment beyond the clear foreground. Work in
    // normalized layer heights: density is clamp(1 - height, 0, 1).
    float startY = mix(uEye.y, vWorldPosition.y, uGroundFog.w / distanceFromEye);
#endif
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

// Work in linear light before fog and output encoding. The cool floor
// keeps shaded silhouettes apart. Scale all channels by the same factor
// above the shoulder so sunlit plaster and flashlight spots keep their hue.
vec3 paintedLight(vec3 light) {
    float value = dot(light, vec3(.2126,.7152,.0722));
    float shade = 1.0 - smoothstep(.025,.225,value);
    vec3 floorLight = vec3(.004,.007,.013);
#ifdef CANOPY_COLOR
    // At night the regular shadow floor nearly matches the horizon.
    // Keep dark crowns readable against it before distance fog is applied.
    floorLight *= 1. - .67 * smoothstep(.85, 1., uNightBlend);
#endif
    light += shade * (floorLight - .24 * light);
    float peak = max(light.r, max(light.g,light.b));
    if (peak > .67) {
        float excess = peak - .67;
        light *= (.67 + .33 * (1.0 - exp(-3.0 * excess))) / peak;
    }
    return light;
}

// The clear sky leaves some surface colour in distant silhouettes by day.
// Rain, mist and full night restore the local horizon and optical depth.
vec3 aerialPerspective(vec3 light, float distanceFromEye, float transmission, float fogScale) {
    float amount = 1.0 - transmission;
    vec3 air = uHazeColor;
    if (uAerialPerspective) {
        float daylight = mix(.22, .80, smoothstep(3.,46.,distanceFromEye));
        vec3 hue = mix(vec3(.208,.316,.428), vec3(.045,.078,.172), uNightBlend);
        float tint = mix(.71, 1.12, smoothstep(55.,220.,distanceFromEye));
        air = mix(air, hue * tint, uClearSkyWeight);
        amount = min(1., amount * mix(1., mix(daylight, 1.31, uNightBlend), uClearSkyWeight));
    }
    return mix(light, air, amount * fogScale);
}

float sunlightVisibility(float sunFacing, float distanceFromEye) {
    if (!uShadows || sunFacing <= 0.0) return 1.0;
#if !defined(TOWN_DAYLIGHT) || defined(SURFACE_RESOLVE)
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
            // Only cells wholly inside the shell are marked. Resolve all
            // boundary cells and courtyard openings with the exact test.
            if (uInteriorSunGrid.z > 0.0) {
                ivec2 cell = ivec2((vWorldPosition.xz - uInteriorSunGrid.xy) * uInteriorSunGrid.zw);
                ivec2 last = textureSize(uInteriorSunMask, 0) - 1;
                if (texelFetch(uInteriorSunMask, clamp(cell, ivec2(0), last), 0).r > 0.5) return 0.0;
            }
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
    float visibility = 0.0;
    // Four hardware-filtered depth comparisons keep edges soft at low cost.
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            visibility += texture(uShadowMap, vec3(coord.xy + (vec2(x, y) * 2.0 - 1.0) * uShadowHalfTexel.x,
                                                    coord.z - bias));
    if (distanceFromEye <= uShadowFadeStart) return visibility * 0.25;
    float fade = smoothstep(uShadowFadeStart, uShadowDistance, distanceFromEye);
    return mix(visibility * 0.25, 1.0, fade);
}

float flashlightVisibility(float facing, float distanceFromLight) {
    if (!uFlashlightShadows || distanceFromLight >= uFlashlightShadowDistances.z) return 1.0;
    vec4 clip = uFlashlightMatrix * vec4(vWorldPosition - uFlashlightPosition, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 coord = clip.xyz / clip.w * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) return 1.0;
    // Perspective depth is nonlinear. Convert a small world-space receiver bias
    // to depth units; a fixed normalized bias would erase distant spot shadows.
    float meters = max(0.002, 0.01 * (1.0 - facing));
    float near = uFlashlightShadowDistances.x;
    float far = uFlashlightShadowDistances.z;
    float bias = (far * near / (far - near)) * meters / (clip.w * max(clip.w - meters, near));
    float visibility = 0.0;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            visibility += texture(uFlashlightShadowMap,
                vec3(coord.xy + (vec2(x, y) * 2.0 - 1.0) * uShadowHalfTexel.y, coord.z - bias));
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
    return color * (cone * rangeFade * falloff * facing * visibility);
}

vec3 flashlight(vec3 normal) {
    vec3 light = flashlightBeam(normal, uFlashlightPosition, uFlashlightDirection, uFlashlightColor, true);
    for (int i = 0; i < uRemoteFlashlightCount; ++i)
        light += flashlightBeam(normal, uRemoteFlashlightPositions[i], uRemoteFlashlightDirections[i],
                                uRemoteFlashlightColor, false);
    return light;
}

float pointFalloff(vec3 normal, vec3 toLight, float distanceFromLight, float range) {
    float rangeFade = 1.0 - smoothstep(range * 0.75, range, distanceFromLight);
    float facing = uUnlit ? 1.0 : max(dot(normal, toLight / max(distanceFromLight, 0.001)), 0.0);
    return rangeFade * facing / (1.0 + distanceFromLight * distanceFromLight);
}

vec3 pointLight(vec3 normal, vec3 position, vec3 color, float range) {
    if (all(equal(color, vec3(0.0)))) return vec3(0.0);
    vec3 toLight = position - vWorldPosition;
    float distanceFromLight = length(toLight);
    if (distanceFromLight >= range) return vec3(0.0);
    return color * pointFalloff(normal, toLight, distanceFromLight, range);
}

bool inLightBounds(vec4 bounds) {
    vec3 offset = vWorldPosition - bounds.xyz;
    return dot(offset, offset) < bounds.w;
}

const float rearLightRange = 2.0;

vec3 rearLight(vec3 normal, vec3 position, vec3 direction, vec3 tint, vec2 angles) {
    vec3 toLight = position - vWorldPosition;
    float d = length(toLight);
    if (d >= rearLightRange) return vec3(0.0);
    float alignment = -dot(toLight, direction) / max(d, 0.001);
    float weight = smoothstep(angles.x, angles.y, alignment);
    return tint * (weight * pointFalloff(normal, toLight, d, rearLightRange));
}

void addRearLights(inout vec3 light, vec3 normal, int group) {
    int first = 4 * group;
    vec3 rear = vec3(uRearLamps[first].w, uRearLamps[first + 1].w, uRearLamps[first + 2].w);
    int mask = int(uRearLamps[first + 3].w);
    // Soft, wide red glow and a more concentrated white reversing light.
    for (int side = 0; side < 2; ++side) {
        if ((mask & (1 << side)) != 0)
            light += rearLight(normal, uRearLamps[first + side].xyz, rear,
                               0.61 * vec3(1.55, .025, .008), vec2(-.62, .40));
        if ((mask & (4 << side)) != 0)
            light += rearLight(normal, uRearLamps[first + 2 + side].xyz, rear,
                               vec3(1.35, 1.27, 1.1), vec2(-.31, .54));
    }
}

#include "headlight.glsl"

float headlightIntensity(vec3 normal, int car) {
    vec4 origin = uHeadlightBeams[3 * car];
    vec4 direction = uHeadlightBeams[3 * car + 1];
    vec4 shape = uHeadlightBeams[3 * car + 2];
    return direction.w * headlightBeam(vWorldPosition - origin.xyz, direction.xyz, shape, origin.w, normal, uUnlit);
}

vec3 beamLighting(vec3 normal, float distanceFromEye) {
    vec3 beams = vec3(0.0);
    // Remote beams can hit surfaces outside the camera flashlight's cone.
    vec3 offset = vWorldPosition - uFlashlightPosition;
    if (distanceFromEye < uBeamRanges.x && (uRemoteFlashlightCount > 0 ||
            dot(offset, uFlashlightDirection) > uFlashlightCone.z * length(offset)))
        beams = flashlight(normal);
    if (distanceFromEye >= uBeamRanges.y && distanceFromEye < uBeamRanges.z) {
        // All headlights share a tint. Sum brightness first and keep the
        // common single car on constant indices.
        float intensity = 0.0;
        if (uHeadlightVehicleCount > 0) intensity = headlightIntensity(normal, 0);
#ifndef CLEAR_DAY_TREE_DETAIL
        for (int i = 1; i < uHeadlightVehicleCount; ++i)
            intensity += headlightIntensity(normal, i);
#endif
        vec3 lamps = headlightColor * intensity;
#ifndef CLEAR_DAY_TREE_DETAIL
        for (int i = 0; i < uRearLampGroupCount; ++i)
            if (inLightBounds(uRearLampBounds[i])) addRearLights(lamps, normal, i);
#endif
        beams += lamps;
    }
    return uBeamExposure * beams;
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

#if defined(RAIN_PUDDLES) || defined(CANOPY_COLOR) || defined(SPRAY_PAINT)
// Stable noise in world space or the local coordinates of a decal.
float cellHash(vec2 cell) {
    vec3 p = fract(cell.xyx * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float worldNoise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = smoothstep(vec2(0.0), vec2(1.0), fract(p));
    return mix(mix(cellHash(cell), cellHash(cell + vec2(1, 0)), f.x),
               mix(cellHash(cell + vec2(0, 1)), cellHash(cell + vec2(1, 1)), f.x), f.y);
}
#endif

#ifdef CANOPY_COLOR
void lightCanopy(inout vec3 color, inout vec3 light, float crown, float distanceFromEye, vec3 coarse) {
    float day = 1. - uNightBlend;
    float cover = min(1., 12. * (1. - vCanopyLight.x)) * day;
    vec3 canopyTint = mix(vec3(.78,.93,1.18), vec3(1.19,1.03,.82), crown);
    light *= mix(vec3(1.), canopyTint, cover);
    color += vec3(.005,.010,.018) * cover;
    if (!uAerialPerspective || !uTreeCanopyShading || uCosmeticDetail == DETAIL_OFF || day == 0.) return;

    // Keep more of the fine branch contrast within walking distance.
    const vec3 luma = vec3(.2126,.7152,.0722);
    float nearby = 1. - smoothstep(20., 55., distanceFromEye);
    if (uHasTexture && uCosmeticDetail > DETAIL_LOW) {
        vec3 clusters = coarse * uBaseColor.rgb * vColor.rgb;
        float broad = dot(clusters, luma);
        float variation = smoothstep(.024, .110, broad) - .38;
        float delta = (broad - dot(color, luma)) * mix(.46, .20, nearby);
        color += day * (vec3(.91,.99,.52) * delta + vec3(.015,.011,-.003) * variation * nearby);
    }

    // Height supplies the overhead light even on a tree standing alone.
    float low = (1. - crown) * day;
    light *= mix(vec3(1.), vec3(.81,1.,1.24), low);
    color += vec3(.0015,.007,.0145) * low;
    float trunk = (1. - smoothstep(.04, .18, vCanopyHeight)) * day;
    color = mix(color, vec3(.91,.855,.79) * dot(color, luma), .80 * trunk);
    // A [0, .09] shift can only affect the transition between .34 and
    // .92 of the tree height. Cached and Low use the mean shift.
    float offset = .045;
    if (uCosmeticDetail == DETAIL_FULL && vCanopyHeight > .34 && vCanopyHeight < .92)
        offset = .09 * worldNoise(vWorldPosition.xz * .7);
    float sunny = smoothstep(.43, .92, vCanopyHeight + offset);
    vec3 warmth = max(vec3(0.), vec3(.0475,.055,.006) - color * vec3(.24,.26,.055));
    vec3 fill = mix(vec3(-.0008,-.0009,-.002), vec3(.001,.002,.008), nearby);
    color += day * (warmth * sunny + fill * (1. - trunk));
}
#endif

#ifdef RAIN_PUDDLES
uniform sampler2D uShelterMap;
uniform vec4 uShelter;
uniform float uRainTime;

float ripple(vec2 p, float footprint) {
    // Randomize each impact within a cell, leaving room for the expanding
    // crest to dissipate before the boundary. Fade subpixel rings away.
    vec2 cell = floor(p);
    float cycle = uRainTime * 1.6 + cellHash(cell);
    vec2 seed = cell + floor(cycle) * vec2(7.0, 13.0);
    vec2 center = 0.29 + 0.42 * vec2(cellHash(seed), cellHash(seed + vec2(2, 5)));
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
    float pools = 0.62 * worldNoise(axis * vec2(0.65, 0.88))
                + 0.27 * worldNoise(p * 2.1) + 0.11 * worldNoise(axis * 6.2);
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
float panelSeam(float bayWidth, float fromCenter, float height, float pixel) {
    float joint = min(.5 * bayWidth - fromCenter, abs(mod(height + 1.5, 3.0) - 1.5));
    float seam = clamp((.021 + pixel - joint) / (.015 + pixel), 0.0, 1.0);
    return .48 * seam / (1.0 + 26.0 * pixel);
}

float metalRib(float x, float footprint) {
    float t = fract(x / .19);
    float rib = max(0.0, 1.0 - 11.0 * abs(t - .13)) - max(0.0, 1.0 - 11.0 * abs(t - .39));
    float resolved = 1.0 - smoothstep(.009, .050, footprint);
    return resolved * (.30 * rib - .09 * (1.0 - smoothstep(.1, .2, abs(t - .26))));
}

// vUV holds the facade bay coordinate and metres below the local roofline.
// Apply contact weathering after material page lookup. The generated wall
// floor can extend below sloping ground, so measure from the terrain just
// outside the wall. A distant page may have been filled without this field.
#ifndef WORLD_BAKE
void foundationDetail(inout vec3 color, vec3 outward, float distanceFromEye) {
    float x = dot(vWorldPosition.xz, vec2(outward.z, -outward.x));
    float footprint = max(fwidth(x), fwidth(vWorldPosition.y));
    // Same building wear curve as the footprint in ground_field.frag.
    float grime = smoothstep(.20,.80,vColor.a);
    if (grime == 0. || uGroundCenter.w == 0. || distanceFromEye >= 22. || abs(outward.y) > .5 ||
        vWorldPosition.y - uWallFloor >= 3.) return;
    vec2 uv = (vWorldPosition.xz + .19*outward.xz - uGroundCenter.xz)*uGroundCenter.w + .5;
    vec4 ground = textureLod(uGroundField, uv, 0.);
    float h = vWorldPosition.y - uGroundCenter.y - (ground.r-.5)/uGroundCenter.w;
    if (h >= 1.38 || h < -.6) return;
    float damp = .27 - .14*outward.z + .12*vColor.a - .46*ground.b;
    vec2 pattern = vec2(x*.125, .5*(h-.2*damp)+.25);
    vec4 layer = textureLod(uFoundation, pattern, log2(max(1., footprint*220.)));
    vec3 weathered = color*layer.a + .25*layer.rgb;
    weathered *= .51 + .49*smoothstep(-.025,.105,h);
    color = mix(color,weathered,grime*(1.-smoothstep(14.,22.,distanceFromEye)));
}
#endif

vec3 wallColor(vec3 paint, vec3 outward, float distanceFromEye) {
    float height = vWorldPosition.y - uWallFloor;
#ifndef COSMETICS_OFF
    // Sample before divergent coverage tests so implicit mip gradients
    // remain valid at page edges, openings and the distance cutoff.
    vec4 fine = texture(uBaseTexture, vWallPattern.xy);
    vec4 broad;
    if (uCosmeticDetail > DETAIL_LOW) broad = texture(uBaseTexture, vWallPattern.zw);
    // Compare the screen derivative of a bay with metres along the wall.
    float x = dot(vWorldPosition.xz, vec2(outward.z, -outward.x));
    float footprint = fwidth(x);
    float bayWidth = footprint / max(fwidth(vUV.x), .00001);
    float vertical = fwidth(height);
    float fromCenter = abs(fract(vUV.x) - .5) * bayWidth;
#if defined(WORLD_WALLS) && !defined(WORLD_BAKE)
    vec4 page = vec4(0.0);
    if (vWallLayer >= 0.0 && all(lessThan(abs(vPageUV - .5), vec2(.499))))
        page = textureLod(uMaterialPages, vec3(vPageUV, vWallLayer), 0.0);
    // Cache the weathering but filter thin joints and ribs at camera scale.
    if (page.a > .9999) {
        vec3 cached = page.rgb * page.rgb;
        float facing = smoothstep(.42, .445, height);
        if (uWallFinish == 2) cached *= 1.0 - facing * panelSeam(bayWidth, fromCenter, height, max(footprint, vertical));
        if (uWallFinish == 3) cached *= 1.0 + facing * metalRib(x, footprint);
        return cached;
    }
#endif
#endif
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

#ifdef COSMETICS_OFF
    return paint;
#else
    if (distanceFromEye >= 100.0 || abs(outward.y) > .5) return paint;
    float fade = 1.0 - smoothstep(48.0, 100.0, distanceFromEye);
    float wear = vColor.a;
    float grain = fine.r - .5;
    if (uCosmeticDetail == DETAIL_LOW) {
        float finish = .26*grain + (.13 + .34*wear)*(fine.g-.5);
        if (uWallFinish == 4) finish += facing * (fine.b-.5);
        return paint * (1. + fade*finish);
    }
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
        surface *= 1.0 - wear * (wet * (vec3(.39, .31, .48) + .28 * runs) + drip * (.09 + .24 * runs));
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
#ifdef WORLD_BAKE
        surface *= 1.0 - facing * .09 * runs;
#else
        // Precast concrete. Soften narrow joints to their pixel footprint.
        surface *= 1.0 - facing * (panelSeam(bayWidth, fromCenter, height, max(footprint, vertical)) + .09 * runs);
#endif
    } else if (uWallFinish == 3) {
#ifndef WORLD_BAKE
        // Folded sheet metal, with a bright and dark bevel on each rib.
        surface *= 1.0 + facing * metalRib(x, footprint);
#endif
    } else if (uWallFinish == 4) {
        surface *= 1.0 + facing * 1.18 * (fine.b - .5);
    }
    return mix(paint, surface, fade);
#endif
}
#endif

#if defined(GROUND_SURFACES) && !defined(COSMETICS_OFF)
#ifndef WORLD_BAKE
// Keep the exclusion separate from the soil colour. A clean building
// blocks grass just as a weathered one does, without a dark dirt border.
float grassCover(vec2 uv, vec4 vicinity, float strength, float distanceFromEye) {
    float verge = max(smoothstep(.01,.13,vicinity.r), smoothstep(.18,.65,vicinity.g));
    float soil = smoothstep(.02,.42,max(vicinity.b,vicinity.a));
    float blocked = smoothstep(.1,.9,textureLod(uGroundField, uv, 0.).g);
    float fade = 1. - smoothstep(3.,21.,distanceFromEye);
    return max(strength, .53*verge) * (1.-max(soil,blocked)) * fade;
}

// Layers 0 to 15 pair adjacent side views. Layer 16 looks straight down.
// Only blade relief is directional. Terrain colour and lighting stay live.
uniform sampler2DArray uGrassViews;
float grassSideView(vec3 delta, float mip) {
    float horizontal = dot(delta.xz, delta.xz);
    // Match the bake's projection at grazing angles.
    vec2 ray = delta.xz * inversesqrt(max(.000001, max(horizontal, delta.y*delta.y/(2.45*2.45))));
    vec2 uv = vWorldPosition.xz*.25 - ray*(.052*2.45*.25);
    // A continuous ratio within each quadrant avoids a per-pixel atan.
    float quadrant = 4.*ray.y / max(.00001, abs(ray.x) + abs(ray.y));
    float angle = ray.x >= 0. ? quadrant : 8.-quadrant;
    float layer = float(int(floor(angle)) & 15);
    vec2 pair = textureLod(uGrassViews, vec3(uv, layer), mip).rg;
    return mix(pair.r, pair.g, fract(angle));
}

void grassRelief(inout vec3 color, float cover, vec2 dx, vec2 dy, float distanceFromEye) {
    if (cover <= .005) return;
    // Use the short screen derivative to preserve blades at a low angle.
    // Both gradients precede the material page and mask branches.
    float footprint = min(dot(dx,dx),dot(dy,dy));
    // 128 texels per metre, biased half a mip sharper for the fine tips.
    float mip = .5*log2(max(1., footprint*(128.*.70)*(128.*.70)));
    // Use each fragment's viewing elevation so tilting the camera leaves
    // the same world point unchanged. Only the transition samples both.
    vec3 delta = vWorldPosition - uEye;
    float elevation = abs(delta.y) / max(distanceFromEye, .001);
    float overhead = smoothstep(sin(radians(40.)), sin(radians(70.)), elevation);
    float blades = 0.;
    if (overhead < 1.) blades = grassSideView(delta, mip);
    if (overhead > 0.) {
        float top = textureLod(uGrassViews, vec3(vWorldPosition.xz*.25, 16.), mip).r;
        blades = mix(blades, top, overhead);
    }
    // Both bakes share a mean so distant, filtered samples tend to neutral.
    float relief = blades - .359;
    // Keep broad olive and straw patches visible. Under the same sunlight
    // fresh blades have stronger warm tips and cooler roots than dry grass.
    float fresh = smoothstep(-.25,.25,(color.g-color.r)/max(.001,color.g));
    float amount = cover * (.64 + .32*fresh);
    vec3 blade = 1. + vec3(2.02,1.82,1.36)*max(-.19,relief);
    color *= mix(vec3(1.), blade*blade*vec3(.96,1.035,.95), amount);
}

// Keep the centimetre-scale stone relief out of the coarser material pages.
// Only the two broad blend weights move with the local ground field.
void edgeDetail(inout vec3 color, vec2 edges, vec4 fine, bool grass, float local, vec2 dx, vec2 dy) {
    bool shoulder = edges.r > 0. && edges.r < 1.;
    bool footing = grass && edges.g > .18 && edges.r < .25;
    if (!shoulder && !footing) return;
    vec4 tile = textureGrad(uGravel, vWorldPosition.xz*.25, dx*.132, dy*.132);
    float grain = fine.r - .5;
    float relief = tile.r - .5 + .08*grain;
    float stone = 1.-smoothstep(.42,.55,tile.b);
    float recess = 1.-smoothstep(.45,.75,tile.b);
    float tone = 1.02 + .76*relief + .54*grain;
    if (shoulder) {
        float proximity = edges.r;
        float crossEdge = proximity + relief;
        float patches = .4+.6*tile.g;
        float veil = smoothstep(.001,.16-.06*patches,proximity)
                   * (1.-smoothstep(.68+.19*patches,.854+.145*patches,proximity));
        float strip = smoothstep(.08,.38,crossEdge)*(1.-smoothstep(.68,.89,crossEdge));
        float shoulderMix = 1.-smoothstep(.49+.12*patches,.72+.118*patches,crossEdge);
        float root = 1.-smoothstep(.08,.27,crossEdge+.10*tile.g);
        vec3 soil = mix(vec3(.157,.088,.045),vec3(.29,.187,.099),patches);
        soil = mix(soil, vec3(.093,.113,.035), .87*root);
        vec3 rough = mix(soil,vec3(.087,.073,.06),.58*strip)*tone;
        rough *= 1.-.36*smoothstep(.615,.68,crossEdge);
        rough += .052*smoothstep(.684,.718,crossEdge);
        vec3 finish = mix(color,rough,shoulderMix*(.64+.35*smoothstep(.04,.31,proximity)));
        finish *= 1.-.62*recess*strip;
        finish = mix(finish,vec3(.566,.521,.459)*tile.a,.83*stone*strip);
        color = mix(color,finish,local*veil*(.88+.12*patches));
    }
    if (footing) {
        float border = smoothstep(.36,.95,edges.g+1.12*relief);
        vec3 soil = mix(vec3(.067,.041,.018),vec3(.117,.127,.039),smoothstep(.43,.88,tile.g+relief));
        soil = mix(soil*tone,vec3(.51*tile.a),.27*stone);
        color = mix(color,soil,border*.8*local);
    }
}
#endif

// Keep grain and the small-scale slopes at the camera's pixel footprint.
// The baked layer already contains the broader variation in the ground.
void groundGrain(inout vec3 color, inout vec3 normal, vec4 fine, bool grass, float strength, float variation, float blades) {
    float grain = grass ? .93 - .74*blades : .91;
    color *= 1.0 + strength * ((fine.r*2.0-1.0)*grain + variation);
    normal = normalize(normal + vec3(fine.g-.5, 0.0, fine.b-.5)*(.53*strength));
}

// Live or page-bake path for the broad ground colours. The same
// fine gravel and directional blades finish both live and cached pixels.
void groundMaterial(inout vec3 color, inout vec3 normal, vec4 fine, bool grass, float strength,
                    bool nearby, float local, vec2 mask, float blades) {
    vec2 p = vWorldPosition.xz;
    // Broad variation is band-limited at bake time. Roads can reuse the
    // sub-metre pattern already packed with their grit.
    float patchiness = grass ? textureLod(uGroundTexture, p/28.0, 2.0).a : fine.a;
    if (grass) {
        // Keep dry patches at landscape scale even on Low. The 1.4 m
        // brush tile repeats too often to supply the meadow colour.
        if (uCosmeticDetail == DETAIL_LOW) patchiness = mix(.5, patchiness, .68);
        else {
            float flecks = textureLod(uGroundTexture, mat2(.88,-.48,.48,.88)*p/5.5, 2.0).a;
            patchiness = .34*patchiness + .66*flecks;
        }
        float dry = smoothstep(.46, .71, patchiness + .30*(fine.r-.5));
        float value = dot(color,vec3(.21,.72,.07));
        vec3 meadow = mix(vec3(.73,1.03,.65),vec3(1.34,1.10,.46),dry);
        color = mix(color,meadow*(.54*value + .078 + .035*dry),.88*strength);
    } else if (uGroundSurface == 2) {
        color *= mix(vec3(1.0), vec3(.70,.79,.90), strength);
    }
#ifdef WORLD_BAKE
    color *= 1.0 + strength * .21 * (patchiness - .5);
#else
    groundGrain(color, normal, fine, grass, strength, .21*(patchiness-.5), blades);
#endif
    if (nearby) {
        if (grass) {
            float soil = local * smoothstep(.04,.94,mask.y + .18*(fine.r-.5)*mask.y);
            vec3 earth = vec3(.66,.44,.28)*color.g;
            // Formerly bare brown satellite pixels get the same local
            // soil grain as grass beneath dense vegetation.
            earth *= 1. + (1.-strength)*(fine.r-.5)*1.6;
            color = mix(color, earth, .8*soil);
        }
        // Filtered union coverage finds the outer shoulder, including where
        // strips overlap at intersections. Break it up with grain and dust.
        float edge = grass ? mask.x : 1.0-mask.x;
        float dust = local * smoothstep(.012,.34,edge) * clamp(1.65*fine.a + fine.r - .55,0.0,1.0);
        color = mix(color, vec3(.268,.179,.104) * (.52+fine.r), .75*dust);
    }
}

void groundDetail(inout vec3 color, inout vec3 normal, float distanceFromEye, vec2 dx, vec2 dy) {
    vec2 p = vWorldPosition.xz;
    vec2 worldDx = dx, worldDy = dy;
#ifdef OPAQUE_TERRAIN
    const bool grass = true;
    vec2 uvFine = p/1.4;
#ifdef DEFER_GRASS_SAMPLE
    // Differentiate the original scaled UV before any lanes leave the quad.
    dx = dFdx(uvFine);
    dy = dFdy(uvFine);
#endif
#else
    bool grass = uGroundSurface == 1;
    float scale = grass ? 1.4 : (uGroundSurface == 2 ? 4.7 : 2.15);
    vec2 uvFine = p/scale;
    dx /= scale;
    dy /= scale;
#endif
    // Use identical hardware mip selection in both grass shaders before lanes
    // diverge. The surface resolve needs gradients from before its discard.
#if defined(SURFACE_RESOLVE) || defined(DEFER_GRASS_SAMPLE)
    const bool sampleEarly = false;
#else
    bool sampleEarly = grass;
#endif
    vec4 fine = vec4(0.);
    if (sampleEarly) fine = texture(uGroundTexture, uvFine);
    if (distanceFromEye >= 65.0) return;
    float strength = 1.0 - smoothstep(25.0, 65.0, distanceFromEye);
    if (grass) {
        float green = (color.g - max(color.r,color.b)) / max(color.g,.0001);
        // Faded dry grass in the aerial imagery can be ochre. Preserve
        // neutral, red and blue surfaces as well as sparse green coverage.
        float straw = smoothstep(.03,.24,-green) * smoothstep(.14,.41,(color.g-color.b)/max(.001,color.g))
                    * smoothstep(-.85,-.37,green);
        strength *= max(smoothstep(.02,.22,green),straw);
    }
    vec4 vicinity = vec4(0.);
    float blades = 0.;
    bool nearby = uCosmeticDetail > DETAIL_LOW && distanceFromEye < 24.;
    if (nearby) {
        vec2 uv = (p - uGroundCenter.xz)*uGroundCenter.w + .5;
        vicinity = textureLod(uGroundEdges, uv, 0.);
#ifndef WORLD_BAKE
        if (grass) blades = grassCover(uv, vicinity, strength, distanceFromEye);
#endif
    }
    vec2 mask = vicinity.ba;
    float local = 1. - smoothstep(16.,24.,distanceFromEye);
    bool cached = false;
#if defined(WORLD_GROUND) && !defined(WORLD_BAKE)
    if (!uUnlit && uAlphaMode == 0 && float(uGroundSurface) <= uGroundPage.w && distanceFromEye > 1.5 &&
        all(lessThan(abs(vPageUV - .5), vec2(.499)))) {
        // Layers 0..3 hold walls. Grass and asphalt have surface IDs 1 and 2.
        vec4 page = textureLod(uMaterialPages, vec3(vPageUV, float(3 + uGroundSurface)), 0.0);
        // Reject empty texels and roads on a different level at this XZ.
        cached = page.a > .001 && abs(16.0 * (page.a - .5) - (vWorldPosition.y - uGroundPage.y)) < .08;
        if (cached) color = page.rgb * page.rgb;
    }
#endif
    // The town draws terrain before its fitted overlays. Skip the
    // expensive detail lookups beneath continuous road coverage.
    if (!cached && grass && (mask.x == 1.0 || (strength == 0.0 && vicinity == vec4(0.)))) return;
    if (!sampleEarly) fine = textureGrad(uGroundTexture, uvFine, dx, dy);
    if (cached) groundGrain(color, normal, fine, grass, strength, 0.0, blades);
    else groundMaterial(color, normal, fine, grass, strength, nearby, local, mask, blades);
#ifndef WORLD_BAKE
    if (nearby) {
        edgeDetail(color, vicinity.rg, fine, grass, local, worldDx, worldDy);
        grassRelief(color, blades, worldDx, worldDy, distanceFromEye);
    }
#endif
}
#endif

#if defined(GROUND_SURFACES) && !defined(WORLD_BAKE)
// Take over as the close detail fades. This depends on the viewer and
// time of day, so it belongs after the cached material lookup.
void distantGround(inout vec3 color, float distanceFromEye, bool grass) {
    if (!uAerialPerspective || distanceFromEye <= 25.) return;
    float fade = smoothstep(25., 65., distanceFromEye) * (1. - uNightBlend);
    if (grass) {
        float value = dot(color, vec3(.2126,.7152,.0722));
        float meadow = smoothstep(-.4, .05, (color.g - color.r) / max(.001, color.g));
        vec3 green = vec3(.80,1.10,.65) * (.54 * value + .089);
        vec3 dust = vec3(1.12,1.,.85) * (.72 * value + .03);
        color = mix(color, mix(dust, green, meadow), .82 * fade);
    } else {
        color *= mix(vec3(1.), vec3(.75,.83,.915), fade);
    }
}
#endif

#ifdef WATER_SURFACE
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

#ifdef VEHICLE_BODY
float lensMask(vec2 p, vec4 lens) {
    vec2 d = (p - lens.xy) / lens.zw;
    return 1.0 - smoothstep(.32, 1.25, dot(d*d, d*d));
}

// Sample the cached lattice at the same smooth coordinates as stainNoise.
// Explicit LoD keeps the lookup defined inside divergent panel branches.
float panelNoise(vec2 p) {
    vec2 cell = floor(p) + smoothstep(vec2(0), vec2(1), fract(p));
    return textureLod(uVehicleNoise, .5 + (cell + .5) / vec2(textureSize(uVehicleNoise, 0)), 0.0).r;
}

// Bind the scuffs and radial cracks to the original panel, even when it buckles.
vec3 damagedPaint(vec3 albedo, vec3 p, float damage, float distanceFromEye) {
    float fade = 1.0 - smoothstep(13.0, 27.0, distanceFromEye);
    vec3 base = albedo * (1.0 - .095 * damage);
    // Below .48 neither bare metal nor folds contribute.
    if (damage <= .48 || fade <= 0.0) return base;
    vec2 uv = vec2(p.x + .87*p.z, p.y + .31*p.z - .09*p.x);
    float chips = panelNoise(uv * vec2(17.0,35.0));
    float scratches = panelNoise(uv * vec2(5.0,192.0));
    float edge = .38*chips + .62*scratches + .049*damage;
    float exposed = smoothstep(.788,.88,edge);
    vec3 metal = mix(vec3(.042,.041,.039), vec3(.32,.33,.32), smoothstep(.866,.99,edge));
    // Buckled paint reflects alternating bright and dark facets.
    float fold = sin(p.z*36.0 + p.x*15.0 + p.y*14.0 + chips*1.6);
    float crush = smoothstep(1.1,2.95,damage);
    base *= 1.0 + fade * crush * (.31*fold - .14);
    return mix(base, metal, exposed * fade * smoothstep(.48,1.4,damage));
}

float glassFracture(vec2 p) {
    if (dot(p,p) >= .48*.48) return 0.0;
    float r = length(p);
    float angle = atan(p.y,p.x + .00001);
    float jitter = panelNoise(32.0*p) - .5;
    float spokes = abs(sin(7.0*angle + sin(4.0*angle) + jitter*.64)) * r;
    float rings = abs(fract(15.0*r + .21*sin(7.0*angle) + .56*jitter) - .5);
    float crack = max(1.0-smoothstep(.001,.009,spokes), (1.0-smoothstep(.012,.054,rings))*.68);
    return max(1.0-smoothstep(.008,.048,r), crack * (1.0-smoothstep(.10,.48,r)));
}

// Work on the undeformed shell in metres. A door keeps its splash marks
// when opened, and impact damage is drawn over the older finish.
vec3 weatheredPaint(vec3 coat, vec3 p, vec3 normal, vec3 reflection, int wear, float distanceFromEye) {
    if (uCosmeticDetail == DETAIL_OFF) return coat;
    float age = float(wear & 7) / 7.0;
    float top = smoothstep(.3, .92, normal.y);
    float value = dot(coat, vec3(.213,.715,.072));
    coat = mix(coat, vec3(value) + vec3(.084,.079,.062), age * (.08 + .23*top));
    if (distanceFromEye >= 40.0) return coat;

    float detail = 1.0 - smoothstep(18.0,40.0,distanceFromEye);
    float seed = float(wear >> 3);
    // Both sides use one elevation. Turn the ends around the bumpers so
    // spots don't stretch into straight lines across the front and rear.
    float turn = smoothstep(.73,.98,abs(p.z)/uVehicleDamageFit.y);
    float z = p.z + sign(p.z)*turn*max(0.0,uVehicleDamageFit.x-abs(p.x));
    vec2 st = vec2(z,p.y)*uVehicleFinishUV.xy + uVehicleFinishUV.zw;
    // Small registration changes vary the flakes without moving the arches.
    st.x += (.0014*(seed-4.0))*clamp(1.6*p.x,-1.0,1.0);
    vec4 mask = textureLod(uVehicleFinishMap,st,max(0.0,.13*(distanceFromEye-5.0)));
    float soil = mask.r*(.18+.82*age);
    if (uCosmeticDetail == DETAIL_LOW) {
        vec3 faded = mix(coat*(.72 + .56*mask.a), vec3(.187,.130,.081), soil);
        return mix(coat, faded, detail);
    }
    vec2 uv = vec2(p.z + .83*p.x, p.y + .31*p.x - .14*p.z) + vec2(seed, -seed);
    float wash = panelNoise(uv * vec2(3.2,6.0));
    vec3 surface = coat * (.72 + .56*mask.a + (.075 + .135*age)*(wash - .5));

    // Broad sky and sun strokes move across the sheet metal. They stay
    // in the material so shadowing and the day/night light still apply.
    float band = abs(reflection.y + .14*reflection.x - .12*reflection.z - .07);
    float sky = .38*smoothstep(-.12,.42,reflection.y) + .62*(1.0-smoothstep(.025,.20,band));
    float sun = smoothstep(.77,.98,dot(reflection,uSunDirection));
    surface += (vec3(.085,.116,.15)*sky + vec3(.15,.128,.09)*sun) *
               ((1.0-.65*age)*(1.0-uNightBlend));

    vec3 dust = vec3(.187,.130,.081)*(.53+.81*wash);
    surface = mix(surface,dust,soil);
    float close = 1.0-smoothstep(7.0,16.0,distanceFromEye);
    float rust = mask.g*smoothstep(.63,1.0,age)*smoothstep(.26,.64,wash);
    surface = mix(surface,vec3(.149,.047,.018),rust*close);
    surface = mix(surface,vec3(.42,.39,.33),mask.b*age*close*(.12+.45*wash));
    return mix(coat,surface,detail);
}

// Narrow cool highlights on unpainted metal, a dusty edge on the
// darkest bumper trim. Leave insignia, plates and coloured lenses clear.
void vehicleTrim(inout vec3 albedo, float paint, vec3 p, vec3 reflection, float distanceFromEye) {
    float value = dot(albedo, vec3(.213,.715,.072));
    float neutral = 1.0-smoothstep(.024,.088,max(abs(albedo.r-albedo.g),abs(albedo.b-albedo.g)));
    float trim = (1.0-paint)*neutral*(1.0-smoothstep(13.0,24.0,distanceFromEye));
    float metal = smoothstep(.058,.18,value)*(1.0-smoothstep(.38,.60,value));
    float glint = 1.0-smoothstep(.025,.18,abs(reflection.y-.27));
    albedo += trim*metal*glint*vec3(.074,.10,.12);
    float bumper = smoothstep(.79,.96,abs(p.z)/uVehicleDamageFit.y);
    float dust = bumper*(1.0-smoothstep(-.29,-.09,p.y))*(1.0-smoothstep(.04,.10,value));
    albedo += trim*dust*vec3(.022,.014,.007);
}

void vehicleGlass(inout vec3 albedo, float paint, vec3 p, vec3 view, vec3 normal,
                  vec3 reflection, int panels, float distanceFromEye) {
    // The muted textures and separate glass materials share the Mk1's
    // blue-grey palette. Exclude neutral pillars, black trim and paint.
    float glass = smoothstep(.018, .080, albedo.b - albedo.r)
                * smoothstep(.003, .036, albedo.b - albedo.g)
                * (1.0 - smoothstep(.24, .36, albedo.b));
    if (uCosmeticDetail > DETAIL_LOW) {
        float grazing = 1.0 - abs(dot(view, normal));
        // A broken green horizon below a cooler sky, with the original
        // window texture still visible through both bands.
        float horizon = reflection.y + .095*reflection.x - .08*reflection.z;
        float foliage = panelNoise(reflection.xz*15.0);
        float edge = horizon - .14*foliage;
        float sky = smoothstep(-.035,.10,edge);
        float trees = smoothstep(-.19,-.035,horizon)*(1.0-sky);
        vec3 tint = albedo*.30 + mix(vec3(.017,.036,.060),vec3(.103,.163,.226),sky);
        tint = mix(tint, vec3(.028,.075,.062)+.035*foliage, .69*trees);
        tint += vec3(.093,.125,.152) * (grazing*grazing + .62*(1.0-smoothstep(.02,.11,abs(horizon-.28))));
        albedo = mix(albedo, tint, (1.0 - paint) * glass * (1.0 - smoothstep(22.0, 42.0, distanceFromEye)));
    }
    if (panels != 0 && distanceFromEye < 25.0 && glass > .05) {
        bool windscreen = abs(p.x) < .75 * uVehicleDamageFit.x;
        int row = windscreen ? (p.z < 0.0 ? 0 : 3) : (p.z < 0.0 ? 1 : 2);
        int pair = panels >> (4*row);
        int left = pair & 3, right = (pair >> 2) & 3;
        float side = p.x < 0.0 ? -1.0 : 1.0;
        // A single star can cross the centre of one continuous windshield.
        if (windscreen && (left < 2 || right < 2)) side = left > right ? -1.0 : 1.0;
        int level = side < 0.0 ? left : right;
        if (level >= 2) {
            vec2 uv = vec2(windscreen ? p.x - side*.35*uVehicleDamageFit.x :
                          p.z - sign(p.z)*.22*uVehicleDamageFit.y,
                          p.y - mix(uVehicleWindows.x,uVehicleWindows.y,.41));
            float cracks = glassFracture(uv * (level == 3 ? 1.0 : 1.85));
            float soot = (level == 3 ? .62 : .19) * (1.0-smoothstep(.04,.54,length(uv)));
            vec3 shattered = mix(albedo * (1.0-soot), vec3(.55,.65,.68), cracks);
            albedo = mix(albedo, shattered, glass*(1.0-smoothstep(14.0,25.0,distanceFromEye)));
        }
    }
}

vec2 vehicleLamps(inout vec3 albedo, vec3 p, vec3 normal, int flags, int panels, float distanceFromEye) {
    // The light sources sit ahead of the bumper. Match the active lamp in
    // world space, but keep the lens on the original shell like the rear lights.
    vec2 point = vec2(abs(p.x-uRearPanel.x), p.y);
    if (p.z < -.72*uVehicleDamageFit.y) {
        vec2 q = (point-uHeadlightLens.xy)/uHeadlightLens.zw;
        float lens = 1.0-smoothstep(.28,1.12,dot(q,q));
        if (lens == 0.0) return vec2(0);
        float polish = lens*(1.0-smoothstep(15.0,32.0,distanceFromEye))*(1.0-smoothstep(.5,2.0,vPanelDamage));
        albedo = mix(albedo,vec3(.46,.51,.53),polish*(.29+.32*smoothstep(-.6,.6,q.y)));
        for (int i = 0; i < 2*uHeadlightVehicleCount; ++i) {
            vec4 lamp = uHeadlightLenses[i];
            if (lamp.w == 0.0) continue;
            vec3 offset = vWorldPosition - lamp.xyz;
            vec3 direction = uHeadlightBeams[3 * (i / 2) + 1].xyz;
            vec3 delta = offset - direction * clamp(dot(offset, direction), -.55, 0.0);
            if (dot(delta,delta) < .36*.36 && dot(normal,direction) > .12) return vec2(0,lens);
        }
    }
    if (p.z <= uRearPanel.y || (flags & 3) == 0) return vec2(0);
    if (((panels >> (p.x < uRearPanel.x ? 12 : 14)) & 3) == 3) return vec2(0);
    vec2 lights = vec2(flags & 1, (flags >> 1) & 1);
    vec2 signal = lights * vec2(lensMask(point, uBrakeLens), lensMask(point, uReverseLens));
    signal.x *= 1.0 - signal.y;
    return signal;
}

vec2 vehicleFinish(inout vec3 albedo, float paint, vec3 normal, float distanceFromEye) {
    vec3 p = vChassisPosition;
    int flags = int(vVehicleFinish.w);
    int panels = (flags >> 2) & 65535;
    int wear = flags >> 18;
    vec3 view = (vWorldPosition - uEye) / max(distanceFromEye, .001);
    vec3 reflection = reflect(view, normal);
    // Opaque body alpha holds coverage. Keep the original panel shading
    // and a small black floor so very dark photos retain their detail.
    if (wear == 0) paint = 0.0;
    if (paint > 0.0) {
        float value = dot(albedo, vec3(.2126,.7152,.0722));
        vec3 coat = vVehicleFinish.x > 0.0 ? vVehicleFinish.rgb * (value + .018) : albedo;
        albedo = mix(albedo, weatheredPaint(coat,p,normal,reflection,wear,distanceFromEye), paint);
    }
    if (uCosmeticDetail > DETAIL_LOW && paint < 1.0 && uAlphaMode == 0 && p.y < uVehicleWindows.x && distanceFromEye < 24.0)
        vehicleTrim(albedo, paint, p, reflection, distanceFromEye);
    if (vPanelDamage > .01 && p.y < uVehicleWindows.x) {
        albedo = damagedPaint(albedo, p, vPanelDamage, distanceFromEye);
        if (vPanelDamage > 2.0 && abs(p.z) > .87*uVehicleDamageFit.y) {
            // Darken the smashed lens even by day. Exclude painted panels.
            float outer = smoothstep(.40,.64,abs(p.x)/uVehicleDamageFit.x);
            albedo *= 1.0 - outer * (1.0-paint) * .78 * smoothstep(2.0,2.9,vPanelDamage);
        }
    }
    if ((uCosmeticDetail > DETAIL_LOW || panels != 0) && p.y > uVehicleWindows.x && p.y < uVehicleWindows.y &&
        p.z > uVehicleWindows.z && p.z < uVehicleWindows.w && distanceFromEye < 42.0) {
        vehicleGlass(albedo, paint, p, view, normal, reflection, panels, distanceFromEye);
    }
    return vehicleLamps(albedo, p, normal, flags, panels, distanceFromEye);
}
#endif

void main() {
#ifdef TERRAIN_UPSAMPLE
    // The full-size camera depth test owns exact silhouettes. Normalise
    // bilinear samples that straddle the transparent edge of the terrain.
    vec4 sampleColor = texture(uTerrainColor, gl_FragCoord.xy * uScreenTexel);
    if (sampleColor.a > 0.) {
        fragColor = vec4(sampleColor.rgb / sampleColor.a, 1.);
        return;
    }
    // A subpixel ridge can miss every half-size sample.
    vec3 base = uBaseColor.rgb * vColor.rgb;
    if (uHasTexture) base *= textureLod(uBaseTexture, vUV, 0.).rgb;
    fragColor = vec4(sqrt(clamp(base, 0., 1.)), 1.);
    return;
#endif
#ifdef SURFACE_RESOLVE
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uSurfaceDepth, pixel, 0).r;
    bool empty = depth == uDepthParams.z;
    vec3 ray = uViewRay * vec3(uv*2.0-1.0, 1.0);
    vWorldPosition = uEye + ray * (empty ? 0.0 : uDepthParams.y / (depth + uDepthParams.x));
    // Adjacent pixels can belong to different materials. Take derivatives
    // before discarding the background or branching on the surface type.
    vec2 dx = dFdx(vWorldPosition.xz), dy = dFdy(vWorldPosition.xz);
    if (empty) discard;
    uvec2 data = texelFetch(uSurface, pixel, 0).rg;
    vec3 root = vec3(data.x & 1023u, (data.x >> 10u) & 1023u, (data.x >> 20u) & 1023u) / 511.5;
    vec4 color = vec4(root*root, 1.0);
    if ((data.x & 0x80000000u) != 0u) {
        fragColor = color;
        return;
    }
    uUnlit = (data.x & 0x40000000u) != 0u;
    bool actor = (data.y & 0x80000000u) != 0u;
    vec2 lamps = actor ? vec2(0) : vec2((data.y >> 20u) & 31u, (data.y >> 25u) & 31u) / 31.0;
    bool grass = (data.y & 0x40000000u) != 0u;
    vActorSaturation = actor ? float((data.y >> 20u) & 1023u)/255.0 : 1.0;
    vec2 oct = vec2(data.y & 1023u, (data.y >> 10u) & 1023u)/511.5 - 1.0;
    vNormal = vec3(oct, 1.0 - abs(oct.x) - abs(oct.y));
    vNormal.xy -= mix(vec2(-1), vec2(1), greaterThanEqual(oct, vec2(0))) * max(-vNormal.z, 0.0);
#elif defined(VISIBILITY_RESOLVE)
    uint id = texelFetch(uVisibility, ivec2(gl_FragCoord.xy), 0).r;
    if (id == 0u) discard;
    int i = 9 * (int(id & 0x1fffffffu) - 1);
    vec4 a = texelFetch(uRecords, i);
    vec3 ab = texelFetch(uRecords, i+3).xyz - a.xyz;
    vec3 ac = texelFetch(uRecords, i+6).xyz - a.xyz;
    // Intersect this pixel's view ray with the original animated triangle.
    // Camera-relative coordinates also work for near-plane clipped triangles.
    vec3 ray = uViewRay * vec3(uv * 2.0 - 1.0, 1.0);
    vec3 h = cross(ray, ac), q = cross(-a.xyz, ab);
    float det = dot(ab, h);
    vec2 bc = abs(det) < 1e-20 ? vec2(0.0) : vec2(dot(-a.xyz, h), dot(ray, q)) / det;
    vec3 w = clamp(vec3(1.0-bc.x-bc.y, bc), 0.0, 1.0);
    w /= w.x + w.y + w.z;
    vWorldPosition = uEye + (a.xyz + w.y * ab + w.z * ac);
    vActorSaturation = a.w;
    vec4 n = w.x * texelFetch(uRecords, i+1) + w.y * texelFetch(uRecords, i+4)
           + w.z * texelFetch(uRecords, i+7);
    vNormal = n.xyz;
    if ((id & 0x80000000u) != 0u) vNormal = -vNormal;
    uUnlit = (id & 0x40000000u) != 0u;
    vec4 color = w.x * texelFetch(uRecords, i+2) + w.y * texelFetch(uRecords, i+5)
               + w.z * texelFetch(uRecords, i+8);
    if ((id & 0x20000000u) != 0u)
        color.rgb *= textureLod(uBaseTexture, vec2(n.w, color.w), 0.0).rgb;
#else
#if defined(ACTOR_EYESIGHT) && !defined(OPAQUE_CROWD) && !defined(SURFACE_WRITE)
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
#if !defined(OPAQUE_TERRAIN) && !defined(OPAQUE_CROWD) && !defined(SURFACE_WRITE) && !defined(CROP_OPAQUE) && !defined(SOLID_VEHICLE) && !defined(TREE_CAMERA_DEPTH)
    if (uForestVisibility.z > 0.0) {
        vec2 offset = vWorldPosition.xz - uForestVisibility.xy;
        if (dot(offset, offset) > uForestVisibility.z * uForestVisibility.z) discard;
    }
#endif
#if defined(VEHICLE_BODY) && !defined(SOLID_VEHICLE)
    if (uVehiclePass.x > 0.0 && !vehiclePanelVisible()) discard;
    // Close body only. Let the steered tire show through the flat panels
    // painted behind it, using the same opening on both sides.
    if (uWheelWell.w > 0.0) {
        vec2 d = vChassisPosition.yz - uWheelWell.yz;
        if (dot(d,d) < uWheelWell.w && abs(vChassisPosition.x) > uWheelWell.x) discard;
    }
#endif
#ifdef PACKED_BUILDINGS
    // Packed opaque triangles use vertex alpha for sidedness in both color
    // and shadow passes. Ordinary materials retain hardware face culling.
    if (uAlphaMode == 3 && !gl_FrontFacing && vColor.a < 0.5) discard;
#endif
    vec4 color = uBaseColor * vColor;
#ifdef SPRAY_PAINT
    if (vBrush.x < 0.) {
        // Bullet crater. A dark core, chipped rim and dust share the surface lighting.
        float radius = length(vUV);
        float pixel = length(fwidth(vUV));
        vec2 seed = vec2(vBrush.y, .37 * vBrush.y);
        float roughness = worldNoise(vUV * 6. + seed) - .5;
        float grain = cellHash(floor(vUV * 29.) + seed) - .5;
        grain *= 1. - smoothstep(.045, .17, pixel);
        float r = radius * (1. + (.43 * roughness + .20 * grain) * (1. - smoothstep(.1, .4, pixel)));
        float aa = clamp(.36 * pixel, .012, .12);
        float core = 1. - smoothstep(.225 - aa, .225 + aa, r);
        float rim = 1. - smoothstep(.37 - aa, .42 + aa, r);
        float edge = .35 + .26 * grain + .22 * roughness - .20 * vUV.y / max(.1, radius);
        vec3 chip = edge * vec3(1., .92, .78);
        color.rgb = mix(mix(vec3(.028, .021, .016), chip, rim), vec3(.005, .004, .003), core);
        float soot = (1. - smoothstep(.23, .86, r)) * (.71 + .42 * grain);
        color.a = mix(soot, 1., rim) * (1. - smoothstep(.85, 1., radius));
    } else {
        // A soft capsule footprint with stationary, stroke-local droplets. Blend
        // subpixel grain toward the expected coverage so distant paint stays still.
        vec2 local = vec2(vUV.x - clamp(vUV.x, 0., vBrush.x), vUV.y);
        float radius = length(local);
        float grainScale = 1. - smoothstep(.015, .07, length(fwidth(vUV)));
        if (radius >= 1.) discard;
        vec2 cell = floor(vUV * 46.);
        uint grain = uint(int(cell.x)) * 48271u + uint(int(cell.y)) * 69621u + uint(vBrush.y) * 16777619u;
        grain = (grain ^ (grain >> 13u)) * 2246822519u;
        float noise = float(grain >> 16u) / 65536.;
        float coverage = 1. - smoothstep(.28, 1., radius);
        float droplets = step(noise, coverage);
        color.a *= mix(coverage, droplets, grainScale * .84);
    }
#endif
    if (uHasTexture && uWallFinish == 0 && (!uShadowPass || uAlphaMode == 1)) color *= texture(uBaseTexture, vUV);
#ifdef CANOPY_COLOR
    // Issue the two independent reads together before the alpha discard.
    // Only the original mip controls visibility, including in shadow passes.
    vec3 coarse = vec3(0.);
    if (uHasTexture && !uShadowPass && uAerialPerspective && uTreeCanopyShading &&
        uNightBlend < 1. && uCosmeticDetail > DETAIL_LOW)
        coarse = texture(uBaseTexture, vUV, 2.4).rgb;
#endif
#if ZOMBIE_WOUNDS
    if (cavityInterior) color = vec4(.184, .005, .016, 1.0);
#endif
#ifdef CROP_OPAQUE
    // Opaque daylight batches can use early depth tests. Fill small
    // holes in the middle of a row with shaded leaves.
#ifndef CROP_COLUMN
    vec4 leaves = texture(uBaseTexture,vec2(vUV.x+.43,.42+.23*vUV.y));
    vec3 fill = mix(vec3(.019,.024,.006),.58*leaves.rgb*vColor.rgb*uBaseColor.rgb,leaves.a);
    color.rgb = mix(fill,color.rgb,abs(color.a));
#endif
    color.a = 1.;
#elif defined(CROP_SURFACE)
    // Negative alpha marks closed walls. Leave a cutout fringe above
    // their roof, and fill gaps below it with leaves in deep shadow.
    if (vColor.a > 0. || vUV.y < .15) {
        if (abs(color.a) < uAlphaCutoff) discard;
    } else {
        color.rgb = mix(vec3(.019,.024,.006),color.rgb,abs(color.a));
    }
    color.a = 1.;
#elif !defined(SOLID_VEHICLE)
    if (uAlphaMode == 1 && color.a < alphaMaskCutoff()) discard;
#endif
#endif
    if (uShadowPass) {
        fragColor = vec4(0.0);
        return;
    }
    float distanceFromEye = length(vWorldPosition - uEye);
#ifdef CROP_COLUMN
    if (uWheatRows>0.) {
        // At grazing angles the ears overlap and hide the gaps between
        // rows. Looking down reveals the original mottled overhead tile.
        float elevation = abs(vWorldPosition.y-uEye.y)/max(distanceFromEye,.001);
        float overlap = 1.-smoothstep(.085,WHEAT_OVERHEAD,elevation);
        // A larger repeat preserves clusters after individual stems merge.
        // Centre their contrast on the painted tile's mean linear red.
        float ears = (texture(uBaseTexture,vUV*.25,-.45).r-.29)*vColor.r;
        float tufts = clamp(ears*1.6,-.28,.4);
        // Match the planted row phase and suppress subpixel stripes.
        float row = vUV.x*uWheatRows;
        float resolved = 1.-smoothstep(.20,.58,fwidth(row));
        float ridge = 1.-4.*abs(fract(row+.2*ears)-.5);
        vec3 straw = vec3(.79,.467,.15)*vColor.rgb;
        color.rgb = mix(color.rgb,straw,.81*overlap);
        color.rgb *= 1.+overlap*(tufts+.26*ridge*resolved);
    }
#endif
    vec3 normal = normalize(vNormal);
#ifdef WALL_FINISHES
    if (uWallFinish != 0) {
        color.rgb = wallColor(color.rgb, normal, distanceFromEye);
#ifndef WORLD_BAKE
        if (uCosmeticDetail > DETAIL_LOW) foundationDetail(color.rgb, normal, distanceFromEye);
        if (uAerialPerspective) {
            float warmth = (1. - uNightBlend) * (1. - smoothstep(25., 100., distanceFromEye));
            color.rgb *= mix(vec3(1.13,1.004,.90), vec3(1.265,1.059,.909), warmth);
        }
#endif
    }
#endif
#if !defined(VISIBILITY_RESOLVE) && !defined(SURFACE_RESOLVE) && !defined(WORLD_BAKE)
    if (!gl_FrontFacing) normal = -normal;
#endif
#ifdef VEHICLE_BODY
    vec2 lamps = vec2(0);
    if (uVehicleWindows.y > 0.0) lamps = vehicleFinish(color.rgb, uAlphaMode == 0 ? color.a : 0.0, normal, distanceFromEye);
#endif
#if !TOWN_GEOMETRY && !defined(TREE_CARDS) && !defined(OPAQUE_CROWD) && !defined(SOLID_VEHICLE)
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
        vec3 soaked = color.rgb * vec3(.265,.041,.073) + vec3(.091,.0018,.009);
        color.rgb = mix(color.rgb, soaked, coverage * (1.0-smoothstep(35.0,50.0,distanceFromEye)));
    }
#endif
    // Authored unlit material colours are independent of the sky. Canopy
    // cards have their own lighting model despite using the unlit flag.
#ifdef TREE_CARDS
    bool grade = uAerialPerspective;
#else
    bool grade = uAerialPerspective && !uUnlit;
#endif
#ifdef PROP_HIGHLIGHTS
    grade = grade || uPropHighlights;
#endif
#ifndef TREE_CARDS
    // Sparse metal masks (wire, pickets and railings) can dominate a
    // flashlight beam. Tint the metal before lighting, never its coverage.
    if (grade && uAlphaMode == 1 && uMinifiedAlphaCutoff > 0.)
        color.rgb *= mix(vec3(.47,.55,.65), vec3(.065,.086,.102), uNightBlend);
#endif
#ifdef SURFACE_WRITE
#ifdef GROUND_SURFACES
#ifndef COSMETICS_OFF
    // Delay grass detail until we know which pixels survived the opaque draws.
    if (uGroundSurface > 1 && uGroundSurface < 5)
        groundDetail(color.rgb, normal, distanceFromEye, dFdx(vWorldPosition.xz), dFdy(vWorldPosition.xz));
#endif
    if (uGroundSurface != 5) {
        if (uGroundSurface > 1 && uGroundSurface < 5) distantGround(color.rgb, distanceFromEye, false);
        storeSurface(color.rgb, normal, uGroundSurface == 1, false);
        return;
    }
#else
    storeSurface(color.rgb, normal, false, false);
#ifdef VEHICLE_BODY
    uvec2 glow = uvec2(round(lamps * 31.0));
    packedSurface.y |= (glow.x << 20u) | (glow.y << 25u);
#endif
    return;
#endif
#elif defined(SURFACE_RESOLVE)
#ifndef COSMETICS_OFF
    if (grass) groundDetail(color.rgb, normal, distanceFromEye, dx, dy);
#endif
    if (grass) distantGround(color.rgb, distanceFromEye, true);
#elif defined(GROUND_SURFACES)
    if (uGroundSurface > 0 && uGroundSurface < 5) {
#ifndef COSMETICS_OFF
        groundDetail(color.rgb, normal, distanceFromEye, dFdx(vWorldPosition.xz), dFdy(vWorldPosition.xz));
#endif
#ifndef WORLD_BAKE
        distantGround(color.rgb, distanceFromEye, uGroundSurface == 1);
#endif
    }
#endif
    float sunFacing = max(dot(normal, uSunDirection), 0.0);
    vec3 ambient = mix(uGroundAmbient, uSkyAmbient, normal.y * 0.5 + 0.5);
#ifdef WORLD_BAKE
    float coverage = 1.0;
    if (uWallFinish != 0) {
        if (vWallLayer < 0.0) discard;
    } else {
        coverage = .5 + (vWorldPosition.y - uGroundPage.y) / 16.0;
        if (coverage <= .01 || coverage >= .99) discard;
    }
    fragColor = vec4(sqrt(clamp(color.rgb, 0.0, 1.0)), coverage);
    return;
#endif
#if !TOWN_GEOMETRY && !defined(SOLID_VEHICLE)
    float crown = smoothstep(0.20, 0.95, vCanopyHeight);
    float canopyLight = mix(vCanopyLight.x, vCanopyLight.y, crown);
#else
    const float canopyLight = 1.0;
#endif
    // Cover attenuates only the diffuse sky and its bounce. Leave direct
    // sunlight to the shadow map and add all local lights afterwards.
#ifndef TREE_CARDS
    if (uCanopyUV.z > 0.) {
        vec2 uv = (vWorldPosition.xz - uCanopyUV.xy) * uCanopyUV.zw;
        vec2 canopy = textureLod(uCanopyMap, uv, 0.).rg;
        float top = uCanopyHeight.x + canopy.g * uCanopyHeight.y;
        float shade = canopy.r * smoothstep(0., 4., top - vWorldPosition.y);
        ambient -= shade * mix(uCanopyGround, uCanopySky, normal.y * .5 + .5);
    }
#endif
    float sunVisibility = uUnlit ? 1.0 : sunlightVisibility(sunFacing, distanceFromEye);
    vec3 light = uUnlit ? uUnlitLight * mix(canopyLight, 1.0, uNightBlend)
                        : ambient + uSunColor * sunFacing * sunVisibility;
#ifdef CANOPY_COLOR
#ifndef DAYLIGHT_TREES
    // Existing lower/crown light spans [0.30, 1]. Keep exposed tops bright.
    light -= uMoonFoliage * ((1. - canopyLight) * (.88 / .70));
#endif
    lightCanopy(color.rgb, light, crown, distanceFromEye, coarse);
#endif
#ifdef CLEAR_DAY_TREE_DETAIL
    light += beamLighting(normal, distanceFromEye);
#else
    if (distanceFromEye < max(max(uBeamRanges.x, uBeamRanges.z), uMuzzleFlashRange.y)) {
        light += beamLighting(normal, distanceFromEye);
        light += pointLight(normal, uMuzzleFlashPosition, uMuzzleFlashColor, uMuzzleFlashRange.x);
    }
#endif
#ifndef TOWN_DAYLIGHT
    for (int i = 0; i < uExplosionCount; ++i)
        light += pointLight(normal, uExplosionPositions[i], uExplosionColors[i], uExplosionRanges[i]);
#endif
#ifdef STREETLIGHT_RECEIVER
    light += vec3(1.15, 0.62, 0.21) * vStreetlight;
#endif
    vec3 linearColor = max(color.rgb * light, vec3(0.0));
#if !defined(SURFACE_RESOLVE) && (defined(ACTOR_EYESIGHT) || defined(ACTOR_INSTANCES))
    const bool actor = true;
#elif !TOWN_GEOMETRY && !defined(TREE_CARDS) && !defined(SOLID_VEHICLE)
    bool actor = uAnimated;
#elif !defined(SURFACE_RESOLVE)
    const bool actor = false;
#endif
    // Grazing surfaces pick up more sky light. Keep it consistent across
    // wound, streetlight and deferred paths without tinting other objects.
    if (actor && !uUnlit) {
        float facing = abs(dot(normal, vWorldPosition - uEye)) / max(distanceFromEye, .001);
        float edge = 1. - min(facing, 1.);
        float bounce = (.17 + .78 * edge * edge * edge) * (1. - .62 * uNightBlend);
        linearColor = linearColor * vec3(.925,.93,.96) + vec3(.037,.048,.067) * bounce;
    }
    if (grade) linearColor = paintedLight(linearColor);
#if defined(VEHICLE_BODY) || defined(SURFACE_RESOLVE)
    linearColor += vec3(1.0,.012,.004) * lamps.x + vec3(1.0,.94,.82) * lamps.y;
#endif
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
#ifdef WATER_SURFACE
    if (uGroundSurface == 5)
        linearColor = waterReflection(linearColor, normal, distanceFromEye, sunVisibility);
#endif
    // Haze affects unlit tree cards too, after alpha discard and lighting but
    // before output encoding. Keep material alpha intact for blended surfaces.
    if (groundFogFromEye || uHazeDensity > 0.0 || uGroundFog.z > 0.0) {
        float transmission = 1.0;
        if (groundFogFromEye || (uHazeDensity > 0.0 && distanceFromEye > uHazeStart) ||
            (uGroundFog.z > 0.0 && distanceFromEye > uGroundFog.w)) {
            float opticalDepth = max(uHazeDensity, 0.0) * max(distanceFromEye - uHazeStart, 0.0)
                               + groundFogDepth(distanceFromEye);
            transmission = exp(-opticalDepth);
        }
        float fogScale = 1.;
#ifdef ACTOR_EYESIGHT
#ifdef SURFACE_RESOLVE
        if (actor)
#endif
            fogScale = uActorFogScale;
#endif
        linearColor = aerialPerspective(linearColor, distanceFromEye, transmission, fogScale);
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
#if defined(TREE_CARDS)
    // AO only enables this output on live cutouts. A later opaque draw
    // can still cover this fragment and replace the scene depth.
    foliageDepth = gl_FragCoord.z;
#endif
#if defined(SURFACE_WRITE) && defined(WATER_SURFACE)
    // Water needs the original interpolated flow phases and their derivatives.
    storeSurface(srgb, normal, false, true);
#endif
#ifdef ACTOR_EYESIGHT
    fragColor.a *= vActorOpacity;
#endif
}
