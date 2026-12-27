#include "basic_shader_uniforms.hpp"

#include <string>

namespace viewer {

BasicShaderUniforms::BasicShaderUniforms(GLuint program) {
    modelLocation_ = glGetUniformLocation(program, "uModel");
    viewLocation_ = glGetUniformLocation(program, "uView");
    projectionLocation_ = glGetUniformLocation(program, "uProjection");
    normalLocation_ = glGetUniformLocation(program, "uNormalMatrix");
    colorLocation_ = glGetUniformLocation(program, "uBaseColor");
    textureLocation_ = glGetUniformLocation(program, "uBaseTexture");
    hasTextureLocation_ = glGetUniformLocation(program, "uHasTexture");
    unlitLocation_ = glGetUniformLocation(program, "uUnlit");
    alphaLocation_ = glGetUniformLocation(program, "uAlphaMode");
    cutoffLocation_ = glGetUniformLocation(program, "uAlphaCutoff");
    minifiedCutoffLocation_ = glGetUniformLocation(program, "uMinifiedAlphaCutoff");
    wallFinishLocation_ = glGetUniformLocation(program, "uWallFinish");
    wallFloorLocation_ = glGetUniformLocation(program, "uWallFloor");
    instancedLocation_ = glGetUniformLocation(program, "uInstanced");
    wheelWellLocation_ = glGetUniformLocation(program, "uWheelWell");
    vehicleWindows_ = glGetUniformLocation(program, "uVehicleWindows");
    vehicleCuts_ = glGetUniformLocation(program, "uVehicleCuts[0]");
    vehiclePass_ = glGetUniformLocation(program, "uVehiclePass");
    vehicleFinish_ = glGetUniformLocation(program, "uVehicleFinish");
    vehicleDamageFit_ = glGetUniformLocation(program, "uVehicleDamageFit");
    vehicleFinishMap_ = glGetUniformLocation(program, "uVehicleFinishMap");
    vehicleFinishUV_ = glGetUniformLocation(program, "uVehicleFinishUV");
    vehicleNoiseLocation_ = glGetUniformLocation(program, "uVehicleNoise");
    headlightLens_ = glGetUniformLocation(program, "uHeadlightLens");
    brakeLens_ = glGetUniformLocation(program, "uBrakeLens");
    reverseLens_ = glGetUniformLocation(program, "uReverseLens");
    rearPanel_ = glGetUniformLocation(program, "uRearPanel");
    treeCanopyLocation_ = glGetUniformLocation(program, "uTreeCanopyShading");
    treeBillboardModeLocation_ = glGetUniformLocation(program, "uTreeBillboardMode");
    treeBillboardPivotLocation_ = glGetUniformLocation(program, "uTreeBillboardPivot");
    treeWindSpanLocation_ = glGetUniformLocation(program, "uTreeWindSpan");
    animatedLocation_ = glGetUniformLocation(program, "uAnimated");
    animationLocation_ = glGetUniformLocation(program, "uAnimation");
    animationCountLocation_ = glGetUniformLocation(program, "uAnimationCount");
    animationLayoutLocation_ = glGetUniformLocation(program, "uAnimationLayout");
    skinningLocation_ = glGetUniformLocation(program, "uSkinningEnabled");
    skinningBonesLocation_ = glGetUniformLocation(program, "uSkinningBones");
    skinningBoneCountLocation_ = glGetUniformLocation(program, "uSkinningBoneCount");
    zombieWoundsLocation_ = glGetUniformLocation(program, "uZombieWounds");
    zombieTriangleOffsetLocation_ = glGetUniformLocation(program, "uZombieTriangleOffset");
    zombieCullBackfacesLocation_ = glGetUniformLocation(program, "uZombieCullBackfaces");
    zombieSaturationRampLocation_ = glGetUniformLocation(program, "uZombieSaturationRamp");
    actorFogScaleLocation_ = glGetUniformLocation(program, "uActorFogScale");
    groundSurfaceLocation_ = glGetUniformLocation(program, "uGroundSurface");
    waterTimeLocation_ = glGetUniformLocation(program, "uWaterTime");
    groundTextureLocation_ = glGetUniformLocation(program, "uGroundTexture");
    groundFieldLocation_ = glGetUniformLocation(program, "uGroundField");
    cosmeticDetailLocation_ = glGetUniformLocation(program, "uCosmeticDetail");
    groundEdgesLocation_ = glGetUniformLocation(program, "uGroundEdges");
    gravelLocation_ = glGetUniformLocation(program, "uGravel");
    foundationLocation_ = glGetUniformLocation(program, "uFoundation");
    groundCenterLocation_ = glGetUniformLocation(program, "uGroundCenter");
    shadowPassLocation_ = glGetUniformLocation(program, "uShadowPass");
    shadowsLocation_ = glGetUniformLocation(program, "uShadows");
    shadowMapLocation_ = glGetUniformLocation(program, "uShadowMap");
    shadowHalfTexelLocation_ = glGetUniformLocation(program, "uShadowHalfTexel");
    sunMatrixLocation_ = glGetUniformLocation(program, "uSunMatrix");
    eyeLocation_ = glGetUniformLocation(program, "uEye");
    forestVisibilityLocation_ = glGetUniformLocation(program, "uForestVisibility");
    sunDirectionLocation_ = glGetUniformLocation(program, "uSunDirection");
    sunColorLocation_ = glGetUniformLocation(program, "uSunColor");
    skyAmbientLocation_ = glGetUniformLocation(program, "uSkyAmbient");
    groundAmbientLocation_ = glGetUniformLocation(program, "uGroundAmbient");
    shadowDistanceLocation_ = glGetUniformLocation(program, "uShadowDistance");
    interiorShellULocation_ = glGetUniformLocation(program, "uInteriorShellU");
    interiorShellVLocation_ = glGetUniformLocation(program, "uInteriorShellV");
    interiorShellHeightsLocation_ = glGetUniformLocation(program, "uInteriorShellHeights");
    interiorShellVertexCountLocation_ = glGetUniformLocation(program, "uInteriorShellVertexCount");
    interiorShellVerticesLocation_ = glGetUniformLocation(program, "uInteriorShellVertices");
    interiorShellNextLocation_ = glGetUniformLocation(program, "uInteriorShellNext");
    shadowFadeLocation_ = glGetUniformLocation(program, "uShadowFadeStart");
    hazeColorLocation_ = glGetUniformLocation(program, "uHazeColor");
    hazeDensityLocation_ = glGetUniformLocation(program, "uHazeDensity");
    hazeStartLocation_ = glGetUniformLocation(program, "uHazeStart");
    groundFogLocation_ = glGetUniformLocation(program, "uGroundFog");
    aerialPerspectiveLocation_ = glGetUniformLocation(program, "uAerialPerspective");
    clearSkyWeightLocation_ = glGetUniformLocation(program, "uClearSkyWeight");
    nightBlendLocation_ = glGetUniformLocation(program, "uNightBlend");
    unlitLightLocation_ = glGetUniformLocation(program, "uUnlitLight");
    beamExposureLocation_ = glGetUniformLocation(program, "uBeamExposure");
    beamRangesLocation_ = glGetUniformLocation(program, "uBeamRanges");
    rearLampGroupCount_ = glGetUniformLocation(program, "uRearLampGroupCount");
    rearLampBounds_ = glGetUniformLocation(program, "uRearLampBounds[0]");
    rearLamps_ = glGetUniformLocation(program, "uRearLamps[0]");
    headlightCountLocation_ = glGetUniformLocation(program, "uHeadlightVehicleCount");
    headlightBounds_ = glGetUniformLocation(program, "uHeadlightBounds[0]");
    headlightDirections_ = glGetUniformLocation(program, "uHeadlightDirections[0]");
    headlightPositions_ = glGetUniformLocation(program, "uHeadlightPositions[0]");
    flashlightPositionLocation_ = glGetUniformLocation(program, "uFlashlightPosition");
    flashlightShadowsLocation_ = glGetUniformLocation(program, "uFlashlightShadows");
    flashlightShadowMapLocation_ = glGetUniformLocation(program, "uFlashlightShadowMap");
    flashlightMatrixLocation_ = glGetUniformLocation(program, "uFlashlightMatrix");
    flashlightShadowDistancesLocation_ = glGetUniformLocation(program, "uFlashlightShadowDistances");
    flashlightDirectionLocation_ = glGetUniformLocation(program, "uFlashlightDirection");
    flashlightColorLocation_ = glGetUniformLocation(program, "uFlashlightColor");
    flashlightConeLocation_ = glGetUniformLocation(program, "uFlashlightCone");
    remoteFlashlightCountLocation_ = glGetUniformLocation(program, "uRemoteFlashlightCount");
    remoteFlashlightColorLocation_ = glGetUniformLocation(program, "uRemoteFlashlightColor");
    for (std::size_t i = 0; i < maxRemoteFlashlights; ++i) {
        const auto index = "[" + std::to_string(i) + "]";
        remoteFlashlightPositions_[i] = glGetUniformLocation(program, ("uRemoteFlashlightPositions" + index).c_str());
        remoteFlashlightDirections_[i] = glGetUniformLocation(program, ("uRemoteFlashlightDirections" + index).c_str());
    }
    muzzleFlashPositionLocation_ = glGetUniformLocation(program, "uMuzzleFlashPosition");
    muzzleFlashColorLocation_ = glGetUniformLocation(program, "uMuzzleFlashColor");
    muzzleFlashRangeLocation_ = glGetUniformLocation(program, "uMuzzleFlashRange");
    explosionCountLocation_ = glGetUniformLocation(program, "uExplosionCount");
    for (std::size_t i = 0; i < maxExplosionLights; ++i) {
        const auto index = "[" + std::to_string(i) + "]";
        explosionPositionLocations_[i] = glGetUniformLocation(program, ("uExplosionPositions" + index).c_str());
        explosionColorLocations_[i] = glGetUniformLocation(program, ("uExplosionColors" + index).c_str());
        explosionRangeLocations_[i] = glGetUniformLocation(program, ("uExplosionRanges" + index).c_str());
    }
}

} // namespace viewer
