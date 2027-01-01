#include "renderer.hpp"
#include "file_fingerprint.hpp"
#include "vegetation_ktx.hpp"
#include <iostream>
#include "zombie_instance_stream.hpp"
#include "gpu_buildings.hpp"
#include "building_vertex_buffer.hpp"
#include "gpu_trees.hpp"
#include "crop_renderer.hpp"
#include "vegetation_cache.hpp"
#include "ambient_occlusion.hpp"
#include "visibility_buffer.hpp"
#include "surface_buffer.hpp"
#include "world_shading.hpp"
#include "terrain_shading.hpp"
#include "camera_occlusion.hpp"
#include "terrain_horizon.hpp"
#include "scenery_occlusion.hpp"
#include "scenery_atlas.hpp"
#include "tunnel_vision.hpp"
#include "frame_stage_profile.hpp"
#include "particle_draw_state.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "window_quads.hpp"
#include "rain_renderer.hpp"
#include "flashlight_dust.hpp"
#include "sky_renderer.hpp"
#include "streetlight_renderer.hpp"
#include "fog_patch_renderer.hpp"
#include "wind_debris_renderer.hpp"
#include "vehicle_patch_renderer.hpp"
#include "blood_mist_renderer.hpp"
#include "liquid_renderer.hpp"
#include "paint_renderer.hpp"
#include "binding_renderer.hpp"
#include "grip_renderer.hpp"
#include "fire_renderer.hpp"
#include "shader_program.hpp"
#include "ground_detail.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <chrono>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr GLint vehicleNoiseUnit = 11; // World shading uses unit 10.

bool hasTextureExtension(std::string_view extension) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint index = 0; index < count; ++index) {
        const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, index));
        if (name == extension) return true;
    }
    return false;
}

float surfaceAnisotropy() {
    if (!hasTextureExtension("GL_EXT_texture_filter_anisotropic") &&
        !hasTextureExtension("GL_ARB_texture_filter_anisotropic")) return 1;
    GLfloat maximum = 1;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maximum);
    return std::min(4.0f, maximum);
}
} // namespace

// Keep the existing single guard for local ground effects on ordinary frames.
struct Renderer::GroundEffects {
    std::unique_ptr<FogPatchRenderer> fog;
    std::unique_ptr<WindDebrisRenderer> debris;
};

Renderer::Renderer(const Model& model, const std::filesystem::path& shaderDirectory,
                   const TreeLayer* trees, const ZombieLayer* zombies, const ForestLayer* forests, const DogLayer* dogs,
                   bool treeWind, WindowGeometry windows, int sunShadowResolution)
    : shaderDirectory_(shaderDirectory), shadowMap_(std::make_unique<ShadowMap>(sunShadowResolution)),
      sceneVisibility_(model) {
    try {
        weather_.wind = treeWind ? 1.f : 0.f;
        clipControl_ = sceneClipControl();
        if (clipControl_) sceneDepthMode_ = SceneDepthMode::Reversed32;
        fallback_.baseColor = glm::vec4(0.65f, 0.68f, 0.72f, 1.0f);
        if (windows == WindowGeometry::Procedural) windowQuads_ = std::make_unique<WindowQuadBuffer>();
        buildingNormals_ = std::make_unique<BuildingNormalTable>();
        uploadModel(model, model_);
        std::vector<VisibilityBounds> waterBounds;
        for (const auto& source : model.draws) {
            const auto& mesh = model_.meshes.at(source.primitive);
            DrawGPU draw{source.primitive, source.transform, glm::inverseTranspose(glm::mat3(source.transform)),
                         glm::vec3(source.transform * glm::vec4(mesh.center, 1.0f)), glm::determinant(glm::mat3(source.transform)) < 0};
            draw.buildingDetail = source.detailDistance > 0.0f && !source.lowDetail;
            draw.wallFloor = source.buildingFloor.value_or(0.f);
            draw.terrain = source.name.rfind("terrain", 0) == 0;
            draw.road = source.name.rfind("roads_", 0) == 0;
            draw.railway = source.name.rfind("railways_", 0) == 0;
            if (draw.terrain) draw.surface = GroundSurface::Grass;
            else if (source.name == "roads_asphalt" || source.name == "roads_procedural_asphalt") {
                draw.surface = GroundSurface::Asphalt;
                asphaltSources_.push_back(sceneDraws_.size());
            } else if (source.name == "roads_dirt") draw.surface = GroundSurface::Dirt;
            else if (source.name == "roads_gravel") draw.surface = GroundSurface::Gravel;
            else if (source.name.rfind("water_surface_", 0) == 0) {
                draw.surface = GroundSurface::Water;
                recordWaterFaces(sceneDraws_.size(), model.primitives.at(source.primitive), draw, waterBounds);
            }
            if (draw.surface != GroundSurface::None && draw.surface != GroundSurface::Water) {
                if (!groundDetail_) groundDetail_ = std::make_unique<GroundDetail>();
                if (!groundDetail_->textures[static_cast<int>(draw.surface)])
                    groundDetail_->uploadTexture(draw.surface, shaderDirectory);
            }
            sceneDraws_.push_back(draw);
        }
        uploadBuildingBatches(model);
        buildingNormals_->finish();
        waterIndex_ = VisibilityIndex(waterBounds);
        if (groundDetail_) groundDetail_->init(shaderDirectory);
        // Compile both sets before play, including the shaders used by distant scenery.
        const bool buildings = groundDetail_ && !buildingVisibility_.empty();
        const bool terrain = groundDetail_ && groundDetail_->textures[static_cast<int>(GroundSurface::Grass)];
        for (auto* set : {&detailedMaterials_, &plainMaterials_})
            set->loadScene(shaderDirectory, !model.draws.empty(), buildings, terrain);
        if (terrain || (trees && !trees->instances.empty())) {
            static_assert(SunReceiverRegion::edgeCount == 16, "Match uFootprint in sun_depth.vert");
            sunDepth_.id = createShaderProgram(shaderDirectory / "sun_depth.vert", shaderDirectory / "sun_depth.frag");
            sunDepth_.uniforms = BasicShaderUniforms(sunDepth_.id);
            sunMaskLocation_ = glGetUniformLocation(sunDepth_.id, "uInitializeMask");
            sunFootprintLocation_ = glGetUniformLocation(sunDepth_.id, "uFootprint");
            glGenVertexArrays(1, &sunMaskVao_);
        }
        static_cast<BasicShaderUniforms&>(*this) = materials_->general.uniforms;
        if (terrain) terrainShading_ = std::make_unique<TerrainShading>(shaderDirectory, MaterialPrograms::terrainDefines());
        visibleScene_.reserve(sceneDraws_.size());
        opaqueScene_.reserve(sceneDraws_.size());
        transparentScene_.reserve(sceneDraws_.size());
        sceneStats_.total = sceneDraws_.size();
        prepareDistantScene(model);
        std::vector<VisibilityBounds> treeBounds;
        if (trees) treeBounds = uploadTrees(*trees, forests);
        if (!treeInstances_.empty()) {
            std::string defines = "#define TREE_CARDS 1\n#define ZOMBIE_WOUNDS 0";
            if (treeWind) defines += "\n#define TREE_WIND 1";
            treeProgram_ = createShaderProgram(shaderDirectory / "basic.vert", shaderDirectory / "basic.frag", defines);
            treeUniforms_ = BasicShaderUniforms(treeProgram_);
            uploadTreeRecords(defines);
            if (treeWind) {
                treeWindLocation_ = glGetUniformLocation(treeProgram_, "uTreeWind");
                // Include the maximum shear in both full-card and billboard visibility.
                const glm::vec3 margin(maxTreeBend, 0, maxTreeBend);
                for (auto* bounds : {&treeBounds, &treeAuthoredBounds_}) {
                    for (auto& box : *bounds) {
                        box.minimum -= margin;
                        box.maximum += margin;
                    }
                }
            }
        }
        treeCacheBounds_ = treeBounds;
        treeDepthOrder_ = TreeDepthOrder(treeAuthoredBounds_);
        if (forests) uploadForests(*forests);
        if (trees || forests) {
            const std::vector<TreeInstance> empty;
            treeVisibility_ = ForestTreeVisibility(trees ? trees->instances : empty, forestPatches_, treeBounds);
            treeAuthoredVisibility_ = ForestTreeVisibility(trees ? trees->instances : empty, forestPatches_, treeAuthoredBounds_);
        }
        if (zombies) uploadZombies(*zombies);
        if (dogs) uploadDogs(*dogs);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glGenFramebuffers(1, &framebuffer_);
        glGenTextures(1, &colorBuffer_);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glDisable(GL_FRAMEBUFFER_SRGB);
        checkErrors("model upload");
    } catch (...) {
        release();
        throw;
    }
}

bool Renderer::SharedTextures::acquire(const ImageData& image, const Texture& sampler,
                                      GLint format, GLfloat anisotropy, GLuint& binding) {
    // glTF image indices are local. Fingerprint the final RGBA bytes, including
    // paint edits, so a later model can reuse a texture after its pixels are gone.
    auto digest = dataSha256({reinterpret_cast<const char*>(image.rgba.data()), image.rgba.size()});
    for (const auto& s : entries) {
        if (s.format == format && s.anisotropy == anisotropy &&
            s.sampler.minFilter == sampler.minFilter && s.sampler.magFilter == sampler.magFilter &&
            s.sampler.wrapS == sampler.wrapS && s.sampler.wrapT == sampler.wrapT &&
            s.width == image.width && s.height == image.height && s.digest == digest) {
            binding = s.name;
            return false;
        }
    }
    entries.push_back({std::move(digest), image.width, image.height, sampler, format, anisotropy});
    glGenTextures(1, &entries.back().name);
    binding = entries.back().name;
    return true;
}

void Renderer::SharedTextures::releaseFrom(std::size_t first) noexcept {
    while (entries.size() > first) {
        glDeleteTextures(1, &entries.back().name);
        entries.pop_back();
    }
}

void Renderer::uploadModel(const Model& model, ModelGPU& destination,
                           const std::vector<Primitive>* geometry, SharedTextures* shared,
                           const PreparedVegetation* prepared, PlantPaint paint) {
    materialState_.reset(); // Uploads may replace the unit-0 binding during a draw.
    destination.materials = model.materials;
    GLint maximumTexture = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximumTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    destination.textures.resize(model.textures.size());
    std::vector<bool> fenceTextures(model.textures.size(), false);
    std::vector<bool> wallPatterns(model.textures.size(), false);
    for (auto& material : destination.materials) {
        if (material.baseColorTexture < 0 ||
            static_cast<std::size_t>(material.baseColorTexture) >= fenceTextures.size()) continue;
        const auto textureIndex = static_cast<std::size_t>(material.baseColorTexture);
        if (material.wallFinish != WallFinish::None) wallPatterns[textureIndex] = true;
        if (material.minifiedAlphaCutoff <= 0) continue;
        fenceTextures[textureIndex] = true;
        const int imageIndex = model.textures[textureIndex].image;
        if (imageIndex < 0 || static_cast<std::size_t>(imageIndex) >= model.images.size()) continue;
        const auto& rgba = model.images[static_cast<std::size_t>(imageIndex)].rgba;
        if (rgba.empty()) continue;
        double alphaSum = 0;
        for (std::size_t pixel = 3; pixel < rgba.size(); pixel += 4) alphaSum += rgba[pixel];
        const float averageOpacity = static_cast<float>(alphaSum / (255.0 * (rgba.size() / 4))) * material.baseColor.a;
        // Tightly spaced posts make denser masks. Keep their distant floor
        // above the averaged opacity as well, without raising the source cutoff.
        material.minifiedAlphaCutoff = std::min(material.alphaCutoff,
            std::max(material.minifiedAlphaCutoff, averageOpacity + .05f));
    }
    const bool crops = &destination == &cropModel_;
    const bool oblique = crops || std::any_of(fenceTextures.begin(),fenceTextures.end(),[](bool fence) { return fence; });
    const float anisotropy = oblique ? surfaceAnisotropy() : 1;
    const bool s3tc = (prepared || crops) && hasTextureExtension("GL_EXT_texture_compression_s3tc");
    // glcorearb.h omits the sRGB S3TC tokens.
    constexpr GLenum srgbDxt1 = 0x8C4C, srgbAlphaDxt5 = 0x8C4F;
    std::vector<ImageData> glbFallback;
    for (std::size_t i = 0; i < model.textures.size(); ++i) {
        const auto& texture = model.textures[i];
        if (texture.image < 0 || static_cast<std::size_t>(texture.image) >= model.images.size()) continue;
        const auto& image = model.images[static_cast<std::size_t>(texture.image)];
        const auto* baked = prepared && image.rgba.empty() ? &prepared->images.at(texture.image) : nullptr;
        if (image.rgba.empty() && !baked) continue;
        if (image.width > maximumTexture || image.height > maximumTexture)
            throw std::runtime_error("Model texture exceeds this GPU's maximum texture size");
        // The procedural wall channels store linear masks, not sRGB paint.
        GLint format = wallPatterns[i] ? GL_RGBA8 : GL_SRGB8_ALPHA8;
        // Keep driver compression for unprepared crop PNGs, including fallback.
        if (crops && s3tc) format = i%2 ? srgbAlphaDxt5 : srgbDxt1;
        const bool wheat = crops && i==2*std::size_t(Crop::Wheat);
        const auto textureAnisotropy = fenceTextures[i] || wheat ? anisotropy : 1.f;
        auto& binding = destination.textures[i];
        if (shared) {
            if (!shared->acquire(image, texture, format, textureAnisotropy, binding)) continue;
        } else glGenTextures(1, &binding);
        glBindTexture(GL_TEXTURE_2D, binding);
        bool uploaded=false;
        if (baked && s3tc) {
            try {
                const auto blockFormat = vegetationFormat(baked->kind)==vegetationBC1 ? srgbDxt1 : srgbAlphaDxt5;
                readVegetationKtx(*baked,
                    [blockFormat](int level,int w,int h,const std::uint8_t* bytes,std::size_t size) {
                        glCompressedTexImage2D(GL_TEXTURE_2D,level,blockFormat,w,h,0,
                                               static_cast<GLsizei>(size),bytes);
                    });
                uploaded=true;
            } catch (const std::runtime_error& error) {
                std::cerr<<error.what()<<". Loading original pixels.\n";
            }
        }
        if (!uploaded) {
            const auto* pixels = &image;
            ImageData png;
            if (baked && baked->source.extension()==".glb") {
                if (glbFallback.empty()) glbFallback=loadModel(baked->source).images;
                pixels=&glbFallback.at(texture.image);
            } else if (baked) {
                png=loadVegetationTexture(baked->source,baked->kind);
                pixels=&png;
            }
            ImageData painted;
            const auto palette = crops ? cropPaint(Crop(i/2),i%2==0) : paint;
            if (palette.plant != Plant::None) {
                painted = paintedVegetation(*pixels,palette);
                pixels = &painted;
            }
            glTexImage2D(GL_TEXTURE_2D, 0, format, pixels->width, pixels->height,
                         0, GL_RGBA, GL_UNSIGNED_BYTE, pixels->rgba.data());
        }
        // glTF UVs have their origin at the image's first row. Do not flip.
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, texture.minFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, texture.magFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, texture.wrapS);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, texture.wrapT);
        if (textureAnisotropy > 1)
            glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, textureAnisotropy);
        if (!uploaded) glGenerateMipmap(GL_TEXTURE_2D);
    }
    uploadMeshes(geometry ? *geometry : model.primitives, destination, &destination == &model_ ? &model : nullptr);
}

Renderer::~Renderer() { release(); }

void Renderer::releaseModel(ModelGPU& model) noexcept {
    releaseMeshes(model);
    for (const GLuint texture : model.textures) glDeleteTextures(1, &texture);
}

void Renderer::release() noexcept {
    buildingNormals_.reset();
    vegetationCache_.reset();
    terrainShading_.reset();
    worldShading_.reset();
    surfaceBuffer_.reset();
    opaqueCrowd_.reset();
    groundDetail_.reset();
    releaseDistantScene();
    releaseDoodads();
    releaseDroppedWeapons();
    bloodMist_.reset();
    liquids_.reset();
    bindings_.reset();
    grips_.reset();
    fire_.reset();
    rain_.reset();
    flashlightDust_.reset();
    sky_.reset();
    if (sunMaskVao_) glDeleteVertexArrays(1, &sunMaskVao_);
    streetlights_.reset();
    groundEffects_.reset();
    tunnelVision_.reset();
    ambientOcclusion_.reset();
    releaseZombies();
    releaseDogs();
    releaseModel(model_);
    releaseModel(boxModel_);
    releaseModel(floorplanModel_);
    interiorSunMasks_.clear();
    for (auto& entry:windowMeshes_) releaseModel(entry.second.gpu);
    windowMeshes_.clear();
    releaseModel(shardMesh_);
    for (auto& model : grenadeModels_) releaseModel(model);
    releaseWoundContents();

    releaseModel(vehicleModel_);
    glDeleteBuffers(1, &vehicleInstanceBuffer_);
    releaseVehicleAssets();
    glDeleteTextures(1, &vehicleNoise_);
    if (waterlineDepth_) glDeleteTextures(1,&waterlineDepth_);
    if (waterlineProgram_) glDeleteProgram(waterlineProgram_);
    if (waterlineVao_) glDeleteVertexArrays(1,&waterlineVao_);
    vehicleNoise_ = 0;
    vehiclePatches_.reset();
    if (boxInstanceBuffer_) glDeleteBuffers(1, &boxInstanceBuffer_);
    boxInstanceBuffer_ = 0;
    releaseModel(buildingModel_);
    crops_.reset();
    releaseModel(cropModel_);
    releaseModel(forestModel_);
    for (auto& batch : treeBatches_) {
        for (auto vao : batch.indexedVaos) glDeleteVertexArrays(1, &vao);
        releaseModel(batch.model);
        glDeleteBuffers(1, &batch.instanceBuffer);
    }
    glDeleteTextures(1, &treeRecordTexture_);
    glDeleteTextures(1, &canopyMap_);
    glDeleteBuffers(1, &treeRecordBuffer_);
    glDeleteProgram(indexedTreeDepth_.program);
    glDeleteProgram(indexedTreeClippedDepth_.program);
    glDeleteProgram(indexedTreeColor_.program);
    glDeleteProgram(daylightTreeColor_.program);
    for (const auto& shader : clearDayTreeColors_) glDeleteProgram(shader.program);
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &colorBuffer_);
    glDeleteRenderbuffers(1, &depthBuffer_);
    glDeleteFramebuffers(1, &overlayFramebuffer_);
    glDeleteRenderbuffers(1, &overlayColor_);
    for (const auto& actor : bakedActors_) glDeleteProgram(actor.id);
    for (const auto& actor : mixedActors_) glDeleteProgram(actor.id);
    glDeleteProgram(woundedEyesight_.id);
    wetAsphalt_.reset();
    if (treeProgram_) glDeleteProgram(treeProgram_);
    treeProgram_ = activeBasicProgram_ = 0;
}

const Material& Renderer::material(const ModelGPU& model, int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < model.materials.size()
        ? model.materials[static_cast<std::size_t>(index)] : fallback_;
}

void Renderer::updateDoors(const DoorLayer& doors) {
    for (const auto& pose : doors.poses()) {
        auto& draw = sceneDraws_.at(pose.draw);
        draw.transform = pose.transform;
        draw.normalMatrix = glm::inverseTranspose(glm::mat3(pose.transform));
        draw.center = glm::vec3(pose.transform * glm::vec4(model_.meshes.at(draw.primitive).center, 1));
        draw.mirrored = glm::determinant(glm::mat3(pose.transform)) < 0;
    }
}

void Renderer::setSceneDepthMode(SceneDepthMode mode) {
    if (mode == SceneDepthMode::Reversed32 && !clipControl_)
        throw std::runtime_error("Reversed depth requires OpenGL 4.5 or ARB_clip_control");
    if (mode == sceneDepthMode_) return;
    sceneDepthMode_ = mode;
    if (distantCache_) distantCache_->invalidate();
    if (atlas_) atlas_->invalidate();
    configureSceneDepth();
}

AmbientOcclusionQuality Renderer::ambientOcclusionQuality() const {
    return ambientOcclusion_ ? ambientOcclusion_->quality() : AmbientOcclusionQuality::BakedOnly;
}

void Renderer::setAmbientOcclusion(AmbientOcclusionQuality quality) {
    if (quality == ambientOcclusionQuality()) return;
    if (quality == AmbientOcclusionQuality::BakedOnly) ambientOcclusion_.reset();
    else if (ambientOcclusion_) {
        ambientOcclusion_->setQuality(quality);
        return;
    } else ambientOcclusion_ = std::make_unique<AmbientOcclusion>(shaderDirectory_, quality);
    // A cached depth image and its foliage attachment must change together.
    if (vegetationCache_) setVegetationCacheDistance(int(vegetationCache_->distance));
    configureSceneDepth();
}

void Renderer::setCosmeticDetail(CosmeticDetail detail, const Model& model) {
    if (detail == cosmeticDetail_) return;
    if (detail == CosmeticDetail::Cached && !worldShading_)
        worldShading_ = std::make_unique<WorldShadingCache>(model, shaderDirectory_);
    if (worldShadingCacheEnabled()) worldShading_->discardPages();
    materials_ = detail == CosmeticDetail::Off ? &plainMaterials_ : &detailedMaterials_;
    cosmeticDetail_ = detail;
    activeGroundSurface_ = -1;
    invalidateVegetationCache();
    if (distantCache_) distantCache_->invalidate();
    if (atlas_) atlas_->invalidate();
}

void Renderer::setSurfaceBuffer(bool enabled) {
    if (enabled == bool(surfaceBuffer_)) return;
    if (enabled) surfaceBuffer_ = std::make_unique<SurfaceBuffer>(shaderDirectory_);
    else surfaceBuffer_.reset();
    configureSceneDepth();
}

void Renderer::configureSceneDepth() {
    if (width_ <= 0 || height_ <= 0) return;
    const GLenum format = sceneDepthMode_ == SceneDepthMode::Conventional24
        ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT32F;
    if (waterlineDepth_) {
        glDeleteTextures(1,&waterlineDepth_);
        waterlineDepth_ = 0;
    }
    if (ambientOcclusion_) ambientOcclusion_->resize(width_, height_, format, colorBuffer_);
    if (ambientOcclusion_ || surfaceBuffer_) {
        GLuint depth = ambientOcclusion_ ? ambientOcclusion_->depthTexture() : 0;
        if (surfaceBuffer_) depth = surfaceBuffer_->resize(width_, height_, format, depth, colorBuffer_);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
        glDeleteRenderbuffers(1, &depthBuffer_);
        depthBuffer_ = 0;
    } else {
        if (!depthBuffer_) glGenRenderbuffers(1, &depthBuffer_);
        glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer_);
        glRenderbufferStorage(GL_RENDERBUFFER, format, width_, height_);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer_);
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D,
                           ambientOcclusion_ ? ambientOcclusion_->foliageTexture() : 0, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot create the render framebuffer at " + std::to_string(width_) + "x" + std::to_string(height_));
    checkErrors("scene depth setup");
}

void Renderer::resize(int width, int height) {
    if (width <= 0 || height <= 0 || (width == width_ && height == height_)) return;
    const bool firstTarget = width_ == 0;
    width_ = width;
    height_ = height;
    if (atlas_) atlas_->invalidate();
    glBindTexture(GL_TEXTURE_2D, colorBuffer_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorBuffer_, 0);
    configureSceneDepth();
    // Both clients configure weather and player eyesight before the first
    // scene target. Its contents are disposable until the first camera clear.
    if (firstTarget) {
        if (playerAttributes_ && !zombieBatches_.empty()) warmCombatDraws();
        // Multiplayer attaches the live paint layer only after loading.
        if (paintLayer_ || playerAttributes_) {
            const ParticleDrawState restore;
            paintRenderer_ = std::make_unique<PaintRenderer>(shaderDirectory_);
            bindBasicProgram(paintRenderer_->program(),paintRenderer_->uniforms());
            applyBasicSamplersAndVisibility();
            paintRenderer_->warmDraw();
            selectBasicShader();
            checkErrors("paint draw preparation");
        }
        if (groundEffects_ && groundEffects_->debris) groundEffects_->debris->prepareDraw();
    }
}

void Renderer::applyMaterial(const ModelGPU& model, int index, bool mirrored) {
    applyMaterial(model, material(model, index), mirrored);
}

void Renderer::applyMaterial(const ModelGPU& model, const Material& mat, bool mirrored, bool packedSolid) {
    const GLuint texture = model.baseTexture(mat);
    const bool textured = texture != 0;
    if (mat.doubleSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
    glFrontFace(mirrored ? GL_CW : GL_CCW);
    const MaterialState state{mat.baseColor,
        texture,
        packedSolid ? 3 : mat.alphaMode == "MASK" ? 1 : mat.alphaMode == "BLEND" ? 2 : 0,
        mat.alphaCutoff, mat.minifiedAlphaCutoff, mat.unlit, mat.wallFinish};
    if (!materialState_ || state.baseColor != materialState_->baseColor)
        glUniform4fv(colorLocation_, 1, glm::value_ptr(state.baseColor));
    if (!materialState_ || textured != (materialState_->texture != 0))
        glUniform1i(hasTextureLocation_, textured);
    if (!materialState_ || state.unlit != materialState_->unlit)
        glUniform1i(unlitLocation_, state.unlit);
    if (wallFinishLocation_ >= 0 && (!materialState_ || state.wallFinish != materialState_->wallFinish))
        glUniform1i(wallFinishLocation_, static_cast<int>(state.wallFinish));
    if (!materialState_ || state.alphaMode != materialState_->alphaMode)
        glUniform1i(alphaLocation_, state.alphaMode);
    if (!materialState_ || state.alphaCutoff != materialState_->alphaCutoff)
        glUniform1f(cutoffLocation_, state.alphaCutoff);
    if (!materialState_ || state.minifiedAlphaCutoff != materialState_->minifiedAlphaCutoff)
        glUniform1f(minifiedCutoffLocation_, state.minifiedAlphaCutoff);
    if (!materialState_ || state.texture != materialState_->texture)
        glBindTexture(GL_TEXTURE_2D, state.texture);
    materialState_ = state;
}

const Renderer::MeshGPU& Renderer::applySceneDraw(const DrawGPU& draw) {
    setGroundSurface(draw.surface);
    const auto& mesh = model_.meshes[draw.primitive];
    const auto& surface = material(model_, mesh.material);
    applyMaterial(model_, surface, draw.mirrored);
    if (surface.wallFinish != WallFinish::None && wallFloorLocation_ >= 0) {
        glUniform1f(wallFloorLocation_, draw.wallFloor);
        if (worldShadingCacheEnabled() && activeBasicProgram_ == worldShading_->buildings.id)
            worldShading_->bindWall(&draw - sceneDraws_.data());
    }
    glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(draw.transform));
    glUniformMatrix3fv(normalLocation_, 1, GL_FALSE, glm::value_ptr(draw.normalMatrix));
    return mesh;
}

const Renderer::MeshGPU& Renderer::bindSceneMesh(const DrawGPU& draw) {
    const auto& mesh = applySceneDraw(draw);
    glBindVertexArray(mesh.vao);
    return mesh;
}

void Renderer::draw(const DrawGPU& draw) {
    bindSceneMesh(draw).drawBound();
}

void Renderer::gatherVisibleSceneDraws(const glm::mat4& projectionView, const glm::vec3& eye,
                                      const glm::mat4& projection, const OcclusionView* occlusion,
                                      const TerrainHorizon* horizon, const HorizontalVisibilityRange* liveBatches,
                                      SceneryOcclusion* scenery, bool expanded) {
    std::size_t extraBatchSources = 0;
    if ((fixedExteriorBatching_ || wallBatching_) && !buildingVisibility_.empty()) {
        const BuildingVisibilityView view{projectionView, projection, eye, forestVisibilityRange(),
                                           sceneCulling_, fixedExteriorBatching_, wallBatching_, occlusion, horizon, liveBatches,
                                           scenery, distantSceneDistance_, atlasActive_ ? &atlas_->town() : nullptr, expanded};
        const auto stats = buildingVisibility_.query(view, visibleScene_, buildingCameraVisibility_);
        extraBatchSources = stats.extraSources;
        // A wide capture can be followed by a separate foreground query.
        sceneStats_.horizonBatches += stats.hiddenBatches;
    } else if (atlasActive_)
        atlas_->town().query(projectionView, visibleScene_);
    else if (sceneCulling_ || forestViewRange_)
        sceneVisibility_.query(occlusion && occlusion->full ? occlusion->query : projectionView,
                               visibleScene_, forestVisibilityRange(), sceneCulling_,
                               &cameraVisibility_.scene);
    else {
        visibleScene_.resize(sceneDraws_.size());
        std::iota(visibleScene_.begin(), visibleScene_.end(), std::size_t{0});
    }
    sceneVisibility_.filterDetails(eye, projection, visibleScene_);

    opaqueScene_.clear();
    transparentScene_.clear();
    if (worldShadingCacheEnabled()) worldShading_->visibleWalls.clear();
    for (const auto index : visibleScene_) {
        const auto& draw = sceneDraws_[index];
        const auto& mesh = model_.meshes[draw.primitive];
        const auto& surface = material(model_, mesh.material);
        (surface.alphaMode == "BLEND" ? transparentScene_ : opaqueScene_).push_back(index);
        if (worldShadingCacheEnabled() && surface.wallFinish != WallFinish::None && surface.alphaMode == "OPAQUE")
            worldShading_->visibleWalls.push_back(index);
    }
    partitionedScenery_ = scenery != nullptr;
    if (partitionedScenery_) partitionSceneryDraws(eye, projection);
    // Preserve source order for opaque surfaces, including coplanar geometry.
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::townSort);
        opaqueOrder_.sort(opaqueScene_, sceneDraws_.size());
        if (partitionedScenery_) opaqueOrder_.sort(nearOpaqueScene_, sceneDraws_.size());
    }
    std::sort(transparentScene_.begin(), transparentScene_.end(), [this, &eye](const auto a, const auto b) {
        const auto da = sceneDraws_[a].center - eye;
        const auto db = sceneDraws_[b].center - eye;
        const auto distanceA = glm::dot(da, da);
        const auto distanceB = glm::dot(db, db);
        if (distanceA != distanceB) return distanceA > distanceB;
        return a < b;
    });
    sceneStats_.visible = visibleScene_.size() + extraBatchSources;
}

void Renderer::setSky(bool enabled, bool clouds) {
    weather_.clouds = clouds ? 1.f : 0.f;
    if (!enabled) sky_.reset();
    else if (!sky_ || sky_->cloudsEnabled() != clouds)
        sky_ = std::make_unique<SkyRenderer>(shaderDirectory_, clouds);
}

void Renderer::setFogPatches(const CollisionWorld* world) {
    weather_.mist = world ? 1.f : 0.f;
    if (world) {
        auto fog = std::make_unique<FogPatchRenderer>(shaderDirectory_, *world);
        if (!groundEffects_) groundEffects_ = std::make_unique<GroundEffects>();
        groundEffects_->fog = std::move(fog);
    } else if (groundEffects_) {
        groundEffects_->fog.reset();
        if (!groundEffects_->debris) groundEffects_.reset();
    }
}

void Renderer::setWindDebris(const CollisionWorld* world) {
    weather_.debris = world ? 1.f : 0.f;
    if (world) {
        auto debris = std::make_unique<WindDebrisRenderer>(shaderDirectory_, *world);
        if (!groundEffects_) groundEffects_ = std::make_unique<GroundEffects>();
        groundEffects_->debris = std::move(debris);
    } else if (groundEffects_) {
        groundEffects_->debris.reset();
        if (!groundEffects_->fog) groundEffects_.reset();
    }
}

void Renderer::setStreetlights(const std::filesystem::path& poles) {
    streetlightPoles_ = poles;
    streetlights_.reset();
}

void Renderer::setPlayerAttributes(const PlayerAttributes& attributes) {
    if (!playerAttributes_) {
        // Compile before measured frames or the first player camera draw.
        selectReceiverShader(ActorMode::Baked, true);
        selectReceiverShader(ActorMode::Mixed, true);
        selectReceiverShader(ActorMode::Wounded, true);
    }
    playerAttributes_ = attributes;
}

GLint Renderer::selectReceiverShader(ActorMode mode, bool actorEyesight) {
    const bool wounds = mode == ActorMode::Wounded;
    if (streetlightFrame_) {
        // Streetlit vehicles share the non-eyesight receiver with animated actors.
        const auto& surface = streetlightFrame_->surface(shaderDirectory_, wounds, actorEyesight,
                                                        cosmeticDetail_ == CosmeticDetail::Off);
        bindBasicProgram(surface.program.id(), surface.uniforms);
        return surface.eyesight;
    }
    if (wounds && !actorEyesight) {
        selectBasicShader();
        return -1;
    }
    auto& shader = wounds ? woundedEyesight_ :
        (mode == ActorMode::Baked ? bakedActors_ : mixedActors_)[actorEyesight];
    if (!shader.id) {
        std::string defines = "#define ACTOR_INSTANCES 1\n";
        if (actorEyesight) defines += "#define ACTOR_EYESIGHT 1\n";
        if (!wounds) defines += "#define ZOMBIE_WOUNDS 0\n";
        if (mode == ActorMode::Baked) defines += "#define BAKED_ACTORS 1\n";
        shader.id = createShaderProgram(shaderDirectory_ / "basic.vert", shaderDirectory_ / "basic.frag", defines);
        shader.uniforms = BasicShaderUniforms(shader.id);
        shader.eyesight = glGetUniformLocation(shader.id, "uActorEyesight");
    }
    bindBasicProgram(shader.id, shader.uniforms);
    return shader.eyesight;
}

bool Renderer::canSpecializeTerrain() const {
    if (!daylightTown_ || insideSunShell_ || forestViewRange_ || opaqueScene_.empty() || !materials_->terrain.id)
        return false;
    const auto index = opaqueScene_.front();
    const auto& draw = sceneDraws_[index];
    const auto& surface = material(model_, model_.meshes[draw.primitive].material);
    return draw.terrain && !surface.unlit && surface.alphaMode == "OPAQUE" &&
           surface.wallFinish == WallFinish::None && staticChunks_[index];
}

void Renderer::selectTownShader() {
    if (daylightTown_ && !insideSunShell_ && materials_->daylightTown.id) bindBasicProgram(materials_->daylightTown);
    else bindBasicProgram(materials_->town);
}

void Renderer::bindBasicProgram(GLuint program, const BasicShaderUniforms& uniforms) {
    if (program != activeBasicProgram_) {
        static_cast<BasicShaderUniforms&>(*this) = uniforms;
        activeBasicProgram_ = program;
        activeGroundSurface_ = -1;
        materialState_.reset(); // Cached values belong to the previous program.
    }
    // Other renderers can bind their own programs between basic draws.
    glUseProgram(program);
}

void Renderer::applyBasicSamplersAndVisibility() {
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(textureLocation_, 0);
    if (cosmeticDetailLocation_ >= 0) glUniform1i(cosmeticDetailLocation_, static_cast<int>(cosmeticDetail_));
    if (grassViewsLocation_ >= 0) glUniform1i(grassViewsLocation_, GroundDetail::grassUnit);
    if (groundTextureLocation_ >= 0) glUniform1i(groundTextureLocation_, 6);
    if (forestViewRange_)
        glUniform3f(forestVisibilityLocation_, forestViewRange_->center.x,
                    forestViewRange_->center.y, forestViewRange_->radius);
    else glUniform3f(forestVisibilityLocation_, 0, 0, 0);
    // Assign active sampler types distinct units, including empty scenes.
    glUniform1i(animationLocation_, 1);
    glUniform1i(buildingNormalsLocation_, BuildingNormalTable::unit);
    glUniform1i(skinningBonesLocation_, 2);
    glUniform1i(shadowMapLocation_, 3);
    glUniform1i(flashlightShadowMapLocation_, 4);
    glUniform1i(interiorSunMaskLocation_, interiorSunUnit);
    if (canopyMapLocation_ >= 0) glUniform1i(canopyMapLocation_, canopyUnit);
    glUniform1i(zombieWoundsLocation_, 5);
    if (vehicleNoiseLocation_ >= 0) glUniform1i(vehicleNoiseLocation_, vehicleNoiseUnit);
    if (vehicleFinishMap_ >= 0) glUniform1i(vehicleFinishMap_, vehicleFinishUnit);
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(animatedLocation_, GL_FALSE);
    glUniform1i(treeCanopyLocation_, GL_FALSE);
    glUniform1i(treeBillboardModeLocation_, 0);
    glUniform1i(zombieCullBackfacesLocation_, GL_FALSE);
}

void Renderer::render(const Camera& camera, double animationSeconds, const std::function<void()>& drawOpaque,
                      std::optional<double> presentationSeconds,
                      const std::function<void(const glm::mat4&)>& drawNpcSunShadows) {
    renderFrame(camera, animationSeconds, drawOpaque, presentationSeconds, drawNpcSunShadows, false);
}

void Renderer::renderFrame(const Camera& camera, double animationSeconds, const std::function<void()>& drawOpaque,
                           std::optional<double> presentationSeconds,
                           const std::function<void(const glm::mat4&)>& drawNpcSunShadows, bool warmZombieShadow) {
    const double weatherSeconds = weatherSeconds_.value_or(animationSeconds);
    staticPass_ = StaticPass::All;
    vegetationStats_ = {};
    liveVegetation_.reset();
    atlasActive_ = false;
    partitionedScenery_ = false;
    shareChunkSelection_ = false;
    distantStats_ = {};
    overlayActive_ = false;
    sunShadowCpuMs_ = 0;
    sceneStats_ = {};
    sceneStats_.total = sceneDraws_.size();
    if (terrainShading_) terrainShading_->beginFrame(camera, width_, height_);
    if (width_ <= 0 || height_ <= 0) return;
    materialState_.reset(); // Other renderers and callers can change GL state between frames.
    buildingNormals_->bind();
    treeViewEye_ = camera.position();
    treeViewForward_ = camera.direction();
    treeBillboardsForFrame_ = camera.viewMode() == Camera::ViewMode::original && treeBillboardDistance_ > 0;
    selectBasicShader();
    forestViewRange_ = oldForestDistance_ > 0 && camera.viewMode() == Camera::ViewMode::original
        ? oldForestVisibility_.rangeAt(camera.position()) : std::nullopt;
    if (forestViewRange_) forestViewRange_->radius = oldForestDistance_;
    applyBasicSamplersAndVisibility();
    SunShadowView shadowView;
    const auto view = camera.view();
    const auto projection = camera.projection(static_cast<float>(width_) / static_cast<float>(height_));
    const auto waterline = updateWaterImmersion(camera.position(),view,projection);
    auto lighting = lightingForFrame();
    if (dayNight_ && sky_ && waterImmersion_ == 0.f) lighting.gradeSunlight();
    const auto atmosphere = cameraAtmosphere();
    // Keep the daylight programs through a shot. Only the extra point-light
    // array needs the general shader, including for the early crowd pass.
    daylightTown_ = lighting.nightBlend == 0.f && explosionLightCount_ == 0;
    // Choose before partitioning the actor lists. The atlas can populate live
    // depth without a surface record. Wet roads have a separate reflection pass.
    auto* surfaces = daylightTown_ && !forestViewRange_ && !(distantEnabled_ && useAtlas_) &&
                     !(wetAsphalt_ && weather_.roadWetness > 0) ? surfaceBuffer_.get() : nullptr;
    sceneStats_.surfaces.active = surfaces != nullptr;
    const auto* surfaceMaterials = surfaces ? (cosmeticDetail_ == CosmeticDetail::Off
        ? &surfaces->plain : &surfaces->detailed) : nullptr;
    indexedTrees_ = indexedTreeColor_.program && daylightTown_ && vegetationBends_.empty();
    insideSunShell_ = false;
    const auto projectionView = projection * view;
    if (playerAttributes_) actorEyesight_ = eyesightRenderSettings(*playerAttributes_, projection[1][1]);
    prepareForestView(camera);
    const bool cacheEnabled = distantEnabled_ && camera.viewMode() == Camera::ViewMode::original;
    const bool cacheRequested = cacheEnabled && !useAtlas_;
    const OcclusionView* occlusion = nullptr;
    if (cameraOcclusion_ && sceneCulling_ && !forestViewRange_ && camera.viewMode()==Camera::ViewMode::original) {
        const auto* floors = floorplanSource_ && floorplanSource_->revision() == floorplanRevision_
            ? floorplanSource_ : nullptr;
        const auto& result = cameraOcclusion_->evaluate(sceneVisibility_, floors, camera.position(), view, projection,
                                                        width_, height_, cacheRequested ? distantSceneDistance_ : 0.f);
        if (result) {
            occlusion = &*result;
            sceneStats_.occludedTiles = result->coveredTiles;
            sceneStats_.portalVisibility = result->portalVisibility;
            sceneStats_.fullyCovered = result->full;
        }
    }
    if (gpuTrees_) gpuTrees_->beginFrame(occlusion != nullptr);
    if (groundFieldEnabled()) {
        updateGroundField(camera.position());
        if (groundDetail_->grassViews) {
            glActiveTexture(GL_TEXTURE0 + GroundDetail::grassUnit);
            glBindTexture(GL_TEXTURE_2D_ARRAY, groundDetail_->grassViews);
            glActiveTexture(GL_TEXTURE0);
        }
    }
    const bool firstVehicleUpload = vehicleAssets_.empty() && !vehicleAssetDirectory_.empty();
    prepareVehicleDraws(camera, projection);
    if (vehicleSource_ && vehicleNoise_) {
        glActiveTexture(GL_TEXTURE0 + vehicleNoiseUnit);
        glBindTexture(GL_TEXTURE_2D, vehicleNoise_);
        glActiveTexture(GL_TEXTURE0);
    }
    if (firstVehicleUpload && !vehicleAssets_.empty()) warmVehicleDraws();
    if (canopyMap_ && treeCanopyShading_) {
        glActiveTexture(GL_TEXTURE0 + canopyUnit);
        glBindTexture(GL_TEXTURE_2D, canopyMap_);
        glActiveTexture(GL_TEXTURE0);
    }
    const bool sunlight = glm::any(glm::greaterThan(lighting.sun.color, glm::vec3(0)));
    if (sunlight) shadowView = sunShadowView(camera.position(), lighting.sun.direction,shadowMap_->resolution());
    const bool castShadows = sunlight && shadows_ && shadowPassLocation_ >= 0;
    const Frustum cameraFrustum(projectionView);
    const auto beams = sceneBeams(camera, cameraFrustum);
    const auto& flashlight = beams.flashlight;
    const bool flashlightCasting = beams.handheld && shadows_ && flashlightShadows_ &&
        shadowPassLocation_ >= 0 && flashlightShadowsLocation_ >= 0;
    const Frustum flashlightFrustum(flashlight.projectionView());
    std::optional<SunReceiverRegion> receivers;
    if (castShadows && sunReceiverCulling_)
        receivers = sunReceiverRegion(shadowView,shadowMap_->resolution(),camera.position(),view,projection);
    const Frustum lightFrustum(receivers ? receivers->query : shadowView.projectionView());
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombiePreparation);
        prepareZombieDraws(cameraFrustum, castShadows ? &lightFrustum : nullptr, camera, projection, animationSeconds, flashlightCasting ? &flashlightFrustum : nullptr);
    }
    prepareDogDraws(cameraFrustum, castShadows && zombieShadows_ ? &lightFrustum : nullptr,
        flashlightCasting && zombieShadows_ ? &flashlightFrustum : nullptr, camera, animationSeconds);
    if (castShadows) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::shadows);
        drawSunShadows(shadowView, animationSeconds, receivers ? &*receivers : nullptr, drawNpcSunShadows);
    }
    if (flashlightCasting) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::shadows);
        if (warmZombieShadow && zombieShadows_) prepareIdleFlashlightCaster();
        // First-use shadow-map allocation changes the unit-0 texture binding.
        materialState_.reset();
        drawFlashlightShadows(flashlight, animationSeconds);
    }
    materialState_.reset();
    const SceneDepthScope depthScope(clipControl_, sceneDepthMode_ == SceneDepthMode::Reversed32);
    const auto gpuProjection = sceneProjection(camera, float(width_) / float(height_));
    if (gpuBuildings_) gpuBuildings_->begin(gpuProjection * view);
    // Initialize every linked program with the live camera. Only an expanded
    // distant capture temporarily overrides these matrices.
    const auto prepareCameraProgram = [&] {
        applyBasicSamplersAndVisibility();
        // Both ripple phases repeat after 20 pi seconds.
        if (waterTimeLocation_ >= 0)
            glUniform1f(waterTimeLocation_, static_cast<float>(std::fmod(animationSeconds, 62.83185307179586)));
        if (groundCenterLocation_ >= 0) {
            if (groundFieldEnabled()) groundDetail_->bindField(*this);
            else glUniform4f(groundCenterLocation_, 0, 0, 0, 0);
        }
        applyLighting(camera, shadowView, lighting, atmosphere, beams, flashlightCasting);
        glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    };
    cropStats_ = {};
    if (cropsEnabled_) {
        const auto prepareCrop = [&](const auto& program) {
            bindBasicProgram(program.id, program.uniforms);
            prepareCameraProgram();
            if (program.wind>=0) glUniform2f(program.wind, float(std::fmod(animationSeconds, 4096.)), weather_.wind);
            const auto count = GLsizei(crops_->blasts.size());
            glUniform1i(program.blastCount,count);
            if (count) glUniform4fv(program.blasts,count,glm::value_ptr(crops_->blasts.front()));
        };
        prepareCrop(crops_->columns);
        prepareCrop(daylightTown_ ? crops_->daylightRows : crops_->rows);
        if (daylightTown_ && !forestViewRange_) {
            prepareCrop(crops_->solidRows);
            prepareCrop(crops_->roofs);
            if (crops_->fastScrub) {
                prepareCrop(crops_->daylightScrub);
                prepareCrop(crops_->scrubDepth);
            }
        }
    }
    if (indexedTrees_) {
        // The clipped depth program also serves shadow maps. Restore the
        // camera matrices, forest radius and wind after the light passes.
        const auto prepareTrees = [&](const IndexedTreeShader& shader) {
            bindBasicProgram(shader.program, shader.uniforms);
            prepareCameraProgram();
            glUniform1i(shader.records, 1);
            if (shader.wind >= 0) glUniform3f(shader.wind, float(animationSeconds), maxTreeBend, weather_.wind);
        };
        prepareTrees(cameraTreeDepthShader());
        chooseDaylightTreeColor(lighting, atmosphere, beams);
        prepareTrees(cameraTreeColorShader());
    } else if (treeProgram_) {
        selectTreeShader();
        prepareCameraProgram();
        if (treeWindLocation_ >= 0) glUniform3f(treeWindLocation_, float(animationSeconds), maxTreeBend, weather_.wind);
    }
    const bool lamps = lighting.nightBlend > 0.f && lighting.sun.direction.y < 0.f && !streetlightPoles_.empty();
    if (lamps && !streetlights_)
        streetlights_ = std::make_unique<StreetlightRenderer>(streetlightPoles_, shaderDirectory_);
    std::optional<StreetlightRenderer::Binding> streetBinding;
    streetlightFrame_ = lamps && streetlights_->prepare(camera.position(),
        glm::smoothstep(0.f, .08f, -lighting.sun.direction.y), animationSeconds) ? streetlights_.get() : nullptr;
    if (streetlightFrame_) streetBinding.emplace(*streetlightFrame_);
    const auto prepareReceiver = [&](ActorMode mode, bool eyesight) {
        const auto location = selectReceiverShader(mode, eyesight);
        if (streetlightFrame_)
            streetlightFrame_->surface(shaderDirectory_, mode == ActorMode::Wounded, eyesight,
                                       cosmeticDetail_ == CosmeticDetail::Off).program.apply(*streetlightFrame_);
        prepareCameraProgram();
        if (eyesight) {
            glUniform3f(location, actorEyesight_.saturation, actorEyesight_.opaqueDistance,
                        actorEyesight_.invisibleDistance);
            glUniform1f(actorFogScaleLocation_, actorEyesight_.fogScale);
        }
    };
    const bool actors = !zombieBatches_.empty() || !dogBatches_.empty();
    const bool eyesight = playerAttributes_.has_value();
    if (actors) {
        prepareReceiver(ActorMode::Baked, eyesight);
        // A palette request covers the camera/shadow union, including settled poses.
        // No per-instance rescan is needed to prepare the mixed program.
        if (!streetlightFrame_ && (zombiePaletteStats_.needed ||
            std::any_of(dogPalettes_.begin(), dogPalettes_.end(), [](const auto& p) { return p->stats().needed; })))
            prepareReceiver(ActorMode::Mixed, eyesight);
        if (!zombieBatches_.empty() && (eyesight || streetlightFrame_))
            prepareReceiver(ActorMode::Wounded, eyesight);
    }
    if (streetlightFrame_ && vehicleSource_ && (!actors || eyesight))
        prepareReceiver(ActorMode::Mixed, false);
    if (activeBasicProgram_ != materials_->general.id) selectBasicShader();
    applyLighting(camera, shadowView, lighting, atmosphere, beams, flashlightCasting);
    std::optional<RainRenderer::PuddleBinding> puddleMap;
    if (wetAsphalt_ && weather_.roadWetness > 0) {
        // The general lighting pass above establishes indoor sun occlusion.
        const auto& road = selectWetAsphaltShader();
        prepareCameraProgram();
        glUniform2f(road.wetness, weather_.roadWetness, weather_.rain);
        if (wetAsphalt_->puddles)
            puddleMap.emplace(*rain_, camera.position(), road.shelterMap, road.shelter, road.time, weatherSeconds);
        selectBasicShader();
    }
    backgroundSrgb_ = atmosphere.backgroundSrgb();
    const auto prepareTownShader = [&](bool opaqueTerrain = false) {
        if (opaqueTerrain) bindBasicProgram(materials_->terrain);
        else selectTownShader();
        prepareCameraProgram();
    };
    const bool restrictedView = occlusion && (occlusion->full || occlusion->portalVisibility);
    const auto& nearQuery = restrictedView ? occlusion->query : projectionView;
    // A distant terrain chunk guarantees a cache pass even after water
    // patches change the grid. Only capture occlusion needs a valid grid.
    const bool deferTown = cacheRequested && terrainHorizon_ && sceneCulling_ &&
        !occlusion && !forestViewRange_ && !buildingVisibility_.empty() &&
        !staticChunks_.empty() && sceneDraws_.front().terrain && staticChunks_[0] &&
        hasDistantChunks(*staticChunks_[0], projectionView, camera.position());
    const bool canMask = deferTown && sceneryOcclusion_ && terrainHorizon_->completeGrid();
    const auto gatherCachedTown = [&](const glm::mat4& query, const TerrainHorizon* ridge,
                                      const HorizontalVisibilityRange* live,
                                      SceneryOcclusion* scenery = nullptr, bool expanded = false) {
        gatherVisibleSceneDraws(query, camera.position(), projection, nullptr, ridge, live, scenery, expanded);
        if (cachedTerrainShader_ && canSpecializeTerrain()) prepareTownShader(true);
        if (!opaqueScene_.empty() || !transparentScene_.empty() || (partitionedScenery_ && !nearOpaqueScene_.empty()))
            prepareTownShader();
        selectBasicShader();
    };
    if (cacheRequested && !deferTown) gatherCachedTown(projectionView, nullptr, nullptr);
    const bool cache = cacheRequested && (deferTown || hasDistantStatic(camera, projection));
    const auto previousTrees = treeStats_.visible; // A wide capture replaces these counters.
    const double cacheSeconds = presentationSeconds ? *presentationSeconds :
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (cache) {
        distantCache_->setAdaptive(adaptiveScenery_);
        distantCache_->setDistance(distantSceneDistance_);
        // The extra margin needs independent, unrestricted visibility and
        // shaders that can temporarily use the capture camera.
        distantCache_->allowPrediction(adaptiveScenery_ && predictiveScenery_ && deferTown && !sceneryOcclusion_ &&
            !gpuTreesActive_ && !gpuBuildings_ && !vegetationCache_ && waterImmersion_ == 0 &&
            !(wetAsphalt_ && weather_.roadWetness > 0) && lighting.lightning.brightness == 0);
        // An incomplete background is safe only while the same foreground
        // proof applies. This also handles entering a portal or a restricted view.
        if (sparseCapture_ && (!canMask || !sceneryOcclusion_->reusable(camera.position(),projection)))
            distantCache_->invalidate();
        distantCache_->update(camera, projection, width_, height_, cacheSeconds,
            [&](const glm::mat4& captureView, const glm::mat4& captureProjection) {
                sparseCapture_=false;
                const bool expanded = distantCache_->stats.expanded;
                if (deferTown) {
                    if (canMask) {
                        sparseCapture_=sceneryOcclusion_->prepare(sceneVisibility_,*terrainHorizon_,camera.position(),
                            captureView,captureProjection,distantSceneDistance_,width_,height_,sceneryStage_);
                        distantCache_->stats.bypass=sceneryOcclusion_->stats.bypass;
                    }
                    // A crossing beyond the split plus one chunk diagonal
                    // is guaranteed to belong to the capture, never the foreground.
                    const double start = distantSceneDistance_ + staticChunks_[0]->maxHorizontalSpan + .1;
                    const auto forward = expanded ? -glm::vec3(glm::transpose(captureView)[2]) : camera.direction();
                    const bool ridge = terrainHorizon_->prepare(camera.position(), forward, start);
                    gatherCachedTown(expanded ? captureProjection * captureView : projectionView,
                                     ridge ? terrainHorizon_ : nullptr, nullptr, sparseCapture_ ? sceneryOcclusion_ : nullptr,
                                     expanded);
                }
                selectBasicShader();
                materialState_.reset();
                staticPass_ = StaticPass::Far;
                sceneStats_.drawCalls = 0;
                // Share lists only for identical views. Keep the active depth
                // convention when widening the GPU projection.
                shareChunkSelection_ = !expanded && (partitionedScenery_ || (deferTown && !sceneryOcclusion_));
                auto captureGpu = gpuProjection;
                if (expanded) {
                    captureGpu[0][0] = captureProjection[0][0];
                    captureGpu[1][1] = captureProjection[1][1];
                    setSpecializedSceneryMatrices(captureView, captureGpu);
                }
                drawStaticScene(captureView, captureProjection, captureGpu, projection);
                if (expanded) setSpecializedSceneryMatrices(view, gpuProjection);
                if (partitionedScenery_) opaqueScene_.swap(nearOpaqueScene_);
                if (sparseCapture_) {
                    const auto& stats=sceneryOcclusion_->stats;
                    distantCache_->stats.covered=stats.covered;
                    distantCache_->stats.hiddenNodes=stats.nodes;
                    distantCache_->stats.hiddenRanges=stats.ranges;
                }
                distantCache_->stats.drawCalls += sceneStats_.drawCalls + treeStats_.drawCalls + forestStats_.drawCalls + cropStats_.drawCalls;
            });
        distantStats_ = distantCache_->stats;
        if (deferTown && (!distantStats_.refreshed || distantStats_.expanded)) {
            // The split is anchored at the capture, even as the camera moves.
            const auto eye = distantCache_->origin();
            const HorizontalVisibilityRange live{{eye.x,eye.z}, distantSceneDistance_};
            gatherCachedTown(projectionView, nullptr, &live);
        }
        sceneStats_.drawCalls = 0;
        forestStats_.volumes = forestStats_.drawCalls = 0;
    } else if (distantCache_) distantCache_->invalidate();
    if (cropsEnabled_) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::vegetation);
        crops_->updateRows(camera.position());
    }
    if (vegetationCache_) {
        // Close cutouts hide much of the view. Capturing behind them
        // would shade even the leaves already covered by the first rows.
        const bool closeRows = cropsEnabled_ && !crops_->plantings.empty();
        if (!closeRows && camera.viewMode() == Camera::ViewMode::original && !surfaces && !useAtlas_ &&
            !occlusion && !forestViewRange_ && treeCulling_ && daylightTown_ && beams.reach() <= vegetationCache_->distance &&
            beams.muzzleFlashFar == 0.f && vegetationBends_.empty() && (!cropsEnabled_ || crops_->blasts.empty()) &&
            waterImmersion_ == 0 && lighting.lightning.brightness == 0) {
            const auto background = cache ? glm::vec4(distantCache_->origin(),distantSceneDistance_) : glm::vec4(0);
            const auto action = vegetationCache_->update(projectionView,background,width_,height_,sceneDepthMode_,
                cacheSeconds,previousTrees,treeWindLocation_>=0 && weather_.wind>0.f);
            vegetationStats_.active = action != VegetationCache::Action::Live;
            vegetationStats_.refreshed = action == VegetationCache::Action::Capture;
        } else vegetationCache_->invalidate();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glClearColor(backgroundSrgb_.r, backgroundSrgb_.g, backgroundSrgb_.b, 1.0f);
    glDepthMask(GL_TRUE);
    if (!vegetationStats_.active || vegetationStats_.refreshed)
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (ambientOcclusion_) ambientOcclusion_->beginFrame(view);
    selectBasicShader();
    // Filter indoor occlusion after the near/far split to preserve far captures.
    const auto* cachedVisibility=cache && occlusion && (occlusion->hiddenItems || occlusion->portalVisibility)
        ? occlusion : nullptr;
    if (cache) {
        materialState_.reset();
        staticPass_ = StaticPass::Near;
    }
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(textureLocation_, 0);
    glDisable(GL_BLEND);
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(animatedLocation_, GL_FALSE);
    // Only the ordinary camera pass may omit complete groups represented
    // by atlas tiles. Restricted views and debug overrides draw live.
    if (cacheEnabled && useAtlas_ && !occlusion && !forestViewRange_ && sceneCulling_ && treeCulling_ &&
        fixedExteriorBatching_ && wallBatching_ && waterImmersion_ == 0 && lighting.lightning.brightness == 0) {
        if (!atlas_) atlas_ = std::make_unique<SceneryAtlas>(*this);
        atlasActive_ = atlas_->render(*this, camera.position(), view, projection, gpuProjection, lighting,
                                      atmosphere, [&] { prepareTownShader(); });
    } else if (atlas_) {
        atlas_->invalidate();
    }
    const bool reuseCaptureSelection = cache && distantStats_.refreshed && !distantStats_.expanded;
    if (vegetationStats_.active)
        drawCachedVegetation(projectionView, reuseCaptureSelection);
    // Both light passes have finished with the item instance buffers. Keep
    // the camera batches intact through the normal colour draw below.
    std::optional<ItemBatches> cameraItems;
    const bool checkItems = insideSunShell_ && groundSource_ && groundSource_->count() &&
        (beams.flashlightFar > 0.f || beams.headlightNear < nightLighting_.flashlightRange);
    const bool floorplanDepth = floorplanDepthPrepass_ && insideSunShell_ && !floorplanDepthDraws_.empty();
    if (!surfaces && (cameraInCabin_ || checkItems || floorplanDepth)) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::props);
        if (checkItems) {
            cameraItems = prepareDroppedWeapons(projectionView, true);
            // A screen's worth of projected box faces justifies a second draw.
            sceneStats_.earlyItemDepth = cameraItems->projectedArea * projection[0][0] * projection[1][1] >= 1.f;
        }
        // Bias depth away so the original order still decides coplanar ties.
        if (cameraInCabin_ || sceneStats_.earlyItemDepth || floorplanDepth) {
            selectBasicShader();
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0, sceneReversedDepth ? -8.f : 8.f);
            // Keep the camera vertex transform for the floorplan. The shadow
            // program groups the view and projection multiplies differently.
            if (floorplanDepth) drawFloorplans(true);
            if (cameraInCabin_ || sceneStats_.earlyItemDepth) {
                glUniform1i(shadowPassLocation_, GL_TRUE);
                if (cameraInCabin_) drawCockpit(nullptr);
                if (sceneStats_.earlyItemDepth) drawDroppedWeapons(*cameraItems, true);
                glUniform1i(shadowPassLocation_, GL_FALSE);
            }
            glDisable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0, 0);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
    }
    std::vector<VehicleGlass> deferredGlass;
    const auto prepareSurface = [&](const SurfaceBuffer::Program& program) {
        bindBasicProgram(program.id, program.uniforms);
        prepareCameraProgram();
    };
    if (surfaces) {
        surfaces->begin();
        if (hasEarlyCrowd_ || dogVisibleCount_) {
            prepareSurface(surfaces->actors);
            glUniform3f(surfaces->eyesight, playerAttributes_ ? actorEyesight_.saturation : 1.f,
                        actorEyesight_.opaqueDistance, actorEyesight_.invisibleDistance);
            if (hasEarlyCrowd_) drawZombies(ZombiePass::Surface);
            drawDogs(ZombiePass::Surface);
        }
    } else if (hasEarlyCrowd_) {
        const bool specialize = opaqueCrowd_ && daylightTown_ && !insideSunShell_ && !forestViewRange_;
        auto* buffer = specialize ? opaqueCrowd_->visibility.get() : nullptr;
        const auto triangles = buffer ? visibilityCaptureTriangles() : 0;
        if (specialize && (!buffer || triangles)) {
            bindBasicProgram(opaqueCrowd_->program, opaqueCrowd_->uniforms);
            prepareCameraProgram();
            glUniform3f(opaqueCrowd_->eyesight, actorEyesight_.saturation, actorEyesight_.opaqueDistance,
                        actorEyesight_.invisibleDistance);
            glUniform1f(actorFogScaleLocation_, actorEyesight_.fogScale);
            if (buffer) buffer->begin(width_, height_, triangles);
            else drawCrowdDepth(camera, projection);
            drawZombies(ZombiePass::OpaqueCrowd);
            if (buffer) {
                buffer->end(colorBuffer_);
                bindBasicProgram(buffer->resolveProgram, buffer->resolveUniforms);
                prepareCameraProgram();
                glUniform1f(actorFogScaleLocation_, actorEyesight_.fogScale);
                buffer->resolve(view, gpuProjection);
            }
        } else drawZombies(ZombiePass::EarlyCamera);
        selectBasicShader();
    }
    // Write row and canopy depth before shading the terrain they hide.
    // The optional surface buffer owns its own depth until resolve.
    const auto* vegetationOcclusion = treeCulling_ && occlusion && occlusion->coneCount ? occlusion : nullptr;
    if (cropsEnabled_ && !surfaces) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::vegetation);
        AmbientOcclusion::FoliagePass cards(ambientOcclusion_.get());
        drawCropRows();
        drawCropColumns(nearQuery, vegetationOcclusion);
    }
    BeforeTerrain early;
    bool treesPrepared = false;
    const bool reuseTrees = reuseCaptureSelection && !restrictedView;
    const auto drawVegetation = [&](bool trees, bool volumes) {
        if (trees) {
            AmbientOcclusion::FoliagePass cards(ambientOcclusion_.get());
            if (treesPrepared) drawPreparedTrees(TreePass::Camera, TreeDepth::None);
            else drawTrees(nearQuery, TreePass::Camera, vegetationOcclusion, reuseTrees);
        }
        if (volumes) drawForests(nearQuery, false, cameraVisibility_.forests, vegetationOcclusion);
    };
    const auto drawEarlyVegetation = [&](bool trees, bool volumes) {
        frame_stage_profile::Timer vegetation(frame_stage_profile::Stage::vegetation);
        selectBasicShader();
        if (trees) sceneStats_.treeCardOrder = early.cards;
        drawVegetation(trees, volumes);
    };
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::town);
        beginTownPass(camera.position(), projection, &projection);
        if (!cacheRequested) {
            // The horizon eye guard covers the normal 10 cm near plane
            // through 3:1 aspect. Other projections keep ordinary visibility.
            const bool ridge = terrainHorizon_ && sceneCulling_ && !occlusion && !forestViewRange_ &&
                camera.viewMode() == Camera::ViewMode::original && float(width_)/height_ <= 3.f &&
                terrainHorizon_->prepare(camera.position(), camera.direction());
            gatherVisibleSceneDraws(projectionView, camera.position(), projection, occlusion,
                                    ridge ? terrainHorizon_ : nullptr);
        } else if (occlusion && !cachedVisibility) {
            // Far captures are reused after camera turns. Only the live
            // foreground can use this frame's opaque coverage.
            gatherVisibleSceneDraws(projectionView, camera.position(), projection, occlusion);
        }
        // Only the live pass consumes material pages. The distant capture,
        // shadow maps and transparent geometry keep their own programs.
        if (worldShadingCacheEnabled() && !surfaces && daylightTown_ && !insideSunShell_ && !forestViewRange_ &&
            camera.viewMode() == Camera::ViewMode::original) {
            const bool ground = groundFieldEnabled() && groundDetail_->nearbyTerrain &&
                                !(wetAsphalt_ && weather_.roadWetness > 0) && waterImmersion_ == 0.f;
            worldShading_->prepare(*this, camera, projectionView, ground);
        }
        const auto prepareWorld = [&](const WorldShadingCache::Program& program) {
            bindBasicProgram(program.id, program.uniforms);
            prepareCameraProgram();
            worldShading_->bind(program);
        };
        const auto& world = sceneStats_.world;
        const auto prepareGeneralTown = [&] {
            if (surfaces) prepareSurface(surfaceMaterials->town);
            else if (world.ground) prepareWorld(worldShading_->town);
            else if (cacheRequested) selectTownShader();
            else prepareTownShader();
        };
        // Only move draws across a leading terrain source. The surface buffer
        // needs to resolve its own depth before any forward vegetation draws.
        if (!surfaces && !opaqueScene_.empty() && sceneDraws_[opaqueScene_.front()].terrain)
            early = beforeTerrain_;
        const bool specialized = (!cacheRequested || cachedTerrainShader_) && canSpecializeTerrain();
        const bool moveBuildings = early.buildings && opaqueScene_.size() > 1 &&
                                   sceneDraws_[opaqueScene_[1]].surface == GroundSurface::None;
        const bool moveTrees = early.cards == TreeCardOrder::BeforeDepth;
        const bool reordered = moveBuildings || moveTrees || early.forestVolumes;
        std::size_t first = specialized || reordered ? 1 : 0;
        const bool buildingShader = (materials_->buildings.id || surfaces || world.wallPages) &&
                                    daylightTown_ && !insideSunShell_;
        const auto drawBuildings = [&] {
            if (!buildingShader) prepareGeneralTown();
            else if (surfaces) prepareSurface(surfaceMaterials->buildings);
            else if (world.wallPages) prepareWorld(worldShading_->buildings);
            else {
                bindBasicProgram(materials_->buildings);
                prepareCameraProgram();
            }
            if (buildingShader && !surfaces && !reordered && !occlusion && !forestViewRange_ &&
                !gpuBuildings_ && !useAtlas_)
                drawNearWallDepth(first);
            const auto before = sceneStats_.drawCalls;
            first = drawBuildingPrefix(first, nearQuery, cachedVisibility);
            if (surfaces) sceneStats_.surfaces.buildingDraws = sceneStats_.drawCalls - before;
            if (moveBuildings) sceneStats_.earlyBuildingDraws = sceneStats_.drawCalls - before;
        };
        if (moveBuildings) drawBuildings();
        if (moveTrees || early.forestVolumes) drawEarlyVegetation(moveTrees, early.forestVolumes);
        // Terrain originally won ties with building foundations and tree roots.
        // Keep strict comparisons between all other layers, including roads.
        if (reordered) glDepthFunc(sceneReversedDepth ? GL_GEQUAL : GL_LEQUAL);
        if (specialized) {
            const auto index = opaqueScene_.front();
            // Keep the index ranges and vertex executable identical on both camera draws.
            selectStaticChunks(index, nearQuery, sceneCulling_);
            const bool liveGround = !surfaces && index == 0 && !staticChunks_[index]->counts.empty();
            const auto pass = liveGround ? terrainPass(view, projection, occlusion, cacheRequested) : TerrainPass::Direct;
            // Move only the existing biased leaf masks. Terrain still tests
            // strictly against actors and wins ties with the later tree colour.
            // Leave adaptive coverage measurements and half-size targets alone.
            if (liveGround && pass == TerrainPass::Direct && !reordered && early.cards == TreeCardOrder::BeforeShading &&
                treeDepthMode(TreePass::Camera, occlusion) == TreeDepth::Grouped) {
                frame_stage_profile::Timer vegetation(frame_stage_profile::Stage::vegetation);
                const auto depth = prepareTreeBatches(nearQuery, TreePass::Camera, occlusion, reuseTrees);
                treesPrepared = true;
                if (depth != TreeDepth::None) {
                    drawPreparedTrees(TreePass::Camera, depth, true);
                    sceneStats_.earlyTreeDepth = treeStats_.depthTriangles != 0;
                }
            }
            if (surfaces) prepareSurface(surfaceMaterials->terrain);
            else if (world.ground) prepareWorld(worldShading_->terrain);
            else if (cacheRequested && !occlusion) bindBasicProgram(materials_->terrain);
            else prepareTownShader(true);
            if (pass != TerrainPass::Direct) {
                auto& shading = *terrainShading_;
                if (groundTexturesEnabled() && shading.chooseHalf(terrainMaterial_, sceneStats_)) {
                    // Only material colour uses the smaller target. The resolve
                    // still rasterizes the original geometry at camera resolution.
                    shading.beginTarget();
                    sceneStats_.drawCalls += drawSelectedChunks(index);
                    sceneStats_.halfResolutionTerrain = true;
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer_);
                    glViewport(0, 0, width_, height_);
                    bindBasicProgram(shading.program, shading.uniforms);
                    prepareCameraProgram();
                    shading.bindColor();
                }
                if (pass == TerrainPass::Deferred) {
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                    sceneStats_.deferredTerrain = true;
                } else {
                    sceneStats_.terrainQueryIssued = shading.beginCoverage(camera);
                }
            }
            const auto drewTerrain = drawSelectedChunks(index);
            if (sceneStats_.terrainQueryIssued) glEndQuery(GL_SAMPLES_PASSED);
            sceneStats_.drawCalls += drewTerrain;
            if (surfaces) sceneStats_.surfaces.terrainDraws += drewTerrain;
            if (sceneStats_.deferredTerrain) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        } else if (reordered) {
            prepareGeneralTown();
            sceneStats_.drawCalls += drawTownSource(opaqueScene_.front(), nearQuery, sceneCulling_, cachedVisibility);
        }
        if (reordered) glDepthFunc(sceneReversedDepth ? GL_GREATER : GL_LESS);
        if (!moveBuildings && buildingShader && first < opaqueScene_.size() &&
            sceneDraws_[opaqueScene_[first]].surface == GroundSurface::None) drawBuildings();
        if (first < opaqueScene_.size() || !transparentScene_.empty()) prepareGeneralTown();
        drawOpaqueTown(first, nearQuery, cachedVisibility);
        if (surfaces) {
            if (vehicleSource_) {
                prepareSurface(surfaceMaterials->vehicles);
                drawVehicles(projectionView, false, &deferredGlass);
                sceneStats_.surfaces.vehicleDraws = vehicleStats_.drawCalls;
            }
            prepareSurface(surfaceMaterials->lighting);
            if (groundDetail_ && groundDetail_->textures[static_cast<int>(GroundSurface::Grass)])
                setGroundSurface(GroundSurface::Grass);
            else setGroundSurface(GroundSurface::None);
            glUniform1f(actorFogScaleLocation_, playerAttributes_ ? actorEyesight_.fogScale : 1.f);
            surfaces->resolve(*surfaceMaterials, framebuffer_, view, gpuProjection, sceneReversedDepth);
            // Transparent town geometry still uses its ordinary camera program.
            if (!transparentScene_.empty()) prepareTownShader();
        }
        if (sceneStats_.deferredTerrain) {
            // Hills and walls can reject hidden tree cards. The cards that
            // remain still cover ground before its material is evaluated.
            if (early.cards == TreeCardOrder::BeforeShading) drawEarlyVegetation(true, false);
            // The first pass owned exact depth ties. Roads and opaque town
            // surfaces have since replaced strictly closer samples only.
            auto& shading = *terrainShading_;
            if (sceneStats_.halfResolutionTerrain) bindBasicProgram(shading.program, shading.uniforms);
            else if (world.ground) bindBasicProgram(worldShading_->terrain.id, worldShading_->terrain.uniforms);
            else bindBasicProgram(materials_->terrain);
            glDepthFunc(GL_EQUAL);
            glDepthMask(GL_FALSE);
            sceneStats_.terrainQueryIssued = shading.beginCoverage(camera);
            sceneStats_.drawCalls += drawSelectedChunks(0);
            if (sceneStats_.terrainQueryIssued) glEndQuery(GL_SAMPLES_PASSED);
            glDepthMask(GL_TRUE);
            glDepthFunc(sceneReversedDepth ? GL_GREATER : GL_LESS);
            selectTownShader();
        }
        puddleMap.reset();
    }
    selectBasicShader();
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::vegetation);
        // A refresh used this same camera. Portal and indoor queries can have
        // a different frustum and must still select their own foreground.
        if (cropsEnabled_ && surfaces) {
            AmbientOcclusion::FoliagePass cards(ambientOcclusion_.get());
            drawCropRows();
            drawCropColumns(nearQuery, vegetationOcclusion);
        }
        drawVegetation(sceneStats_.treeCardOrder == TreeCardOrder::Normal, !early.forestVolumes);
    }
    staticPass_ = StaticPass::All;
    atlasActive_ = false;
    liveVegetation_.reset();
    const bool bolt = rain_ && weather_.rain > 0 && lighting.lightning.brightness > 0.f;
    if (sky_ || cache || bolt) {
        // Only fill untouched pixels. Pin the depth range to the exact clear
        // value since z = w can round away from one during perspective division.
        const double farDepth = sceneReversedDepth ? 0.0 : 1.0;
        glDepthRange(farDepth, farDepth);
        glDepthFunc(GL_EQUAL);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        if (sky_) sky_->draw(view, projection, lighting, {backgroundSrgb_, atmosphere, camera.position().y},
                             weather_, weatherSeconds);
        if (bolt) rain_->lightning.draw(camera, projectionView, lighting.lightning, atmosphere);
        if (cache) {
            distantCache_->composite(camera, projection);
            materialState_.reset(); // The rectangle bound its color texture on unit zero.
        }
        glDepthRange(0, 1);
        glDepthFunc(sceneReversedDepth ? GL_GREATER : GL_LESS);
        glDepthMask(GL_TRUE);
        selectBasicShader();
    }
    if (!playerAttributes_) {
        drawZombies();
        drawDogs();
    }
    selectBasicShader();
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::props);
        drawFloorplans();
        glUniform1i(materials_->propHighlights, GL_TRUE);
        drawBoxes(projectionView);
        drawDoodads(projectionView);
        if (cameraItems) drawDroppedWeapons(*cameraItems);
        else drawDroppedWeapons(prepareDroppedWeapons(projectionView));
        glUniform1i(materials_->propHighlights, GL_FALSE);
        drawWoundContents(projectionView);
        drawGrenades(projectionView);

        if (streetlightFrame_ && vehicleSource_) selectReceiverShader(ActorMode::Mixed, false);
        else if (vehicleSource_ && materials_->vehicles.id && daylightTown_ && !insideSunShell_ &&
                 !forestViewRange_ && (!surfaces || cameraInCabin_ || !deferredGlass.empty())) {
            bindBasicProgram(materials_->vehicles);
            prepareCameraProgram();
        }
        // The optional surface buffer shades all its records with the same
        // lights, so draw the occupied cockpit forward in either path.
        if (cameraInCabin_) drawCockpit(&beams);
        if (surfaces) drawVehicleGlass(deferredGlass);
        else drawVehicles(projectionView);
        if (activeBasicProgram_ != materials_->general.id) selectBasicShader();
    }
    if (drawOpaque) drawOpaque();
    // Actor eyesight blends over all opaque scenery using existing batches.
    // No actor alpha sorting: depth writes remain enabled by design.
    if (playerAttributes_) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        drawZombies();
        drawDogs();
        glDisable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        selectBasicShader();
    }
    streetlightFrame_ = nullptr;
    streetBinding.reset();
    if (vehiclePatches_) {
        vehiclePatches_->draw(gpuProjection * view, backgroundSrgb_, view, animationSeconds);
        vehicleStats_.contactPatches = vehiclePatches_->contacts();
        vehicleStats_.cabReflections = vehiclePatches_->reflections();
        vehicleStats_.smokePuffs = vehiclePatches_->smokePuffs();
        const auto patches = vehicleStats_.contactPatches + vehicleStats_.cabReflections + vehicleStats_.smokePuffs;
        if (patches) {
            ++vehicleStats_.drawCalls;
            ++vehicleStats_.instancedDrawCalls;
            vehicleStats_.triangles += 2 * patches;
        }
    }
    if (ambientOcclusion_) ambientOcclusion_->draw(gpuProjection, sceneReversedDepth, framebuffer_);
    if (paintLayer_ && (!paintLayer_->strokes.empty() || (paintPreview_ && !paintPreview_->empty()) ||
                        !paintLayer_->bullets.marks().empty() || !paintLayer_->bullets.previews.empty())) {
        if (!paintRenderer_) paintRenderer_=std::make_unique<PaintRenderer>(shaderDirectory_);
        bindBasicProgram(paintRenderer_->program(),paintRenderer_->uniforms());
        applyBasicSamplersAndVisibility();
        applyLighting(camera,shadowView,lighting,atmosphere,beams,flashlightCasting);
        paintRenderer_->draw(camera,float(width_)/float(height_),*paintWorld_,*paintLayer_,paintPreview_);
        selectBasicShader();
    }
    if (groundSource_ && !groundSource_->bindingLines().empty()) {
        if (!bindings_) bindings_ = std::make_unique<BindingRenderer>(shaderDirectory_);
        bindings_->draw(camera, float(width_) / float(height_), groundSource_->bindingLines());
    }
    const bool spraying = particleWater_ && splashes_.until > waterSeconds_;
    if (zombieSource_ || !localBloodMist_.empty() || spraying) {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::bloodDraws);
        auto bursts = zombieSource_ ? zombieSource_->bloodMist().sample(animationSeconds,particleWater_) : std::vector<BloodMistBurst>{};
        bursts.insert(bursts.end(), localBloodMist_.begin(), localBloodMist_.end());
        const auto* particles = zombieSource_ ? &zombieSource_->bloodParticles() : nullptr;
        const double bloodSeconds = bloodEffectSeconds_.value_or(animationSeconds);
        if (spraying || !bursts.empty() || (particles && particles->hasEffects(bloodSeconds))) {
            if (!bloodMist_) bloodMist_ = std::make_unique<BloodMistRenderer>(shaderDirectory_);
            bloodMist_->draw(camera,float(width_)/float(height_),bursts,lighting.unlitColor,
                             particles,bloodSeconds,particleWater_,spraying ? &splashes_ : nullptr,waterSeconds_);
        }
    }
    if (fireSource_ && fireSource_->hasEffects(fireSeconds_)) {
        if (!fire_) fire_ = std::make_unique<FireRenderer>(shaderDirectory_);
        fire_->draw(camera,float(width_)/float(height_),*fireSource_,fireSeconds_);
    }
    if (!torchFlames_.empty()) {
        if (!fire_) fire_=std::make_unique<FireRenderer>(shaderDirectory_);
        fire_->drawTorches(camera,float(width_)/float(height_),torchFlames_,torchSeconds_);
    }
    if (groundSource_) {
        if (!liquids_) liquids_ = std::make_unique<LiquidRenderer>(shaderDirectory_);
        bindBasicProgram(liquids_->program(),liquids_->uniforms());
        applyBasicSamplersAndVisibility();
        applyLighting(camera,shadowView,lighting,atmosphere,beams,flashlightCasting);
        liquids_->draw(camera,float(width_)/float(height_),groundSource_->poses(),
                       groundSource_->liquidDrops(),groundSource_->liquidStains());
        selectBasicShader();
    }
    if (!transparentScene_.empty() || windowWorld_) {
        // A ground page can replace the program normally prepared with opaque town geometry.
        if (sceneStats_.world.ground) prepareTownShader();
        else selectTownShader();
        materialState_.reset(); // External opaque draws and effects precede glass.
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        bool preparedGlass = false, drawingGlass = false;
        for (const auto index : transparentScene_) {
            const auto& source = sceneDraws_[index];
            const auto* modified = modifiedWindowBuilding(index);
            const bool procedural = !modified && model_.meshes[source.primitive].storage == MeshGPU::Storage::WindowQuads;
            // Preserve the sorted blend order, even when a swung sash or
            // another transparent material separates two intact buildings.
            if (procedural != drawingGlass) {
                if (procedural) {
                    bindBasicProgram(windowQuads_->program, windowQuads_->uniforms);
                    if (!preparedGlass) prepareCameraProgram();
                    preparedGlass = true;
                } else selectTownShader();
                drawingGlass = procedural;
            }
            if (procedural) {
                const auto& mesh = applySceneDraw(source);
                windowQuads_->draw(mesh.firstIndex, mesh.count / 6);
            } else if (modified) drawWindowBuilding(*modified);
            else draw(source);
            ++sceneStats_.drawCalls;
        }
        if (drawingGlass) selectTownShader();
        drawWindowShards(camera.position());
        glDepthMask(GL_TRUE);
        selectBasicShader();
    }
    if (grips_ && groundSource_)
        grips_->draw(camera, float(width_) / float(height_), groundSource_->gripPreviews());
    if (lamps) streetlights_->draw(camera, view, gpuProjection, projectionView, atmosphere);
    if (flashlightDustEnabled_ && beams.handheld) {
        if (!flashlightDust_) flashlightDust_ = std::make_unique<FlashlightDust>(shaderDirectory_);
        flashlightDust_->draw(camera, gpuProjection, flashlight, nightLighting_, lighting.beamExposure(),
                              animationSeconds, height_);
    }
    if (groundEffects_) {
        const auto matrix = gpuProjection * view;
        if (groundEffects_->debris && weather_.debris > 0)
            groundEffects_->debris->draw(camera.position(), matrix, dayNightDisplayTint(lighting),
                                          weatherSeconds, weather_.debris);
        if (groundEffects_->fog && weather_.mist > 0) {
            // Lift the mist slightly above the horizon color so it remains visible in dense haze.
            const auto tint = glm::mix(glm::vec3(.94f, .97f, 1.f), glm::vec3(.20f, .25f, .32f), lighting.nightBlend);
            groundEffects_->fog->draw(camera.position(), matrix, glm::mix(backgroundSrgb_, tint, .5f),
                                      weatherSeconds, weather_.mist);
        }
    }
    if (rain_ && weather_.rain > 0) drawRain(camera, weatherSeconds, lighting, beams);
    if (waterline) drawWaterline(*waterline,gpuProjection);
    glBindVertexArray(0);
}

void Renderer::checkErrors(const char* stage) {
    std::ostringstream errors;
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
        errors << " 0x" << std::hex << error;
    if (!errors.str().empty()) throw std::runtime_error(std::string("OpenGL error during ") + stage + ":" + errors.str());
}

void Renderer::setGripModel(const Model& model) {
    grips_ = std::make_unique<GripRenderer>(shaderDirectory_, model);
}
} // namespace viewer
