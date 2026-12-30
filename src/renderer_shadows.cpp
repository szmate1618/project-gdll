#include "renderer.hpp"
#include "ground_detail.hpp"
#include "gpu_timer.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

void Renderer::setRemoteFlashlights(const std::vector<FlashlightView>& lights) {
    remoteFlashlightCount_ = std::min(lights.size(), maxRemoteFlashlights);
    std::copy_n(lights.begin(), remoteFlashlightCount_, remoteFlashlights_.begin());
}

Renderer::SceneBeams Renderer::sceneBeams(const Camera& camera, const Frustum& frustum) const {
    SceneBeams beams;
    beams.flashlight = flashlightView(camera, nightLighting_);
    beams.handheld = flashlightEnabled_ && !vehicleDriver_;
    // Bound the distance of possible receivers from the eye once per frame.
    // A parked car far away should cost no headlight work on nearby surfaces.
    const auto eye = camera.position();
    if (muzzleFlash_.color != glm::vec3(0))
        beams.muzzleFlashFar = glm::distance(eye, muzzleFlash_.position) + muzzleFlash_.range;
    const auto includeFlashlight = [&](glm::vec3 origin) {
        beams.flashlightFar = std::max(beams.flashlightFar, glm::distance(eye, origin) + nightLighting_.flashlightRange);
    };
    if (beams.handheld) includeFlashlight(beams.flashlight.position);
    for (std::size_t i = 0; i < remoteFlashlightCount_; ++i)
        includeFlashlight(remoteFlashlights_[i].position);
    for (std::size_t i = 0; i < headlightVehicles_.size(); ++i)
        addVehicleLights(beams, i, eye, frustum);
    return beams;
}

void Renderer::setShadowCasters(ShadowCasters level) {
    shadows_ = level != ShadowCasters::None;
    treeShadows_ = level >= ShadowCasters::Trees;
    zombieShadows_ = level >= ShadowCasters::Npcs;
    objectShadows_ = level >= ShadowCasters::Objects;
    // The menu exposes one shared policy for both lights.
    flashlightShadows_ = shadows_;
}

ShadowCasters Renderer::shadowCasters() const {
    if (!shadows_) return ShadowCasters::None;
    if (!treeShadows_) return ShadowCasters::Buildings;
    if (!zombieShadows_) return ShadowCasters::Trees;
    return objectShadows_ ? ShadowCasters::Objects : ShadowCasters::Npcs;
}

void Renderer::setSunShadowResolution(int resolution) {
    if (resolution==shadowMap_->resolution()) return;
    // Construct before replacing, preserving the current target on failure.
    shadowMap_=std::make_unique<ShadowMap>(resolution);
}

void Renderer::drawSunShadows(const SunShadowView& shadowView, double seconds, const SunReceiverRegion* region,
                              const std::function<void(const glm::mat4&)>& drawNpcSunShadows) {
    const auto started=sunShadowTimer_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (sunShadowTimer_) sunShadowTimer_->begin();
    // Unbind before attaching for drawing: the depth target is only sampled
    // during the subsequent color pass.
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    const auto query = region ? region->query : shadowView.projectionView();
    // Prepare once, before the clear, so the current light query can decide
    // whether to mask. GPU-selected lists stay on the GPU and use the scissor.
    if (treeShadows_ && treeProgram_) {
        prepareTreeBatches(query, TreePass::SunShadow, nullptr, false);
        sceneStats_.sunTrees = shadowTrees_.size();
    }
    const bool mask = region && SunReceiverRegion::useDepthMask(sceneStats_.sunTrees, shadowMap_->resolution());
    shadowMap_->begin(mask);
    if (region) {
        const auto& r = region->scissor;
        glEnable(GL_SCISSOR_TEST);
        glScissor(r.x,r.y,r.z,r.w);
    }
    if (mask) {
        // Clear to near depth, then open the receiver footprint to far depth.
        // Early depth rejection can now skip alpha tests outside this polygon.
        bindBasicProgram(sunDepth_);
        glUniform1i(sunMaskLocation_, GL_TRUE);
        glUniform2fv(sunFootprintLocation_, region->footprint.size(), glm::value_ptr(region->footprint.front()));
        glDisable(GL_CULL_FACE);
        glDepthFunc(GL_ALWAYS);
        glBindVertexArray(sunMaskVao_);
        glDrawArrays(GL_TRIANGLE_FAN, 0, region->footprint.size());
        glDepthFunc(GL_LESS);
        glUniform1i(sunMaskLocation_, GL_FALSE);
        selectBasicShader();
    }
    drawShadowCasters(shadowView.view, shadowView.projection, seconds, ZombiePass::SunShadow, {}, query);
    if (zombieShadows_ && drawNpcSunShadows) drawNpcSunShadows(shadowView.projectionView());
    if (region) glDisable(GL_SCISSOR_TEST);
    if (sunShadowTimer_) {
        sunShadowTimer_->end();
        sunShadowCpuMs_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    }
}

void Renderer::drawFlashlightShadows(const FlashlightView& view, double seconds) {
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    if (!flashlightShadowMap_)
        flashlightShadowMap_ = std::make_unique<ShadowMap>(NightLighting::flashlightShadowResolution);
    flashlightShadowMap_->begin();
    drawShadowCasters(view.view, view.projection, seconds, ZombiePass::FlashlightShadow, view.position, view.projection * view.view);
}

void Renderer::drawShadowCasters(const glm::mat4& view, const glm::mat4& projection, double seconds,
                                ZombiePass pass, glm::vec3 detailEye, const glm::mat4& projectionView) {
    const bool detailedBuildings = pass == ZombiePass::FlashlightShadow;
    glDisable(GL_BLEND);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    glUniform1i(shadowPassLocation_, GL_TRUE);
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(animatedLocation_, GL_FALSE);
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(projection));
    // Query the light volume independently of camera visibility. The existing
    // BVH conservatively includes full transformed geometry bounds.
    auto& temporal = pass == ZombiePass::SunShadow ? sunShadowVisibility_ : flashlightVisibility_;
    if (detailedBuildings) {
        // The beam turns independently of the sun. Reuse only decisions about
        // the static bounds, including the full swept bounds of moving doors.
        flashlightSceneFrustum_.query(sceneVisibility_.index(), projectionView, detailEye,
                                      shadowScene_, forestVisibilityRange());
        sceneVisibility_.filterDetails(detailEye, projection, shadowScene_);
    } else {
        sceneVisibility_.query(projectionView, shadowScene_, forestVisibilityRange(), true, &temporal.scene);
    }
    beginTownPass(detailEye, projection, nullptr, !detailedBuildings);
    for (const auto index : shadowScene_) {
        const auto& caster = sceneDraws_[index];
        if (caster.surface == GroundSurface::Water || (!detailedBuildings && caster.buildingDetail)) continue;
        const auto& mesh = model_.meshes[caster.primitive];
        const auto& surface = material(model_, mesh.material);
        if (surface.alphaMode == "BLEND") continue;
        // Preserve the actual terrain triangles and depth bias, even on hills.
        // The restricted forest view needs per-fragment range clipping.
        const bool ground = !detailedBuildings && !forestViewRange_ && caster.terrain && surface.alphaMode == "OPAQUE";
        if (ground) {
            flushBuildingDraws();
            bindBasicProgram(sunDepth_);
            glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(projection));
        }
        drawTownSource(index, projectionView, true);
        if (ground) selectBasicShader();
    }
    flushBuildingDraws();
    if (treeShadows_) {
        // All tree cards share the same unlit alpha mask, with or without wind.
        if (treeProgram_) {
            if (gpuTreesActive_) {
                bindBasicProgram(indexedTreeClippedDepth_.program, indexedTreeClippedDepth_.uniforms);
                glUniform1i(indexedTreeClippedDepth_.records, 1);
            } else bindBasicProgram(treeProgram_, treeUniforms_);
            applyBasicSamplersAndVisibility();
            glUniform1i(shadowPassLocation_, GL_TRUE);
            glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(projection));
            glUniform3fv(eyeLocation_, 1, glm::value_ptr(treeViewEye_));
            const auto wind = gpuTreesActive_ ? indexedTreeClippedDepth_.wind : treeWindLocation_;
            if (wind >= 0) glUniform3f(wind, float(seconds), maxTreeBend, weather_.wind);
            if (pass == ZombiePass::SunShadow) drawPreparedTrees(TreePass::SunShadow, TreeDepth::None);
            else drawTrees(projectionView, TreePass::FlashlightShadow);
            selectBasicShader();
        }
        drawForests(projectionView, true, temporal.forests);
    }
    if (zombieShadows_) {
        drawZombies(pass);
        drawDogs(pass);
        // Rigid casters share this program. A stale animation layout can
        // trigger a separate driver specialization for their first draw.
        glUniform3i(animationLayoutLocation_, 0, 0, 0);
    }
    drawFloorplans();
    if (objectShadows_) {
        drawBoxes(projectionView);
        drawDroppedWeapons(prepareDroppedWeapons(projectionView));
        drawDoodads(projectionView, true);
        drawGrenades(projectionView);
        drawVehicles(projectionView, true);
    }
    glUniform1i(shadowPassLocation_, GL_FALSE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0, 0);
    glFrontFace(GL_CCW);
    glBindVertexArray(0);
}

DayNightLighting Renderer::lightingForFrame() const {
    if (dayNight_) return *dayNight_;
    DayNightLighting result;
    result.sun = lighting_;
    result.fogColor = atmosphere_.color;
    if (night_) {
        result.sun.direction = glm::normalize(glm::vec3(0, -.85f, -.30f));
        result.sun.color = glm::vec3(0);
        result.sun.skyAmbient = nightLighting_.skyAmbient;
        result.sun.groundAmbient = nightLighting_.groundAmbient;
        result.fogColor = nightLighting_.fogColor;
        result.unlitColor = nightLighting_.skyAmbient;
        result.nightBlend = 1.0f;
    }
    return result;
}

Atmosphere Renderer::cameraAtmosphere() const {
    auto result = atmosphere_;
    const auto lighting = lightingForFrame();
    result.color = lighting.fogColor;
    if (!haze_) result.density = 0.f;
    if (!groundFog_) result.groundFog.density = 0.f;
    return waterImmersion_ > 0 ? waterAtmosphere() : result;
}

Atmosphere Renderer::waterAtmosphere() const {
    auto result = atmosphere_;
    const auto lighting = lightingForFrame();
    const auto silt = glm::vec3(.055f,.065f,.031f)*lighting.unlitColor;
    result.color = glm::mix(lighting.fogColor,silt,1.f-lighting.nightBlend);
    result.density = .58f;
    result.startDistance = result.groundFog.density = 0;
    return result;
}

void Renderer::applyLighting(const Camera& camera, const SunShadowView& shadowView,
                             const DayNightLighting& lighting, const Atmosphere& atmosphere,
                             const SceneBeams& beams, bool flashlightCasting) {
    const auto& flashlight = beams.flashlight;
    glUniform1i(shadowPassLocation_, GL_FALSE);
    const bool sunlight = glm::any(glm::greaterThan(lighting.sun.color, glm::vec3(0)));
    glUniform1i(shadowsLocation_, shadows_ && sunlight && shadowPassLocation_ >= 0);
    applyInteriorSunOcclusion(camera);
    const auto matrix = shadowView.projectionView();
    const auto eye = camera.position();
    const auto sun = glm::normalize(lighting.sun.direction);
    glUniformMatrix4fv(sunMatrixLocation_, 1, GL_FALSE, glm::value_ptr(matrix));
    glUniform3fv(eyeLocation_, 1, glm::value_ptr(eye));
    glUniform3fv(sunDirectionLocation_, 1, glm::value_ptr(sun));
    glUniform3fv(sunColorLocation_, 1, glm::value_ptr(lighting.sun.color));
    glUniform3fv(skyAmbientLocation_, 1, glm::value_ptr(lighting.sun.skyAmbient));
    glUniform3fv(groundAmbientLocation_, 1, glm::value_ptr(lighting.sun.groundAmbient));
    if (canopyMapLocation_ >= 0) {
        const float day = 1.f - lighting.nightBlend;
        if (canopyMap_ && treeCanopyShading_ && (day > 0.f || lighting.moonlight.sky.b > 0.f)) {
            // Dense crowns block up to 55% of diffuse daylight and 88% of
            // moonlight. Keep the baseline night and visual adaptation intact.
            const auto blocked = [day](glm::vec3 ambient, glm::vec3 moon) {
                return (ambient - moon) * (.55f * day) + moon * .88f;
            };
            const auto sky = blocked(lighting.sun.skyAmbient, lighting.moonlight.sky);
            const auto ground = blocked(lighting.sun.groundAmbient, lighting.moonlight.ground);
            glUniform4fv(canopyUVLocation_, 1, glm::value_ptr(canopyUV_));
            glUniform2fv(canopyHeightLocation_, 1, glm::value_ptr(canopyHeight_));
            glUniform3fv(canopySkyLocation_, 1, glm::value_ptr(sky));
            glUniform3fv(canopyGroundLocation_, 1, glm::value_ptr(ground));
        } else glUniform4f(canopyUVLocation_, 0, 0, 0, 0);
    }
    if (moonFoliageLocation_ >= 0)
        glUniform3fv(moonFoliageLocation_, 1, glm::value_ptr(lighting.moonlight.foliage));
    glUniform1f(nightBlendLocation_, lighting.nightBlend);
    glUniform3fv(unlitLightLocation_, 1, glm::value_ptr(lighting.unlitColor));
    glUniform1f(beamExposureLocation_, lighting.beamExposure());
    glUniform3f(beamRangesLocation_, beams.flashlightFar, beams.headlightNear, beams.headlightFar);
    glUniform1i(flashlightShadowsLocation_, flashlightCasting);
    glUniform1i(flashlightShadowMapLocation_, 4);
    glUniform2f(shadowHalfTexelLocation_, .5f / shadowMap_->resolution(),
                .5f / NightLighting::flashlightShadowResolution);
    // Receivers subtract the light origin before projection. Combining the
    // perspective depth terms with a large world translation loses precision.
    const auto flashlightMatrix = flashlight.projection * glm::mat4(glm::mat3(flashlight.view));
    glUniformMatrix4fv(flashlightMatrixLocation_, 1, GL_FALSE, glm::value_ptr(flashlightMatrix));
    glUniform3fv(flashlightPositionLocation_, 1, glm::value_ptr(flashlight.position));
    glUniform3fv(muzzleFlashPositionLocation_, 1, glm::value_ptr(muzzleFlash_.position));
    glUniform3fv(muzzleFlashColorLocation_, 1, glm::value_ptr(muzzleFlash_.color));
    glUniform2f(muzzleFlashRangeLocation_, muzzleFlash_.range, beams.muzzleFlashFar);
    glUniform1i(explosionCountLocation_, static_cast<GLint>(explosionLightCount_));
    for (std::size_t i = 0; i < explosionLightCount_; ++i) {
        const auto& light = explosionLights_[i];
        glUniform3fv(explosionPositionLocations_[i], 1, glm::value_ptr(light.position));
        glUniform3fv(explosionColorLocations_[i], 1, glm::value_ptr(light.color));
        glUniform1f(explosionRangeLocations_[i], light.range);
    }
    glUniform3f(flashlightShadowDistancesLocation_, NightLighting::flashlightShadowNear,
                NightLighting::flashlightShadowFadeStart, NightLighting::flashlightShadowDistance);
    const auto direction = flashlight.direction;
    glUniform3fv(flashlightDirectionLocation_, 1, glm::value_ptr(direction));
    const auto flashlightColor = beams.handheld ? nightLighting_.flashlightColor : glm::vec3(0);
    glUniform3fv(flashlightColorLocation_, 1, glm::value_ptr(flashlightColor));
    glUniform1i(remoteFlashlightCountLocation_, static_cast<GLint>(remoteFlashlightCount_));
    glUniform3fv(remoteFlashlightColorLocation_, 1, glm::value_ptr(nightLighting_.flashlightColor));
    for (std::size_t i = 0; i < remoteFlashlightCount_; ++i) {
        glUniform3fv(remoteFlashlightPositions_[i], 1, glm::value_ptr(remoteFlashlights_[i].position));
        glUniform3fv(remoteFlashlightDirections_[i], 1, glm::value_ptr(remoteFlashlights_[i].direction));
    }
    applyVehicleLights(beams);
    glUniform3f(flashlightConeLocation_, nightLighting_.flashlightRange,
                std::cos(glm::radians(nightLighting_.innerAngle)),
                std::cos(glm::radians(nightLighting_.outerAngle)));
    glUniform1f(shadowDistanceLocation_, SunLighting::shadowDistance);
    glUniform1f(shadowFadeLocation_, SunLighting::shadowFadeStart);
    glUniform3fv(hazeColorLocation_, 1, glm::value_ptr(atmosphere.color));
    glUniform1f(hazeDensityLocation_, atmosphere.density);
    glUniform1f(hazeStartLocation_, atmosphere.startDistance);
    // The sky supplies the colour of the air. Raw material views and
    // submerged cameras retain their own uniform absorption profile.
    glUniform1i(aerialPerspectiveLocation_, sky_ && waterImmersion_ == 0.f);
    glUniform1f(clearSkyWeightLocation_, dayNight_ ? lighting.clearSkyWeight(weather_.overcast, weather_.mist) : 0.f);
    const auto& fog = atmosphere.groundFog;
    glUniform4f(groundFogLocation_, fog.baseHeight, 1.0f / glm::max(fog.height, 0.001f),
                fog.density, fog.startDistance);
    shadowMap_->bind(GL_TEXTURE3);
    // Keep all active shadow samplers bound to complete comparison textures,
    // even before the lazy flashlight target has been needed for the first time.
    if (flashlightShadowMap_) flashlightShadowMap_->bind(GL_TEXTURE4);
    else shadowMap_->bind(GL_TEXTURE4);
    glActiveTexture(GL_TEXTURE0);
}

} // namespace viewer
