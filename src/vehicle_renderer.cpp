#include "renderer.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_appearance.hpp"
#include "vehicle_finish.hpp"
#include "vehicle_interior.hpp"
#include "vehicle_paint.hpp"
#include "vehicle_patch_renderer.hpp"
#include "ambient_occlusion.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
float remoteBeamRange(float preset, float distanceToLamps) {
    // The 2 m and 10 m beams already stop short of the foreground on distant cars.
    if (preset < 30.f) return preset;
    return glm::mix(preset, .5f * preset, glm::smoothstep(20.f, 40.f, distanceToLamps));
}

// Cache the same lattice as stainNoise in basic.frag. The entire fleet
// shares one 512 KiB texture. The grid covers the fitted panel coordinates
// at both the chip and scratch frequencies, including the Ural.
GLuint createVehicleNoise() {
    constexpr int width = 256, height = 1024;
    std::vector<float> noise(width * height);
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const int cell = (x - width/2) * 37 + (y - height/2) * 113;
        float h = glm::fract(float(cell) * .1031f);
        h *= h + 33.33f;
        noise[y*width + x] = glm::fract(h * (h + h));
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, width, height, 0, GL_RED, GL_FLOAT, noise.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return texture;
}
}

void Renderer::initializeVehicleInstances(ModelGPU& model, GLuint& buffer, bool body) {
    if (!buffer) glGenBuffers(1,&buffer);
    glBindBuffer(GL_ARRAY_BUFFER,buffer);
    const VehicleBodyInstance identity;
    const GLsizei stride = body ? sizeof(VehicleBodyInstance) : sizeof(glm::mat4);
    glBufferData(GL_ARRAY_BUFFER,stride,&identity,GL_STREAM_DRAW);
    for (const auto& mesh : model.meshes) {
        glBindVertexArray(mesh.vao);
        for (GLuint column = 0; column < 4; ++column) {
            const GLuint location = 4+column;
            glEnableVertexAttribArray(location);
            glVertexAttribPointer(location,4,GL_FLOAT,GL_FALSE,stride,
                                  reinterpret_cast<const void*>(column*sizeof(glm::vec4)));
            glVertexAttribDivisor(location,1);
        }
        if (body) {
            glEnableVertexAttribArray(8);
            glVertexAttribPointer(8,4,GL_FLOAT,GL_FALSE,stride,
                                  reinterpret_cast<const void*>(offsetof(VehicleBodyInstance,finish)));
            glVertexAttribDivisor(8,1);
        }
    }
    glBindVertexArray(0); glBindBuffer(GL_ARRAY_BUFFER,0);
}
void Renderer::releaseVehicleAssets() noexcept {
    resetVehicleVisibility();
    for (auto& item : vehicleAssets_) for (auto& lod : item.second) {
        if (lod.wheels) releaseModel(lod.wheels->geometry);
        releaseMeshes(lod.model); glDeleteBuffers(1,&lod.instanceBuffer);
    }
    vehicleAssets_.clear();
    vehicleTextures_.releaseFrom();
}
void Renderer::setVehicleAssets(const std::filesystem::path& directory, const CollisionWorld* ground) {
    releaseVehicleAssets();
    vehicleAssetDirectory_ = directory;
    vehicleSeatFits_ = loadPlayerSeatFits(directory.parent_path().parent_path() / "player/seats.json");
    vehiclePatches_ = ground ? std::make_unique<VehiclePatchRenderer>(shaderDirectory_,*ground) : nullptr;
    // The first vehicle upload can happen inside a live frame. Compile both
    // material variants here while the scene is still being set up.
    if (!directory.empty()) {
        for (auto* set : {&detailedMaterials_, &plainMaterials_})
            if (!set->vehicles.id) set->loadVehicles(shaderDirectory_);
        if (!vehicleNoise_) vehicleNoise_ = createVehicleNoise();
    }
}
const PlayerSeatFit* Renderer::drivingSeat() const {
    if (!vehicleDriver_ || *vehicleDriver_>=vehicleInstances_.size()) return nullptr;
    const auto& levels = *vehicleInstances_[*vehicleDriver_].lods;
    if (levels.empty() || !levels.front().interior) return nullptr;
    return &levels.front().interior->seat;
}
void Renderer::loadVehicleRenderAsset(const VehicleConfig& config) {
    const auto& id = config.id;
    if (vehicleModel_.meshes.empty()) {
        uploadModel(VehicleLayer::geometry(),vehicleModel_);
        initializeVehicleInstances(vehicleModel_,vehicleInstanceBuffer_);
    }
    if (vehicleAssets_.count(id)) return;
    auto& levels = vehicleAssets_[id];
    if (vehicleAssetDirectory_.empty()) return;
    auto sources = loadVehicleLods(vehicleAssetDirectory_,id,&config);
    const float paint = prepareVehiclePaint(sources,config);
    const auto fit = vehicleSeatFits_.find(id);
    const auto seat = fit==vehicleSeatFits_.end() ? PlayerSeatFit{1.05f} : fit->second;
    auto interior = prepareVehicleInterior(config,sources,seat);
    levels.reserve(sources.size());
    const auto firstTexture = vehicleTextures_.size();
    try {
        for (auto& source : sources) {
            levels.emplace_back();
            auto& level = levels.back();
            if (levels.size()==1) {
                if (auto rolling = prepareRollingWheels(source,config)) {
                    level.wheels = std::make_unique<CloseVehicleWheels>();
                    level.wheels->rolling = std::move(*rolling);
                }
                if (interior) {
                    // Keep the wheel tags and original shell draw ranges intact.
                    level.interior = std::make_unique<VehicleInteriorGPU>();
                    level.interior->seat = seat;
                    interior->cabin.material = interior->wheel.material = static_cast<int>(source.materials.size());
                    source.materials.emplace_back().doubleSided = true;
                    level.interior->cabinMesh = source.primitives.size();
                    source.primitives.push_back(std::move(interior->cabin));
                    level.interior->wheelMesh = source.primitives.size();
                    source.primitives.push_back(std::move(interior->wheel));
                }
            }
            uploadModel(source,level.model,nullptr,&vehicleTextures_);
            level.appearance = vehicleAppearance(id);
            level.damageFit = {.5f * config.bodyWidth.value_or(config.dimensions.x), .5f * config.dimensions.z,
                               2 * config.tireRadius - vehiclePivotHeight, float(levels.size() - 1)};
            if (levels.size()==1 && paint>0) {
                const auto finish = bakeVehicleFinish(config,level.wheels ? &level.wheels->rolling : nullptr);
                level.finishUV = finish.mapping;
                Texture sampler;
                sampler.wrapS = sampler.wrapT = GL_CLAMP_TO_EDGE;
                const auto& image = finish.image;
                if (vehicleTextures_.acquire(image,sampler,GL_RGBA8,1.f,level.finishMap)) {
                    glBindTexture(GL_TEXTURE_2D,level.finishMap);
                    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image.width,image.height,0,
                                 GL_RGBA,GL_UNSIGNED_BYTE,image.rgba.data());
                    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,sampler.wrapS);
                    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,sampler.wrapT);
                    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,sampler.minFilter);
                    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,sampler.magFilter);
                    glGenerateMipmap(GL_TEXTURE_2D);
                }
            } else if (levels.size()>1) {
                level.finishMap = levels.front().finishMap;
                level.finishUV = levels.front().finishUV;
            }
            level.paintLuminance = paint;
            level.masked = std::any_of(source.materials.begin(), source.materials.end(),
                [](const auto& material) { return material.alphaMode == "MASK"; });
            initializeVehicleInstances(level.model,level.instanceBuffer,true);
            level.draws = source.draws;
            if (level.wheels && level.wheels->rolling.rounded) {
                // White factor for linear rubber colors. Solid rims share
                // this batch and retain their double-sided material.
                auto& rubber = level.model.materials.emplace_back();
                rubber.doubleSided = level.wheels->rolling.rounded->faceMaterial < 0;
            }
            level.radius = std::max(2.6f,glm::length(glm::max(glm::abs(source.boundsMin),glm::abs(source.boundsMax))));
        }
    } catch (...) {
        for (auto& level : levels) { releaseMeshes(level.model); glDeleteBuffers(1,&level.instanceBuffer); }
        // A failed model can refer to textures still used by previous models.
        vehicleTextures_.releaseFrom(firstTexture);
        levels.clear(); throw;
    }
}
void Renderer::clearVehicleDraws() {
    for (auto& asset : vehicleAssets_) for (auto& level : asset.second) {
        level.transforms.clear();
        if (level.interior) {
            level.interior->cabins.clear();
            level.interior->wheels.clear();
        }
        level.articulated.clear();
        if (level.wheels) {
            level.wheels->transforms.clear();
            level.wheels->wheelPoses.clear();
        }
    }
    vehicleChassisTransforms_.clear(); vehicleWheelTransforms_.clear();
}

void Renderer::warmVehicleDraws() {
    // The driver can defer work until the first indexed draw of each LoD.
    // Reuse the instanced and glass paths for each loading program.
    clearVehicleDraws();
    const auto stats = vehicleStats_;
    for (auto& asset : vehicleAssets_) for (auto& lod : asset.second)
        lod.transforms.emplace_back();
    // Posed wheels use a mat4 instance stream without the body's finish
    // attribute. The fallback wheel VAO has that same layout at load time.
    vehicleWheelTransforms_.emplace_back(1.f);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT,viewport);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer_);
    glViewport(0,0,1,1);
    const glm::mat4 identity(1);
    glUniformMatrix4fv(viewLocation_,1,GL_FALSE,glm::value_ptr(identity));
    glUniformMatrix4fv(projectionLocation_,1,GL_FALSE,glm::value_ptr(identity));
    submitVehicleDraws(false);
    clearVehicleDraws();
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    glBindVertexArray(0);
    materialState_.reset();
    vehicleStats_ = stats;
}
void Renderer::drawVehicles(const glm::mat4& projectionView, bool shadowPass,
                            std::vector<VehicleGlass>* deferredGlass) {
    if (!vehicleSource_ || vehicleModel_.meshes.empty()) return;
    const auto query = vehicleRangeLimited_ ? vehicleVisibility_.query(projectionView,vehicleRange_,visibleVehicles_) :
                                             vehicleVisibility_.query(projectionView,visibleVehicles_);
    if (!shadowPass) { vehicleStats_.testedNodes = query.testedNodes; vehicleStats_.testedInstances = query.testedInstances; }
    if (vehicleRangeLimited_ && vehicleDriver_ && *vehicleDriver_ < vehicleInstances_.size()) {
        const auto id = *vehicleDriver_;
        if (std::find(visibleVehicles_.begin(),visibleVehicles_.end(),id) == visibleVehicles_.end() &&
            Frustum(projectionView).intersects(vehicleBounds_[id].minimum,vehicleBounds_[id].maximum)) visibleVehicles_.push_back(id);
    }
    clearVehicleDraws();
    for (auto id : visibleVehicles_) {
        auto& instance = vehicleInstances_[id];
        const auto detail = vehicleRangeLimited_ ? instance.detail : VehicleDetail{};
        if (!detail.visible) continue;
        const bool prepared = !instance.lods->empty();
        const auto minimumLevel = skipHighestDetail_ ? std::size_t(1) : std::size_t(0);
        const auto level = prepared ? std::min(std::max(detail.level, minimumLevel), instance.lods->size()-1) : 0;
        if (!shadowPass) ++vehicleStats_.levels[level];
        const float distance = glm::distance(instance.center,vehicleEye_);
        if (!shadowPass && ambientOcclusion_ && ambientOcclusion_->quality() == AmbientOcclusionQuality::BakedCars)
            ambientOcclusion_->addVehicle(instance.chassis, vehicleSource_->config(id).dimensions, vehiclePivotHeight);
        if (!shadowPass && vehiclePatches_ && prepared && distance < VehiclePatchRenderer::range) {
            const auto* close = instance.lods->front().wheels.get();
            vehiclePatches_->add(id,instance.revision,distance,vehicleSource_->config(id),
                                  instance.chassis,instance.wheels,close ? &close->rolling : nullptr,instance.engineSmoke,
                                  vehicleSource_->panelLayout(id),instance.panels.state,cosmeticDetail_ >= CosmeticDetail::Cached);
        }
        if (prepared) {
            auto& lod = (*instance.lods)[level];
            // Physical range is independent of scope zoom and forced LOD0.
            const float radius = instance.closeWheels ? 22.f : 18.f;
            instance.closeWheels = lod.wheels && distance < radius;
            auto& near = instance.lods->front();
            const bool inside = !shadowPass && cameraInCabin_ && vehicleDriver_==id;
            if (inside!=instance.panels.inside)
                instance.panels.update(vehicleSource_->panelLayout(id),instance.panels.state,inside);
            const bool articulated=!instance.panels.passes.empty();
            if (articulated) lod.articulated.push_back(id);
            // The camera's own cockpit is drawn separately. Keep every other
            // cabin (including the occupied car in shadow passes) batched.
            if (!inside && near.interior && (distance < near.radius || (articulated && level <= 1))) {
                auto& interior = *near.interior;
                interior.cabins.push_back({instance.chassis,{}});
                interior.wheels.push_back({steeringWheelTransform(id),{}});
            }
            if (!instance.closeWheels || (instance.wheelsAtRest && !lod.wheels->rolling.rounded)) {
                if (!articulated) lod.transforms.push_back({instance.chassis,instance.finish});
                continue;
            }
            auto& wheels = *lod.wheels;
            if (wheels.geometry.meshes.empty()) {
                std::vector<Primitive> geometry;
                if (wheels.rolling.rounded) {
                    geometry = roundedVehicleWheel(*wheels.rolling.rounded);
                    geometry.front().material = static_cast<int>(lod.model.materials.size()-1);
                } else {
                    geometry.push_back(rollingWheelMesh(wheels.rolling));
                }
                uploadMeshes(geometry,wheels.geometry);
                initializeVehicleInstances(wheels.geometry,lod.instanceBuffer);
                ++vehicleStats_.wheelUploads;
                ++vehicleStats_.residentWheelSets;
            }
            appendRollingWheels(wheels.rolling,instance.chassis,instance.wheels,wheels.wheelPoses);
            if (!shadowPass) {
                if (wheels.rolling.rounded) ++vehicleStats_.roundedWheelCars;
                if (!instance.wheelsAtRest) ++vehicleStats_.posedWheelCars;
            }
            wheels.used = true;
            if (!articulated) wheels.transforms.push_back({instance.chassis,instance.finish});
        } else {
            vehicleChassisTransforms_.push_back(instance.chassis);
            vehicleWheelTransforms_.insert(vehicleWheelTransforms_.end(),instance.wheels.begin(),instance.wheels.end());
        }
    }
    submitVehicleDraws(shadowPass,deferredGlass);
}

glm::mat4 Renderer::steeringWheelTransform(std::size_t id) const {
    const auto& car = vehicleInstances_[id];
    const auto& seat = car.lods->front().interior->seat;
    const auto eye = vehicleSource_->config(id).seats.front().eyePosition;
    const float steer = frontAxleSteering(glm::mat3(car.chassis),car.wheels);
    return car.chassis * seat.wheelTransform(eye,steer);
}

void Renderer::drawCockpit(const SceneBeams* lighting) {
    const auto& car = vehicleInstances_[*vehicleDriver_];
    const auto& lod = car.lods->front();
    const auto& cabin = *lod.interior;
    const auto& trim = lod.model.meshes[cabin.cabinMesh];
    const auto& wheel = lod.model.meshes[cabin.wheelMesh];
    glUniform1i(animatedLocation_,GL_FALSE);
    glUniform1i(treeCanopyLocation_,GL_FALSE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);

    // The car body blocks its own headlight beam. Usually this removes all
    // vehicle lighting here. In traffic mute just the driver's beam so that
    // other cars, rear lamps and handheld lights still reach the interior.
    const bool omit = lighting && vehicleLighting_ && lighting->driverHeadlights;
    const bool onlyBeam = omit && lighting->headlightCount == 1 && !lighting->rearLampGroupCount;
    if (onlyBeam) glUniform3f(beamRangesLocation_, lighting->flashlightFar, 0.f, 0.f);
    else if (omit) glUniform4f(headlightBeams_, 0.f, 0.f, 0.f, 0.f);
    drawVehicleMesh(lod.model,trim,car.chassis,false);
    drawVehicleMesh(lod.model,wheel,steeringWheelTransform(*vehicleDriver_),false);
    if (onlyBeam)
        glUniform3f(beamRangesLocation_, lighting->flashlightFar, lighting->headlightNear, lighting->headlightFar);
    else if (omit)
        glUniform4fv(headlightBeams_, 1, glm::value_ptr(lighting->headlights[0].origin));
    if (!lighting) vehicleStats_.cockpitDepthTriangles = (trim.count + wheel.count) / 3;
}

void Renderer::drawVehicleMesh(const ModelGPU& model, const MeshGPU& mesh, const glm::mat4& transform,
                               bool shadowPass, bool twoSided) {
    glUniform1i(instancedLocation_,GL_FALSE);
    applyMaterial(model,mesh.material,glm::determinant(glm::mat3(transform)) < 0);
    if (twoSided) glDisable(GL_CULL_FACE);
    const auto normal = glm::transpose(glm::inverse(glm::mat3(transform)));
    glUniformMatrix4fv(modelLocation_,1,GL_FALSE,glm::value_ptr(transform));
    glUniformMatrix3fv(normalLocation_,1,GL_FALSE,glm::value_ptr(normal));
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr);
    if (!shadowPass) {
        ++vehicleStats_.drawCalls;
        vehicleStats_.triangles += static_cast<std::size_t>(mesh.count)/3;
    }
}

void Renderer::setVehicleAppearance(const VehicleAppearance* fit, glm::vec4 damageFit) {
    if (!fit) {
        glUniform4f(vehicleWindows_,0,0,0,0);
        return;
    }
    glUniform4fv(vehicleWindows_,1,glm::value_ptr(fit->windows));
    glUniform4fv(vehicleDamageFit_,1,glm::value_ptr(damageFit));
    glUniform4fv(headlightLens_,1,glm::value_ptr(fit->headlight));
    glUniform4fv(brakeLens_,1,glm::value_ptr(fit->brake));
    glUniform4fv(reverseLens_,1,glm::value_ptr(fit->reverse));
    glUniform2f(rearPanel_,fit->centerX,fit->rearZ);
}

void Renderer::setVehiclePass(const VehiclePanelDraws* panels,std::size_t pass) {
    if (!panels) {
        glUniform3f(vehiclePass_,0,0,0);
        return;
    }
    const auto& p=panels->passes[pass];
    if (!panels->cuts.empty())
        glUniform4fv(vehicleCuts_,static_cast<GLsizei>(panels->cuts.size()),glm::value_ptr(panels->cuts.front()));
    glUniform3f(vehiclePass_,float(panels->cuts.size()),p.id,p.minY);
}

void Renderer::drawVehicleGlass(std::vector<VehicleGlass>& glass) {
    if (glass.empty()) return;
    const bool cutout=activeBasicProgram_==materials_->vehicles.id &&
        std::any_of(glass.begin(),glass.end(),[](const auto& g){return g.panels;});
    if (cutout) selectBasicShader();
    std::stable_sort(glass.begin(),glass.end(),[](const auto& a,const auto& b) {return a.distance > b.distance;});
    glUniform1i(animatedLocation_,GL_FALSE);
    glUniform1i(treeCanopyLocation_,GL_FALSE);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    // The Passat includes transparent covers over its rear lights. Restore
    // their own switches after sorting glass from different cars together.
    const VehicleGlass* active = nullptr;
    const VehiclePanelDraws* panels=nullptr;
    for (const auto& draw : glass) {
        // Consecutive panes may share a model but use different deformation LoDs.
        if (!active || active->appearance != draw.appearance || active->damageFit != draw.damageFit) {
            active = &draw;
            setVehicleAppearance(draw.appearance,draw.damageFit);
        }
        if (draw.panels || panels) setVehiclePass(draw.panels,draw.pass);
        panels=draw.panels;
        glUniform4fv(vehicleFinish_,1,glm::value_ptr(draw.finish));
        drawVehicleMesh(*draw.model,draw.model->meshes[draw.primitive],draw.transform,false,draw.pass!=0);
    }
    if (panels) setVehiclePass(nullptr);
    setVehicleAppearance(nullptr);
    vehicleStats_.transparentDrawCalls += glass.size();
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glFrontFace(GL_CCW);
    if (cutout) bindBasicProgram(materials_->vehicles);
}

void Renderer::submitVehicleDraws(bool shadowPass, std::vector<VehicleGlass>* deferredGlass) {
    glUniform1i(animatedLocation_,GL_FALSE); glUniform1i(treeCanopyLocation_,GL_FALSE);
    glDisable(GL_BLEND); glDepthMask(GL_TRUE);
    const auto upload = [&](GLuint buffer,const auto& transforms) {
        if (!vehicleInstancing_ || transforms.empty()) return;
        glBindBuffer(GL_ARRAY_BUFFER,buffer);
        const auto size = static_cast<GLsizeiptr>(transforms.size()*sizeof(transforms.front()));
        // Orphan so a new pass/frame does not wait for an earlier GPU draw.
        glBufferData(GL_ARRAY_BUFFER,size,nullptr,GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER,0,size,transforms.data());
    };
    const auto batch = [&](const ModelGPU& model,const MeshGPU& mesh,const glm::mat4& local,
                           const auto& transforms) {
        if (transforms.empty()) return;
        if (!vehicleInstancing_) {
            for (const auto& transform : transforms) {
                if constexpr (std::is_same_v<std::decay_t<decltype(transform)>,VehicleBodyInstance>) {
                    glUniform4fv(vehicleFinish_,1,glm::value_ptr(transform.finish));
                    drawVehicleMesh(model,mesh,transform.transform*local,shadowPass);
                } else drawVehicleMesh(model,mesh,transform*local,shadowPass);
            }
            return;
        }
        glUniform1i(instancedLocation_,GL_TRUE);
        applyMaterial(model,mesh.material,glm::determinant(glm::mat3(local)) < 0);
        glUniformMatrix4fv(modelLocation_,1,GL_FALSE,glm::value_ptr(local));
        glBindVertexArray(mesh.vao);
        glDrawElementsInstanced(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr,static_cast<GLsizei>(transforms.size()));
        if (!shadowPass) {
            ++vehicleStats_.drawCalls; ++vehicleStats_.instancedDrawCalls;
            vehicleStats_.triangles += static_cast<std::size_t>(mesh.count)/3*transforms.size();
        }
    };
    std::vector<VehicleGlass> immediate;
    auto& transparent = deferredGlass ? *deferredGlass : immediate;
    GLuint boundFinish = 0;
    const auto submit = [&](VehicleLodGPU& lod, const std::vector<VehicleBodyInstance>& transforms, bool close) {
        const auto posedWheels=[&](const VehicleRenderInstance& car) {
            return car.closeWheels && (!car.wheelsAtRest || lod.wheels->rolling.rounded);
        };
        const bool panels=std::any_of(lod.articulated.begin(),lod.articulated.end(),
            [&](auto id){return posedWheels(vehicleInstances_[id])==close;});
        if (transforms.empty() && !panels) return;
        upload(lod.instanceBuffer,transforms);
        const bool mask = close && lod.wheels->rolling.frontWheelWell.w>0;
        // A wheel cutout or alpha mask must still reject pixels before they write depth.
        const bool cutout = (mask || lod.masked || panels) && activeBasicProgram_ == materials_->vehicles.id;
        if (cutout) {
            selectBasicShader();
            glUniform1i(animatedLocation_,GL_FALSE);
            glUniform1i(treeCanopyLocation_,GL_FALSE);
        }
        if (lod.appearance) {
            setVehicleAppearance(lod.appearance,lod.damageFit);
            if (!shadowPass && cosmeticDetail_ != CosmeticDetail::Off && lod.finishMap) {
                if (lod.finishMap != boundFinish) {
                    glActiveTexture(GL_TEXTURE0 + vehicleFinishUnit);
                    glBindTexture(GL_TEXTURE_2D,lod.finishMap);
                    glActiveTexture(GL_TEXTURE0);
                    boundFinish = lod.finishMap;
                }
                glUniform4fv(vehicleFinishUV_,1,glm::value_ptr(lod.finishUV));
            }
        }
        if (mask) glUniform4fv(wheelWellLocation_,1,glm::value_ptr(lod.wheels->rolling.frontWheelWell));
        const auto drawBody=[&](const auto& draw, const VehicleRenderInstance* car, std::size_t pass, const glm::mat4& panel) {
            if (close && isVehicleWheelDraw(draw)) return;
            auto mesh = lod.model.meshes[draw.primitive];
            // Omit only the trailing tire indices on shared atlas draws.
            if (close && draw.primitive==0 && lod.wheels->rolling.bodyIndices)
                mesh.count = static_cast<GLsizei>(lod.wheels->rolling.bodyIndices);
            const bool blend=material(lod.model,mesh.material).alphaMode == "BLEND";
            if (car) {
                if (blend && shadowPass) return;
                const auto world = panel * draw.transform;
                if (!blend) drawVehicleMesh(lod.model,mesh,world,shadowPass,pass!=0);
                else {
                    const auto delta=glm::vec3(world*glm::vec4(mesh.center,1))-vehicleEye_;
                    transparent.push_back({&lod.model,draw.primitive,world,glm::dot(delta,delta),
                        lod.appearance,car->finish,lod.damageFit,&car->panels,pass});
                }
            } else if (blend) {
                if (!shadowPass) for (const auto& transform : transforms) {
                    const auto world = transform.transform*draw.transform;
                    const auto center = glm::vec3(world*glm::vec4(mesh.center,1));
                    transparent.push_back({&lod.model,draw.primitive,world,glm::dot(center-vehicleEye_,center-vehicleEye_),
                                           lod.appearance,transform.finish,lod.damageFit});
                }
            } else batch(lod.model,mesh,draw.transform,transforms);
        };
        if (!transforms.empty()) for (const auto& draw:lod.draws) drawBody(draw, nullptr, 0, glm::mat4(1));
        // Keep the entire untouched population instanced. Only redraw the
        // original shell for leaves that have actually moved on this car.
        for (auto id:lod.articulated) {
            const auto& car=vehicleInstances_[id];
            if (posedWheels(car)!=close) continue;
            glUniform4fv(vehicleFinish_,1,glm::value_ptr(car.finish));
            for (std::size_t pass=0;pass<car.panels.passes.size();++pass) {
                setVehiclePass(&car.panels,pass);
                const auto panel = car.chassis * car.panels.passes[pass].transform;
                for (const auto& draw:lod.draws) drawBody(draw, &car, pass, panel);
            }
        }
        if (panels) setVehiclePass(nullptr);
        if (lod.appearance) setVehicleAppearance(nullptr);
        if (mask) glUniform4f(wheelWellLocation_,0,0,0,0);
        if (close) {
            const auto& wheels = *lod.wheels;
            upload(lod.instanceBuffer,wheels.wheelPoses);
            for (const auto& mesh : wheels.geometry.meshes)
                batch(lod.model,mesh,glm::mat4(1),wheels.wheelPoses);
        }
        if (cutout) {
            glUniform1i(instancedLocation_,GL_FALSE);
            bindBasicProgram(materials_->vehicles);
        }
    };
    for (auto& asset : vehicleAssets_) for (auto& lod : asset.second) {
        submit(lod,lod.transforms,false);
        if (lod.wheels) submit(lod,lod.wheels->transforms,true);
        if (lod.interior && !lod.interior->cabins.empty()) {
            const auto& interior = *lod.interior;
            upload(lod.instanceBuffer,interior.cabins);
            batch(lod.model,lod.model.meshes[interior.cabinMesh],glm::mat4(1),interior.cabins);
            upload(lod.instanceBuffer,interior.wheels);
            batch(lod.model,lod.model.meshes[interior.wheelMesh],glm::mat4(1),interior.wheels);
        }
    }
    upload(vehicleInstanceBuffer_,vehicleChassisTransforms_);
    batch(vehicleModel_,vehicleModel_.meshes[0],glm::mat4(1),vehicleChassisTransforms_);
    upload(vehicleInstanceBuffer_,vehicleWheelTransforms_);
    batch(vehicleModel_,vehicleModel_.meshes[1],glm::mat4(1),vehicleWheelTransforms_);
    if (!deferredGlass) drawVehicleGlass(immediate);
    if (boundFinish) {
        glActiveTexture(GL_TEXTURE0 + vehicleFinishUnit);
        glBindTexture(GL_TEXTURE_2D,0);
        glActiveTexture(GL_TEXTURE0);
    }
    glUniform1i(instancedLocation_,GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER,0); glFrontFace(GL_CCW);
}

void Renderer::addVehicleLights(SceneBeams& beams, std::size_t index, glm::vec3 eye, const Frustum& frustum) const {
    const auto car = headlightVehicles_[index];
    const auto pose = vehicleSource_->pose(car);
    const auto& box = pose.chassis;
    const auto& config = vehicleSource_->config(car);
    const auto include = [&](float nearest, float farthest) {
        beams.headlightNear = std::min(beams.headlightNear, nearest);
        beams.headlightFar = std::max(beams.headlightFar, farthest);
    };

    const bool occupied = vehicleDriver_ == car; // Local driver or passenger.
    const bool headlights = (occupied || remoteHeadlightRange_ > 0) && !pose.damage.wrecked();
    const bool rearLights = vehicleLighting_ && (pose.brakeLights || pose.reverseLights);
    if (!headlights && !rearLights) return;
    // Determine the source from damage before culling. Looking past one
    // lens must never shift or dim the beam cast by two working lamps.
    auto* lenses = &beams.headlightLenses[2 * beams.headlightCount];
    glm::vec3 origin(0);
    int working = 0;
    for (std::size_t side = 0; side < config.headlights.size(); ++side) {
        const auto position = box.center + box.rotation * config.headlights[side];
        const auto corner = side == 0 ? VehicleDamage::FrontLeft : VehicleDamage::FrontRight;
        const bool enabled = headlights && pose.damage.level(corner) < 3;
        lenses[side] = glm::vec4(position, enabled ? 1.f : 0.f);
        if (enabled) {
            origin += position;
            ++working;
        }
    }
    if (working) {
        origin /= float(working);
        const auto gap = config.headlights[1] - config.headlights[0];
        const float spread = working == 2 ? 5.5f * glm::dot(gap, gap) : 0.f;
        const auto direction = box.rotation * glm::normalize(glm::vec3(0, -.055f, -1));
        const auto down = box.rotation * glm::normalize(glm::vec3(0, -1, .055f));
        // Measure from the working lamps so the same rule applies on foot.
        const auto offset = origin - eye;
        const float distance = glm::length(offset);
        const float range = occupied ? remoteHeadlightRanges.back() : remoteBeamRange(remoteHeadlightRange_, distance);
        SceneBeams::HeadlightBeam beam{{origin, range}, {direction, float(working)}, {down, spread}};
        if (vehicleLighting_ && weather_.rain > 0.f) beams.rainHeadlights[index] = beam;

        // Enclose both the widened first 8 m and the ordinary 25 degree
        // cone. At the near end allow the larger of the downward and lateral
        // scales in headlight.glsl, rounding tan(25 degrees) upwards.
        constexpr float behind = .5f; // Near edge of the soft ramp in headlight.glsl.
        constexpr float slope = .467f;
        const float nearRadius = slope * std::max(6.1f, std::sqrt(10.2f + spread));
        // The 2 m preset ends inside the widened part of the beam.
        const bool visible = vehicleLighting_ && (range <= 2.f
            ? frustum.intersectsSphere(origin, range)
            : frustum.intersectsCone(origin - behind * direction, direction, range + behind,
                                     range * slope, nearRadius));
        if (visible) {
            // A chase camera can skip everything before the ramp. Allow 1 cm
            // for rounding, just as at the frustum planes.
            const float start = glm::dot(offset, direction) - behind - .01f;
            include(std::max(distance - range, start), distance + range);
        } else beam.origin.w = 0.f;
        // The emissive lens can extend .55 m behind the lamp plus a .36 m
        // radius. Keep it even if projected vehicle lighting is disabled.
        const auto visibleLens = [&](glm::vec4 lens) {
            return lens.w > 0.f && frustum.intersectsSphere(glm::vec3(lens), .91f);
        };
        if (visible || visibleLens(lenses[0]) || visibleLens(lenses[1])) {
            if (occupied) beams.driverHeadlights = true;
            beams.headlights[beams.headlightCount++] = beam;
        }
    }

    if (!rearLights) return;
    constexpr float rearRange = 2.f;
    const auto* fit = vehicleAppearance(config.id);
    if (!fit) return;
    const float z = config.dimensions.z * .5f + .06f;
    const float y = pose.reverseLights ? fit->reverse.y : fit->brake.y;
    const auto center = box.center + box.rotation * glm::vec3(fit->centerX, y, z);
    float radius = 0.f;
    const int first = 4 * beams.rearLampGroupCount;
    int mask = 0;
    for (int side = 0; side < 2; ++side) {
        if (pose.damage.level(side == 0 ? VehicleDamage::RearLeft : VehicleDamage::RearRight) == 3) continue;
        const auto add = [&](int pair, glm::vec4 lens) {
            const glm::vec3 local(fit->centerX + (side == 0 ? -lens.x : lens.x), lens.y, z);
            const auto position = box.center + box.rotation * local;
            // An off-screen lamp can still light the road at the edge of the view.
            if (!frustum.intersectsSphere(position, rearRange)) return;
            const int lamp = 2 * pair + side;
            beams.rearLamps[first + lamp] = glm::vec4(position, 0.f);
            mask |= 1 << lamp;
            radius = std::max(radius, glm::distance(center, position) + rearRange);
            const float distance = glm::distance(eye, position);
            include(distance - rearRange, distance + rearRange);
        };
        if (pose.brakeLights) add(0, fit->brake);
        if (pose.reverseLights) add(1, fit->reverse);
    }
    if (mask) {
        // The four spare W components carry the common rear direction and
        // enabled bits in brake L/R, reverse L/R order, even with no front beam.
        const auto rear = box.rotation * glm::normalize(glm::vec3(0, -.055f, 1));
        for (int i = 0; i < 3; ++i) beams.rearLamps[first + i].w = rear[i];
        beams.rearLamps[first + 3].w = float(mask);
        beams.rearLampBounds[beams.rearLampGroupCount++] = glm::vec4(center, radius * radius);
    }
}

void Renderer::applyVehicleLights(const SceneBeams& beams) {
    if (headlightCountLocation_ < 0) return;
    const auto count = beams.headlightCount;
    glUniform1i(headlightCountLocation_, count);
    glUniform1i(rearLampGroupCount_, beams.rearLampGroupCount);
    if (count > 0) {
        static_assert(sizeof(SceneBeams::HeadlightBeam) == 3 * sizeof(glm::vec4));
        glUniform4fv(headlightBeams_, 3 * count, glm::value_ptr(beams.headlights[0].origin));
        if (headlightLenses_ >= 0)
            glUniform4fv(headlightLenses_, 2 * count, glm::value_ptr(beams.headlightLenses[0]));
    }
    if (beams.rearLampGroupCount) {
        glUniform4fv(rearLampBounds_, beams.rearLampGroupCount, glm::value_ptr(beams.rearLampBounds[0]));
        glUniform4fv(rearLamps_, 4 * beams.rearLampGroupCount, glm::value_ptr(beams.rearLamps[0]));
    }
}
} // namespace viewer
