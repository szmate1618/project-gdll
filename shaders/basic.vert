#version 330 core
#ifndef TOWN_GEOMETRY
#define TOWN_GEOMETRY 0
#endif
#ifndef ZOMBIE_WOUNDS
#define ZOMBIE_WOUNDS 1
#endif

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aUVandMode;
#if defined(PACKED_BUILDINGS) && !defined(OPAQUE_TERRAIN)
uniform samplerBuffer uBuildingNormals;
#endif
layout(location = 3) in vec4 aColor;
#if defined(WORLD_WALLS) || defined(WORLD_GROUND)
out vec2 vPageUV;
#endif
#ifdef WORLD_WALLS
uniform vec4 uWallPlane; // outward XZ, plane offset and layer
uniform vec4 uWallChart;
flat out float vWallLayer;
#endif
#ifdef WORLD_GROUND
uniform vec4 uGroundPage; // world center, available ground layers
#endif
#if !TOWN_GEOMETRY
#ifdef INDEXED_TREES
layout(location = 4) in uint aTreeId;
uniform samplerBuffer uTreeRecords;
#else
layout(location = 4) in mat4 aInstanceModel;
// Zombie VAOs: phase, clip first frame, clip frame count (xyz).
// Tree VAOs: foot Y, inverse visible height, lower light, upper light.
// Vehicle bodies: paint (xyz), lamps, eight two-bit panels, six wear bits (w).
layout(location = 8) in vec4 aInstanceInfo;
#endif
layout(location = 9) in float aAnimationFrame; // Published clip-local frame in [0, count).
layout(location = 10) in vec2 aSkinningAndStep; // Live skinning, stepped animation.
layout(location = 11) in vec2 aBoneAndStains; // Palette offset, packed regional stain levels.
layout(location = 12) in uvec4 aJoints0;
layout(location = 13) in vec4 aWeights0;
layout(location = 14) in uvec4 aJoints1;
layout(location = 15) in vec4 aWeights1;
#endif

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat3 uNormalMatrix;
#ifdef TREE_WIND
uniform vec3 uTreeWind; // Seconds, maximum displacement in meters, wind strength.
uniform vec2 uTreeWindSpan; // Upright canopy Y endpoints in local metres, or zero.
#endif
#ifdef INDEXED_TREES
const bool uShadowPass = false;
#else
uniform bool uShadowPass;
#endif
#if !TOWN_GEOMETRY
#if defined(ACTOR_EYESIGHT) || defined(ACTOR_INSTANCES)
const bool uInstanced = true;
const bool uAnimated = true;
uniform bool uUnlit;
#elif defined(TREE_CARDS)
const bool uInstanced = true;
const bool uUnlit = true;
const bool uAnimated = false;
#else
uniform bool uInstanced;
uniform bool uUnlit;
#ifdef SOLID_VEHICLE
const bool uAnimated = false;
#else
uniform bool uAnimated;
#endif
#endif
#if defined(SOLID_VEHICLE) || defined(ACTOR_EYESIGHT) || defined(ACTOR_INSTANCES)
const bool uTreeCanopyShading = false;
const int uTreeBillboardMode = 0;
#else
uniform bool uTreeCanopyShading;
uniform int uTreeBillboardMode; // 0 authored, 1 root-yaw side card, 2 eye-facing top card.
#endif
uniform vec3 uTreeBillboardPivot;
uniform vec3 uEye;
uniform samplerBuffer uAnimation;
uniform int uAnimationCount;
// Branch on the format flag, never the counts. Drivers can specialize
// branches on uniform values, otherwise compiling a variant per mesh.
uniform ivec3 uAnimationLayout; // Vertex count, shared position count, uses shared positions.
#ifdef BAKED_ACTORS
const bool uSkinningEnabled = false;
#else
uniform bool uSkinningEnabled;
#endif
uniform samplerBuffer uSkinningBones;
uniform int uSkinningBoneCount;
#endif

#ifdef STREETLIGHT_RECEIVER
out float vStreetlight;
#endif
out vec3 vNormal;
#ifdef VISIBILITY_CAPTURE
uniform uvec2 uTriangleRange;
uniform bool uHasTexture;
uniform vec4 uBaseColor;
flat out uint vFirstTriangle;
out vec4 recordPosition, recordNormal, recordColor;
#endif
out vec2 vUV;
#ifdef SPRAY_PAINT
flat out vec2 vBrush;
#endif
out vec4 vColor;
out vec3 vWorldPosition;
#ifdef VEHICLE_BODY
out vec3 vChassisPosition;
uniform vec4 uVehicleFinish;
flat out vec4 vVehicleFinish;
uniform vec4 uVehicleWindows;
uniform vec4 uVehicleDamageFit; // Half width/length, tire top and LoD.
out float vPanelDamage;

// Work in the fitted chassis frame. All duplicated seam vertices get the
// same displacement, including the separately sorted transparent panels.
float damageRow(int bits, int row, float right) {
    int pair = bits >> (4 * row);
    return mix(float(pair & 3), float((pair >> 2) & 3), right);
}

float crushVehicle(inout vec3 p, int bits) {
    if (uVehicleDamageFit.w >= 3.0) return 1.0; // Distant tint only.
    vec2 q = p.xz / uVehicleDamageFit.xy;
    float right = smoothstep(-.42, .42, q.x);
    float end = damageRow(bits, q.y < 0.0 ? 0 : 3, right);
    float door = mix(damageRow(bits, 1, right), damageRow(bits, 2, right), smoothstep(-.22,.22,q.y));
    float z = abs(q.y);
    float atEnd = smoothstep(.36, .86, z);
    float atSide = smoothstep(.42, .86, abs(q.x));
    float panel = mix(door * atSide, end, atEnd);
    // Keep an untouched arch under a side crease even on coarse atlas cars.
    float arch = smoothstep(.33,.56,z) * (1.0-smoothstep(.70,.89,z)) * atSide;
    // Keep wheels embedded in the coarser LoDs round. Fold above the
    // wheel arches, fading to zero at the roof and the cabin center.
    float clearTire = mix(1.0, smoothstep(uVehicleDamageFit.z+.015,uVehicleDamageFit.z+.22,p.y),arch);
    float belt = 1.0 - smoothstep(uVehicleWindows.x-.04,uVehicleWindows.y,p.y);
    float strength = max(panel - 1.0, 0.0) * .5 * belt * clearTire;
    if (strength > 0.0) {
        float fold = 1.0 - abs(2.0 * smoothstep(.38,1.0,z) - 1.0);
        float wrinkle = 0.0;
        if (uVehicleDamageFit.w < 1.5)
            wrinkle = .026 * sin(18.0*p.x + 7.0*p.z + 11.0*p.y) + .018 * sin(32.0*p.z - 23.0*p.y);
        float compression = smoothstep(.51,.99,z);
        p.z -= sign(p.z) * strength * compression * (min(.35,.17*uVehicleDamageFit.y) + wrinkle);
        p.x -= sign(p.x) * strength * atSide * (.145 - .078*atEnd + wrinkle);
        p.y += strength * (atEnd * (.008 + .195*fold) + wrinkle);
    }
    return panel * clearTire * belt;
}
#endif
#if TOWN_GEOMETRY && defined(PACKED_BUILDINGS) && !defined(OPAQUE_TERRAIN) && !defined(COSMETICS_OFF)
#define WALL_FINISHES
uniform int uWallFinish;
uniform float uWallFloor;
out vec4 vWallPattern;
#endif
#if TOWN_GEOMETRY && !defined(GRASS_TUFTS) && !defined(OPAQUE_TERRAIN) && !defined(TOWN_BUILDINGS)
#define WATER_SURFACE
uniform int uGroundSurface;
uniform float uWaterTime;
out vec3 vWaterPhase;
out vec4 vWaterAxes;
#endif
#ifdef ACTOR_EYESIGHT
uniform vec3 uActorEyesight; // Saturation, fully opaque distance, invisible distance (metres).
uniform bool uZombieSaturationRamp;
flat out float vActorOpacity;
flat out float vActorSaturation;
#endif
#if !TOWN_GEOMETRY
out vec4 vBodyStain;
out float vCanopyHeight;
flat out vec2 vCanopyLight;
#endif
#if ZOMBIE_WOUNDS
flat out int vWoundBase;
#endif

#if !TOWN_GEOMETRY
void animationSample(int frame, out vec3 position, out vec3 normal) {
    normal = vec3(0.0);
    int vertices = uAnimationLayout.x;
    int positions = uAnimationLayout.y;
    if (uAnimationLayout.z != 0) {
        int base = frame * (positions + (vertices + 1) / 2);
        position = texelFetch(uAnimation, base + int(aJoints0.y >> 16u)).xyz;
        if (!uShadowPass) {
            vec4 packedNormals = texelFetch(uAnimation, base + positions + (gl_VertexID >> 1));
            vec2 oct = (gl_VertexID & 1) == 0 ? packedNormals.xy : packedNormals.zw;
            vec3 n = vec3(oct, 1.0 - abs(oct.x) - abs(oct.y));
            n.xy -= mix(vec2(-1), vec2(1), greaterThanEqual(oct, vec2(0))) * max(-n.z, 0.0);
            normal = normalize(n); // Decode endpoints before interpolation across a fold.
        }
        return;
    }
    // Two positions with their normal X components and one shared YZ/YZ texel.
    // Pairs span the entire frame-major buffer.
    int index = frame * vertices + gl_VertexID;
    int pairStart = (index >> 1) * 3;
    int slot = index & 1;
    vec4 p = texelFetch(uAnimation, pairStart + slot);
    position = p.xyz;
    if (!uShadowPass) {
        vec4 yz = texelFetch(uAnimation, pairStart + 2);
        normal = vec3(p.w, slot == 0 ? yz.xy : yz.zw);
    }
}

vec3 turnToward(vec3 point, vec3 from, vec3 toward) {
    float cosine = clamp(dot(from, toward), -1.0, 1.0);
    if (cosine < -0.9999) {
        vec3 axis = normalize(cross(from, abs(from.x) < 0.9 ? vec3(1,0,0) : vec3(0,0,1)));
        return 2.0 * axis * dot(axis, point) - point;
    }
    vec3 axis = cross(from, toward);
    return point + cross(axis, point) + cross(axis, cross(axis, point)) / (1.0 + cosine);
}
#endif

void main() {
#ifdef INDEXED_TREES
    int start = int(aTreeId) * 5;
    mat4 aInstanceModel = mat4(texelFetch(uTreeRecords, start), texelFetch(uTreeRecords, start + 1),
                               texelFetch(uTreeRecords, start + 2), texelFetch(uTreeRecords, start + 3));
    vec4 aInstanceInfo = texelFetch(uTreeRecords, start + 4);
#endif
#if ZOMBIE_WOUNDS
    vWoundBase = uAnimated ? int(aInstanceInfo.w) : 0;
#endif
    vec3 position = aPosition;
    vec2 aUV = aUVandMode.xy;
    vec3 normal = aNormal;
#if defined(PACKED_BUILDINGS) && !defined(OPAQUE_TERRAIN)
    // Regular two-component UVs have W=1. Only indexed solid pages supply W=0.
    if (aUVandMode.w == 0.0 && !uShadowPass)
        normal = texelFetch(uBuildingNormals, int(aNormal.x)).xyz;
#endif
#if !TOWN_GEOMETRY
    if (uAnimated && aSkinningAndStep.x > 0.5 && uSkinningEnabled && uSkinningBoneCount > 0) {
        vec4 skinnedPosition = vec4(0.0);
        vec3 skinnedNormal = vec3(0.0);
        for (int influence = 0; influence < 8; ++influence) {
            uint joint = influence < 4 ? aJoints0[influence] : aJoints1[influence - 4];
            float weight = influence < 4 ? aWeights0[influence] : aWeights1[influence - 4];
            if (influence == 0) joint &= 0xffffffu;
            if (influence == 1 && uAnimationLayout.z != 0) joint &= 0xffffu;
            if (weight > 0.0 && int(joint) < uSkinningBoneCount) {
                int texel = (int(aBoneAndStains.x) + int(joint)) * 4;
                mat4 bone = mat4(texelFetch(uSkinningBones, texel),
                                 texelFetch(uSkinningBones, texel + 1),
                                 texelFetch(uSkinningBones, texel + 2),
                                 texelFetch(uSkinningBones, texel + 3));
                skinnedPosition += bone * vec4(aPosition, 1.0) * weight;
                if (!uShadowPass) skinnedNormal += transpose(inverse(mat3(bone))) * aNormal * weight;
            }
        }
        position = skinnedPosition.xyz;
        if (!uShadowPass) normal = normalize(skinnedNormal);
    } else if (uAnimated) {
        int offset = int(aInstanceInfo.y);
        int localFirst = int(aAnimationFrame);
        animationSample(offset + localFirst, position, normal);
        if (aSkinningAndStep.y < 0.5) {
            int count = aInstanceInfo.z > 0.0 ? int(aInstanceInfo.z) : uAnimationCount;
            int next = localFirst + 1;
            int second = offset + (next == count ? 0 : next);
            vec3 nextPosition, nextNormal;
            animationSample(second, nextPosition, nextNormal);
            position = mix(position, nextPosition, fract(aAnimationFrame));
            if (!uShadowPass) normal = mix(normal, nextNormal, fract(aAnimationFrame));
        }
        if (!uShadowPass) normal = normalize(normal);
    }
    // Actor poses already include the asset transform. Tree cards still need their node matrix.
    mat4 model = uModel;
    if (uInstanced) model = uAnimated ? aInstanceModel : aInstanceModel * uModel;
#else
    mat4 model = uModel;
#endif
#ifdef VEHICLE_BODY
    vChassisPosition = aPosition;
    vVehicleFinish = uInstanced ? aInstanceInfo : uVehicleFinish;
    vPanelDamage = 0.0;
    int panels = (int(vVehicleFinish.w) >> 2) & 65535;
    if (uVehicleWindows.y > 0.0 && panels != 0)
        vPanelDamage = crushVehicle(position, panels);
#endif
    vec4 worldPosition = model * vec4(position, 1.0);
#ifdef ACTOR_EYESIGHT
    // The model translation is the actor root. All of its surfaces share one
    // opacity, including limbs that straddle a visibility threshold.
    vec3 rootOffset = model[3].xyz - uEye;
    float actorDistance = length(rootOffset);
    vActorOpacity = clamp((uActorEyesight.z - actorDistance) /
        (uActorEyesight.z - uActorEyesight.y), 0.0, 1.0);
    // Players with eyesight above 1 see zombies with a distance-based color ramp.
    // Optical zoom extends visibility; saturation caps at the same world metres.
    vActorSaturation = uZombieSaturationRamp && uActorEyesight.x > 1.0
        ? 1.0 + clamp(actorDistance / 50.0, 0.0, 1.0)
            + 2.0 * clamp((actorDistance - 50.0) / 150.0, 0.0, 1.0)
        : uActorEyesight.x;
#endif
#if !TOWN_GEOMETRY
    if (uInstanced && uTreeBillboardMode == 1) {
        vec3 root = aInstanceModel[3].xyz;
        vec3 front = cross(model[0].xyz, model[1].xyz);
        vec2 from = front.xz;
        vec2 toward = uEye.xz - root.xz;
        if (dot(from,from) > 1e-12 && dot(toward,toward) > 1e-12) {
            from = normalize(from); toward = normalize(toward);
            float cosine = dot(from, toward);
            float sine = from.y * toward.x - from.x * toward.y;
            vec2 p = worldPosition.xz - root.xz;
            worldPosition.xz = root.xz + vec2(cosine*p.x+sine*p.y, -sine*p.x+cosine*p.y);
        }
    } else if (uInstanced && uTreeBillboardMode == 2) {
        vec3 pivot = (model * vec4(uTreeBillboardPivot, 1.0)).xyz;
        vec3 from = cross(model[2].xyz, model[0].xyz);
        vec3 toward = uEye - pivot;
        if (dot(from,from) > 1e-12 && dot(toward,toward) > 1e-12)
            worldPosition.xyz = pivot + turnToward(worldPosition.xyz-pivot, normalize(from), normalize(toward));
    }
#endif
#ifdef TREE_WIND
    // Each crossing card shares one shear about the foot, including split edges.
    vec2 rootXZ = aInstanceModel[3].xz;
    vec2 offset = rootXZ - uEye.xz;
    float distance2 = dot(offset, offset);
    if (distance2 < 10000.0) {
        float height = max(worldPosition.y - aInstanceInfo.x, 0.0);
        float slope = 0.028 + 0.024 * min(aInstanceInfo.y, 1.0);
        float bend = min(uTreeWind.y, height * slope);
        // The original quad interpolates the capped displacement between
        // its ends. Clamping independently at new corners wrinkles tall trees.
        if (aPosition.y > uTreeWindSpan.x && aPosition.y < uTreeWindSpan.y) {
            vec2 ends = model[1].y * uTreeWindSpan + model[3].y - aInstanceInfo.x;
            vec2 bends = clamp(ends * slope, 0.0, uTreeWind.y);
            bend = mix(bends.x, bends.y, (aPosition.y-uTreeWindSpan.x)/(uTreeWindSpan.y-uTreeWindSpan.x));
        }
        float gust = sin(1.48 * uTreeWind.x - dot(rootXZ, vec2(0.155, 0.071)));
        float flutter = sin(2.93 * uTreeWind.x + dot(rootXZ, vec2(1.27, -0.83)));
        vec2 sway = vec2(0.74, 0.34) * gust + vec2(0.25, -0.29) * flutter;
        worldPosition.xz += sway * bend * uTreeWind.z * (1.0 - smoothstep(2025.0, 10000.0, distance2));
    }
#endif
    // Building programs use the shadow flag for camera depth only. Keep the
    // clip positions identical to the subsequent colour pass.
#ifndef TOWN_BUILDINGS
    // Keep the near-plane term out of the kilometre-scale translation.
    // In a perspective shadow map even tiny clip Z/W errors cause self-shadowing.
    if (uShadowPass)
        gl_Position = uProjection * (uView * worldPosition);
    else
#endif
        gl_Position = uProjection * uView * worldPosition;
    vWorldPosition = worldPosition.xyz;
#if !TOWN_GEOMETRY
    vBodyStain = vec4(0.0);
    if (uAnimated && !uShadowPass && aBoneAndStains.y > 0.0) {
        uint region = aJoints0.x >> 24u;
        uint intensity = (uint(aBoneAndStains.y) >> (4u * region)) & 15u;
        // Anchor the pattern to the source mesh through baked poses and
        // skinning. The asset's phase provides stable per-actor variation.
        vBodyStain = vec4(aPosition * .01 + vec3(aInstanceInfo.x), float(intensity) / 15.0);
    }
    vCanopyHeight = uTreeCanopyShading ? (worldPosition.y - aInstanceInfo.x) * aInstanceInfo.y : 0.0;
    vCanopyLight = uTreeCanopyShading ? aInstanceInfo.zw : vec2(1.0);
    // Impostors are unlit. Keep the general instanced path correct for shear
    // and nonuniform scale without paying for inverses on these tree vertices.
#ifdef STREETLIGHT_RECEIVER
    // Even unlit vehicle materials need world-space normals for the lamp.
    vNormal = uInstanced ? transpose(inverse(mat3(model))) * normal : uNormalMatrix * normal;
#else
    vNormal = uShadowPass ? vec3(0.0) : uInstanced ? (uUnlit ? normal : transpose(inverse(mat3(model))) * normal)
                        : uNormalMatrix * normal;
#endif
#else
    vNormal = uShadowPass ? vec3(0.0) : uNormalMatrix * normal;
#endif
    vUV = aUV;
#ifdef SPRAY_PAINT
    vBrush = aUVandMode.zw;
#endif
    vColor = aColor;
#ifdef WORLD_GROUND
    vPageUV = (worldPosition.xz - uGroundPage.xz) / 16.0 + .5;
#endif
#ifdef WORLD_WALLS
    vWallLayer = -1.0;
    if (uWallFinish != 0) {
        vec2 n = uWallPlane.xy;
        vec2 uv = vec2(dot(worldPosition.xz, vec2(n.y, -n.x)), worldPosition.y);
        vPageUV = (uv - uWallChart.xy) * uWallChart.zw;
        // Generated wall faces are planar with independent, flat normals.
        if (dot(normalize(vNormal).xz, n) > .999999 && abs(dot(worldPosition.xz, n) - uWallPlane.z) < .01)
            vWallLayer = uWallPlane.w;
    }
#endif
#ifdef WORLD_BAKE
    gl_Position = vec4(2.0 * vPageUV - 1.0, .5, 1.0);
#endif
#ifdef VISIBILITY_CAPTURE
    // Feedback captures complete triangles in submission order, before
    // clipping. gl_PrimitiveID restarts for each instance in this draw.
    vFirstTriangle = uTriangleRange.x + uint(gl_InstanceID) * uTriangleRange.y;
    if (uUnlit) vFirstTriangle |= 0x40000000u;
    if (uHasTexture) vFirstTriangle |= 0x20000000u;
    recordPosition = vec4(worldPosition.xyz - uEye, vActorSaturation);
    recordNormal = vec4(vNormal, aUV.x);
    recordColor = vec4(uBaseColor.rgb * aColor.rgb, aUV.y);
#endif
#ifdef WALL_FINISHES
    if (uWallFinish != 0) {
        // Generated wall normals are flat. Project along the wall in metres,
        // keeping the same orientation inside and out. Offset parallel faces
        // independently and keep the first course of blocks on the floor.
        vec2 n = normalize(vNormal).xz;
        vec2 p = vec2(dot(worldPosition.xz, vec2(n.y, -n.x)), worldPosition.y - uWallFloor);
        vec2 phase = aColor.a * vec2(3.73, 11.87) + dot(worldPosition.xz, n) / 5.31;
        vec2 scale = uWallFinish == 1 ? vec2(2.24, 1.60) : vec2(3.2);
        vec2 offset = uWallFinish == 4 ? vec2(phase.x, 0.0) : phase;
        vWallPattern = vec4(p / scale + offset, p / 11.7 - phase.yx);
    }
#endif
#ifdef WATER_SURFACE
    if (uGroundSurface == 5) {
        // These phases are linear over each triangle, including the baked
        // downstream coordinate. Only the curved ripple shapes need pixels.
        vec2 p = worldPosition.xz;
        if (aUV.x > 0.0) {
            // A broad crest every 1.8 m of channel, advancing downstream.
            float travel = (6.2831853 / 1.8) * (aUV.x - 1.0) - 1.6 * uWaterTime;
            vWaterPhase.xy = vec2(travel, 4.0 * travel) + vec2(dot(p, vec2(.45, .29)), dot(p, vec2(-1.72, .93)));
            // Decoding at vertices keeps the direction continuous across the angle wrap.
            float heading = aColor.a * 6.2831853;
            vec2 flow = vec2(cos(heading), sin(heading));
            vWaterAxes = vec4(flow, .82 * flow + .57 * vec2(-flow.y, flow.x));
        } else {
            vWaterPhase.xy = vec2(dot(p, vec2(2.28, 1.83)), dot(p, vec2(-8.1, 12.0)))
                           - uWaterTime * vec2(.8, 2.7);
            vWaterAxes = vec4(.78, .63, -.56, .83);
        }
        vWaterPhase.z = dot(p, vec2(.91, -.69)) + .2 * uWaterTime;
    }
#endif
#ifdef STREETLIGHT_RECEIVER
    vStreetlight = streetlight(worldPosition.xyz, vNormal);
#endif
}
