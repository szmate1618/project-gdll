#pragma once

#include "opengl.hpp"
#include "vegetation_palette.hpp"
#include "window_shards.hpp"
#include "graphics_settings.hpp"
#include "gpu_frame_queue.hpp"
#include "rain_effects.hpp"
#include "weather.hpp"
#include "scene_depth.hpp"
#include "terrain_order.hpp"
#include "building_visibility.hpp"
#include "opaque_scene_order.hpp"
#include "basic_shader_uniforms.hpp"
#include "material_programs.hpp"
#include "player_eyesight.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_map>

#include "camera.hpp"
#include "presentation_viewport.hpp"
#include "vehicle_lod.hpp"
#include "vehicle_panel_draws.hpp"
#include "vehicle_wheel_detail.hpp"
#include "vehicle_rolling_wheels.hpp"
#include "vehicle_seat_fit.hpp"
#include <map>
#include "model.hpp"
#include "model_visibility.hpp"
#include "forest_tree_visibility.hpp"
#include "forest_volume_batch.hpp"
#include "forest_layer.hpp"
#include "forest_visibility.hpp"
#include "zombie_layer.hpp"
#include "dog_layer.hpp"
#include "zombie_palette_cache.hpp"
#include "zombie_visibility.hpp"
#include "sun_lighting.hpp"
#include "shadow_map.hpp"
#include "flashlight.hpp"
#include "torch_item.hpp"
#include "muzzle_flash.hpp"
#include "blood_mist.hpp"
#include "water_splash.hpp"
#include "grenades.hpp"
#include "ground_items.hpp"
#include "atmosphere.hpp"
#include "night_lighting.hpp"
#include "day_night.hpp"
#include "tree_canopy.hpp"
#include "tree_billboard.hpp"
#include "tree_card_split.hpp"
#include "tree_depth_order.hpp"
#include "building_batch.hpp"
#include "building_draw_buffer.hpp"
#include "vegetation_blast.hpp"
#include "distant_scene_cache.hpp"

namespace viewer {
struct PreparedVegetation;
class DogLayer;

class FlashlightDust;
class AmbientOcclusion;
class OpaqueCrowdPass;
class ZombieInstanceStream;
class ZombieGpuCrowd;
class GpuTrees;
enum class TreePass { Camera, SunShadow, FlashlightShadow };
class GpuBuildings;
class BuildingNormalTable;
class SurfaceBuffer;
class WorldShadingCache;
enum class CrowdShading { Standard, TriangleIds, OpaqueForward };
class BirdRenderer;
class RainRenderer;
class SkyRenderer;
class StreetlightRenderer;
class TunnelVisionRenderer;
class BloodMistRenderer;
class LiquidRenderer;
class PaintRenderer;
struct PaintLayer;
struct PaintStroke;
class BindingRenderer;
class GripRenderer;
class FireRenderer;
class FireEffects;
class GpuTimer;
class DoorLayer;
class FloorplanLayer;
struct HouseFloorplan;
class CameraOcclusion;
class WindowLayer;
class WindowQuadBuffer;
struct WindowBuilding;
class CollisionWorld;
class SceneryAtlas;
enum class SceneryStage;
class BoxLayer;
class VehicleLayer;
class VehiclePatchRenderer;
struct VehicleAppearance;
class DoodadLayer;
struct GroundDetail;
struct CropRenderer;
struct CropLayout;
class VegetationCache;
class TerrainShading;
enum class TerrainMaterial { Full, Half, Adaptive };
enum class WindowGeometry { Procedural, Mesh };
enum class GroundSurface;

struct TreeRenderStats {
    std::size_t total = 0, visible = 0, drawCalls = 0;
    std::size_t queriedForestPatches = 0;
    std::size_t fullDetail = 0, sideBillboards = 0, topBillboards = 0, triangles = 0;
    std::size_t depthTriangles = 0; // Subset of triangles submitted for the camera prepass.
    std::size_t colorTriangles() const { return triangles - depthTriangles; }
};

struct ZombieRenderStats {
    std::array<std::size_t, 4> cameraLevels{}, shadowLevels{}, flashlightLevels{};
    std::size_t cameraTriangles = 0, shadowTriangles = 0, flashlightTriangles = 0, distanceCulled = 0;
    std::size_t depthTriangles = 0; // Subset of cameraTriangles drawn before crowd shading.
    std::size_t posePublications = 0, poseRetirements = 0;
    std::size_t mappedInstances = 0; // Camera records consumed directly from the persistent buffer.
};

struct ZombieUpdateStats {
    std::size_t instances = 0, bounds = 0;
    bool full = false;
    std::size_t clockOnly = 0; // Subset of instances that kept their staged record.
    std::size_t transformOnly = 0; // Subset of bounds updates that kept clip and appearance.
};

struct SceneRenderStats {
    std::size_t total = 0, visible = 0, drawCalls = 0;
    int occludedTiles = 0;
    bool fullyCovered = false, portalVisibility = false;
    std::size_t horizonBatches = 0, sunTrees = 0;
    bool deferredTerrain = false;
    bool halfResolutionTerrain = false;
    bool earlyTreeDepth = false; // Nearby leaf masks before direct terrain shading.
    bool daylightTrees = false; // Indexed colour with fixed masks and fog starting at the eye.
    bool clearDayTrees = false; // Subset with a local flashlight and at most one car beam.
    float terrainCoverage = -1.f; // Last usable fraction of camera samples, or unknown.
    int terrainQueryLag = 0;      // Frames for a newly received result, zero otherwise.
    bool terrainQueryIssued = false;
    TreeCardOrder treeCardOrder = TreeCardOrder::Normal;
    std::size_t earlyBuildingDraws = 0;
    bool earlyItemDepth = false;
    std::size_t floorplanDepthDraws = 0;
    bool interiorSunMask = false;
    std::size_t specializedCrowdTriangles = 0;
    struct {
        std::size_t candidates = 0, wallPages = 0;
        bool ground = false, filledWall = false, filledGround = false;
    } world;
    struct {
        bool active = false;
        std::size_t terrainDraws = 0, buildingDraws = 0, vehicleDraws = 0, actorTriangles = 0;
    } surfaces;
};

struct CropRenderOptions {
    bool scrubClumps = false;
    bool fastScrub = true;
};
struct CropRenderStats {
    std::size_t columns = 0, strips = 0, drawCalls = 0;
    std::size_t scrubNear = 0, scrubFar = 0, scrubMerged = 0, scrubClumps = 0, scrubTriangles = 0;
};
struct ForestRenderStats { std::size_t patches = 0, volumes = 0, detailedPatches = 0, drawCalls = 0; };

// The private base is the active program's location snapshot. It keeps shared
// draw helpers independent of whether the current basic program supports wounds.
class Renderer : private BasicShaderUniforms {
public:
    Renderer(const Model& model, const std::filesystem::path& shaderDirectory,
             const TreeLayer* trees = nullptr, const ZombieLayer* zombies = nullptr,
             const ForestLayer* forests = nullptr, const DogLayer* dogs = nullptr,
             bool treeWind = false, WindowGeometry windows = WindowGeometry::Procedural,
             int sunShadowResolution = SunLighting::shadowResolution);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    void resize(int width, int height);
    void setSceneDepthMode(SceneDepthMode mode);
    void setAmbientOcclusion(AmbientOcclusionQuality quality);
    void setAmbientOcclusion(bool enabled) {
        setAmbientOcclusion(enabled ? AmbientOcclusionQuality::Full : AmbientOcclusionQuality::BakedOnly);
    }
    AmbientOcclusionQuality ambientOcclusionQuality() const;
    bool ambientOcclusionEnabled() const { return bool(ambientOcclusion_); }
    SceneDepthMode sceneDepthMode() const { return sceneDepthMode_; }
    bool reversedDepthSupported() const { return clipControl_ != nullptr; }
    // Optional external opaque draws run with depth writes enabled before glass
    // and rain. They must restore the GL state they change before returning.
    // Optional presentation clock drives the scenery cache independently of
    // frozen animation poses. Omission uses monotonic wall time.
    void render(const Camera& camera, double animationSeconds = 0.0,
                const std::function<void()>& drawOpaque = {}, std::optional<double> presentationSeconds = {},
                const std::function<void(const glm::mat4&)>& drawNpcSunShadows = {});
    // Fixed asset/population topology. Borrows this layer through render(); call
    // after owning API/physics changes and keep the layer alive during rendering.
    // Direct edits require ZombieLayer::markRenderChanged()/invalidateRenderData().
    void updateZombies(const ZombieLayer& zombies);
    std::optional<DogShotTrace> traceDogShot(glm::vec3 origin, glm::vec3 direction, const CollisionWorld& world) const;
    std::size_t dogVisibleCount() const { return dogVisibleCount_; }
    // Read-only firearm query against the last camera draw, using the existing
    // zombie visibility grid. Source playback may advance before the next draw;
    // cached transforms and exact displayed animation frames remain authoritative.
    std::optional<ZombieShotTrace> traceZombieShot(glm::vec3 origin, glm::vec3 direction,
                                                 const CollisionWorld& world);
    void updateDoors(const DoorLayer& doors);
    void updateWindows(const CollisionWorld& collision, double seconds);
    void updateFloorplans(const FloorplanLayer& layer);
    // Refresh cached poses after physics or spawning. The source must outlive
    // this renderer; unchanged revisions retain meshes and visibility bounds.
    void updateBoxes(const BoxLayer& boxes);
    // Upload each ground-detail mesh once; instances borrow the live layer.
    void setDoodads(const DoodadLayer& doodads, const std::array<Model,3>& models);
    void updateDoodads(const DoodadLayer& doodads);
    std::size_t doodadVisibleCount() const { return doodadVisibleCount_; }
    // Shared model resources; the physics layer must outlive rendering.
    // Borrow session-owned data. The optional preview is never committed by the renderer.
    void setSprayPaint(const CollisionWorld& world,const PaintLayer& paint,const std::vector<PaintStroke>* preview=nullptr) {
        paintWorld_=&world; paintLayer_=&paint; paintPreview_=preview;
    }
    void setGroundItems(const GroundItems& items, const std::array<Model,weaponIds.size()>& models);
    void setGripModel(const Model& model);
    void loadGrenadeModel(const std::filesystem::path& path, GrenadeKind kind = GrenadeKind::he);
    void updateGrenades(const std::vector<GrenadePose>& poses) { grenadePoses_ = poses; }
    void updateVegetationBlasts(const std::vector<GrenadeExplosion>& explosions);
    void setExplosionLights(const std::vector<MuzzleFlashLight>& lights);

    void setCabinWaterDepth(std::optional<float> depth) { cabinWaterDepth_ = depth; }
    // The local car includes passengers. A third-person camera can be pushed
    // into the cabin by an obstruction.
    void updateVehicles(const VehicleLayer& vehicles, std::optional<std::size_t> driver = {},
                        const std::vector<std::size_t>& remoteDrivers = {}, bool thirdPerson = false);
    // Upscale the scene into a color-only target at window-framebuffer resolution.
    // Binds it for GUI drawing and fits the viewport to the scene for the reticle.
    // The HUD can reset the viewport to the full window; its input then uses
    // window fractions directly. present()/writeScreenshot() include these draws.
    PresentationViewport beginOverlay(int width, int height);
    // Borrow only until the first reticle or HUD draw, which may reuse this texture.
    GLuint sceneColorTexture() const { return colorBuffer_; }
    // Current blood-loss damage (1 = 100%). Apply after world/weapon drawing,
    // before beginOverlay(), so the HUD remains readable in captures and play.
    void applyTunnelVision(float bloodLoss);
    void renderBlack(); // Sleep frame: clear the scene target without any world draws.
    void present(int width, int height);
    void writeScreenshot(const std::filesystem::path& path) const;
    // Borrow an uploaded scene texture. Do not delete it or change its sampler
    // settings; consumers must stop using it before this renderer is destroyed.
    GLuint sceneTexture(std::size_t index) const { return model_.textures.at(index); }
    void setSceneCulling(bool enabled) { sceneCulling_ = enabled; }
    // Borrows the trial until it is replaced or cleared with nullptr.
    void setCameraOcclusion(CameraOcclusion* trial) { cameraOcclusion_ = trial; }
    // Optional outdoor experiments. The horizon is borrowed from this scene.
    void setTerrainHorizon(TerrainHorizon* horizon) { terrainHorizon_ = horizon; }
    void setSunReceiverCulling(bool enabled) { sunReceiverCulling_ = enabled; }
    // An empty override restores automatic selection for live terrain and open water.
    void setDeferredTerrain(std::optional<bool> enabled) { deferredTerrainOverride_ = enabled; }
    void setTerrainMaterial(TerrainMaterial mode) { terrainMaterial_ = mode; }
    void setBeforeTerrain(BeforeTerrain order) { beforeTerrain_ = order; }
    void setAdaptiveScenery(bool enabled);
    void setPredictiveScenery(bool enabled) { predictiveScenery_ = enabled; }
    bool predictiveSceneryEnabled() const { return predictiveScenery_; }
    GpuFrameQueue& frameQueue() { return frameQueue_; }
    void setSceneryOcclusion(SceneryOcclusion* occlusion, SceneryStage stage);
    void setEarlyCrowd(bool enabled) { earlyCrowd_ = enabled; }
    void setFloorplanDepthPrepass(bool enabled) { floorplanDepthPrepass_ = enabled; }
    void setInteriorSunMask(bool enabled) { interiorSunMaskEnabled_ = enabled; }
    void setCrowdShading(CrowdShading mode);
    void setSurfaceBuffer(bool enabled);
    // The original scene is needed once to index the material cache.
    void setCosmeticDetail(CosmeticDetail detail, const Model& model);
    CosmeticDetail cosmeticDetail() const { return cosmeticDetail_; }
    void setWorldShadingCache(bool enabled, const Model& model) {
        setCosmeticDetail(enabled ? CosmeticDetail::Cached : CosmeticDetail::Full, model);
    }
    bool worldShadingCacheEnabled() const { return cosmeticDetail_ == CosmeticDetail::Cached; }
    void setCachedTerrainShader(bool enabled) { cachedTerrainShader_ = enabled; }
    void setRoofBatching(bool enabled) { fixedExteriorBatching_ = enabled; }
    void setWallBatching(bool enabled) { wallBatching_ = enabled; }
    // Cache distant static scenery as one background image or per-group
    // tiles. Switching representations preserves the distance and F7 state.
    void setDistantSceneCache(bool enabled);
    void setSceneryAtlas(bool enabled);
    bool sceneryAtlasEnabled() const { return useAtlas_; }
    bool distantSceneCacheEnabled() const { return distantEnabled_; }
    void setDistantSceneDistance(float meters);
    float distantSceneDistance() const { return distantSceneDistance_; }
    const DistantCacheStats& distantCacheStats() const { return distantStats_; }
    // Optional stationary colour and depth cache for dense daylight views.
    void setVegetationCacheDistance(int metres);
    const DistantCacheStats& vegetationCacheStats() const { return vegetationStats_; }
    void setShadows(bool enabled) { shadows_ = enabled; }
    void setShadowCasters(ShadowCasters level);
    ShadowCasters shadowCasters() const;
    void setSkipHighestDetail(bool enabled) { skipHighestDetail_ = enabled; }
    bool skipHighestDetail() const { return skipHighestDetail_; }
    void setObjectShadows(bool enabled) { objectShadows_ = enabled; }
    // Reallocates the sunlight map between frames. Light coverage is unchanged;
    // projection snapping and PCF texels follow the actual map resolution.
    void setSunShadowResolution(int resolution);
    int sunShadowResolution() const { return shadowMap_->resolution(); }
    // Optional borrowed, non-overlapping GL_TIME_ELAPSED timer. Caller owns it.
    void setSunShadowTimer(GpuTimer* timer) { sunShadowTimer_ = timer; }
    double sunShadowCpuMilliseconds() const { return sunShadowCpuMs_; }
    void setFlashlight(bool enabled) { flashlightEnabled_ = enabled; }
    // Additional world-space beams, independent of the local toggle; no shadow passes.
    void setRemoteFlashlights(const std::vector<FlashlightView>& lights);
    void setFlashlightShadows(bool enabled) { flashlightShadows_ = enabled; }
    void setMuzzleFlash(const MuzzleFlashLight& light) { muzzleFlash_ = light; }
    // Optional local particle/stain clock; standalone uses scene animation seconds.
    void setFireEffects(const FireEffects& fire, double seconds) { fireSource_ = &fire; fireSeconds_ = seconds; }
    void setTorchFlames(const std::vector<TorchFlame>& flames,double seconds) { torchFlames_=flames; torchSeconds_=seconds; }
    void setBloodEffectSeconds(double seconds) { bloodEffectSeconds_ = seconds; }
    // Already aged on the local presentation clock; server mist keeps its own timeline.
    void setWaterEffects(const WaterWorld& water, double seconds) {
        particleWater_ = &water;
        waterSeconds_ = seconds;
    }
    void splash(glm::vec3 point, double seconds, float scale = 1) { splashes_.emit(point,seconds,scale); }
    void setLocalBloodMist(const std::vector<BloodMistBurst>& bursts) { localBloodMist_ = bursts; }
    void setTreeShadows(bool enabled) { treeShadows_ = enabled; }
    void setTreeCanopyShading(bool enabled);
    // Three-dimensional root distance in meters; zero keeps authored cards.
    void setTreeBillboardDistance(float meters);
    void setTreeDepthOrdering(bool enabled) { treeDepthOrdering_ = enabled; }
    // Switch preuploaded index ranges; no image scan or buffer upload per frame.
    void setTreeCardShape(TreeCardShape shape, bool shrubOutlines = false);
    // Keep the original trunk-split comparison independent of canopy fitting.
    void setTreeCardSplitting(bool enabled) {
        setTreeCardShape(enabled ? TreeCardShape::Split : TreeCardShape::Original, shrubOutlines_);
    }
    // Nearest texels/mips by default, in both camera and shadow passes.
    // Disabling restores each vegetation asset's authored texture filters.
    void setTreeNearestFiltering(bool enabled);
    // Horizontal radius inside old forest only; zero disables the cutoff.
    void setOldForestDistance(float meters);
    void setLighting(const SunLighting& lighting) { lighting_ = lighting; }
    void setNight(bool enabled) { night_ = enabled; dayNight_.reset(); }
    // Overrides the fixed lighting palette until the next setNight call.
    void setDayNightLighting(const DayNightLighting& lighting) { dayNight_ = lighting; }
    // Prepare optional passes once at load. Only enabled effects need resources.
    void configureWeather(const WeatherOptions& options, const CollisionWorld& world, bool sky, RainEffects rain);
    // Match cloud positions to the clock used to sample sunlight and moonlight.
    // Without an explicit time the viewer uses its animation clock.
    void setWeather(const WeatherState& state, std::optional<double> weatherSeconds = {});
    void setSky(bool enabled, bool clouds = false);
    // The static world must outlive the effect. Pass nullptr to release it.
    void setFogPatches(const CollisionWorld* world);
    void setWindDebris(const CollisionWorld* world);
    // Pass the validated pole manifest. An empty path disables night lighting.
    void setStreetlights(const std::filesystem::path& poles);
    // Hidden startup draws only, before applying the saved graphics settings.
    const StreetlightRenderer* warmMaterials(const Camera& camera, const Model& model, BirdRenderer* birds = nullptr,
                                            CosmeticDetail startupDetail = CosmeticDetail::Full);
    // Borrow only during render's drawOpaque callback, while the field is bound.
    const StreetlightRenderer* streetlightFrame() const { return streetlightFrame_; }
    void setRain(bool enabled, RainEffects effects = {});
    void setFlashlightDust(bool enabled) { flashlightDustEnabled_ = enabled; }
    void setVehicleLighting(bool enabled) { vehicleLighting_ = enabled; }
    bool vehicleLightingEnabled() const { return vehicleLighting_; }
    void setRemoteHeadlightRange(int meters) { remoteHeadlightRange_ = meters; }
    int remoteHeadlightRange() const { return remoteHeadlightRange_; }
    void setHaze(bool enabled) { haze_ = enabled; }
    // The existing grass comparison switch covers all decorative ground detail.
    void setTerrainGrass(bool enabled);
    // Optional visual layer with its own immutable terrain query.
    void loadCrops(const std::filesystem::path& map, const std::filesystem::path& textures,
                   const Model& scene, CropRenderOptions options = {});
    void loadCrops(CropLayout layout, CropRenderOptions options);
    void setCropsEnabled(bool enabled);
    void setScrubClumps(bool enabled);
    void setFastScrub(bool enabled);
    const CropRenderStats& cropStats() const { return cropStats_; }
    void setGroundFog(bool enabled) { groundFog_ = enabled; }
    void setAtmosphere(const Atmosphere& atmosphere) { atmosphere_ = atmosphere; }
    // Effective fog for the current render camera, including submersion,
    // day/night color and enabled atmospheric layers. Used by scene callbacks.
    Atmosphere cameraAtmosphere() const;
    const VisibilityIndex& cameraBuildingIndex() const { return buildingVisibility_.cameraIndex(); }
    const SceneRenderStats& sceneStats() const { return sceneStats_; }
    // Diagnostic GL buffer queries for the scene upload, outside frame timing.
    struct SceneBufferSizes {
        std::size_t meshBytes = 0, windowQuadBytes = 0;
        std::size_t buildingBatchBytes = 0, buildingNormalBytes = 0;
    };
    SceneBufferSizes sceneBufferSizes() const;
    void setVehicleAssets(const std::filesystem::path& directory, const CollisionWorld* ground = nullptr);
    // Available during the scene draw only for an occupied, fitted cabin.
    const PlayerSeatFit* drivingSeat() const;
    void setVehicleInstancing(bool enabled) { vehicleInstancing_ = enabled; }
    void setVehicleDistanceDetail(bool enabled) { vehicleDistanceDetail_ = enabled; }
    // Draw/query counters describe the camera pass. Bounds update counts are
    // shared preparation; shadows retain independent frustum queries.
    struct VehicleStats {
        std::array<std::size_t, 4> levels{};
        std::size_t triangles = 0, drawCalls = 0, distanceCulled = 0;
        std::size_t cockpitDepthTriangles = 0; // Included in triangles.
        std::size_t instancedDrawCalls = 0, transparentDrawCalls = 0;
        std::size_t roundedWheelCars = 0, posedWheelCars = 0, wheelUploads = 0, residentWheelSets = 0;
        std::size_t contactPatches = 0, cabReflections = 0, smokePuffs = 0;
        std::size_t rangeCandidates = 0, testedNodes = 0, testedInstances = 0, boundsUpdated = 0;
    };
    const VehicleStats& vehicleStats() const { return vehicleStats_; }
    // Unique 2D material textures across the currently loaded vehicle LoDs.
    std::size_t vehicleTextureCount() const { return vehicleTextures_.size(); }
    void setTreeCulling(bool enabled) { treeCulling_ = enabled; }
    void setZombieDistanceDetail(bool enabled) { zombieDistanceDetail_ = enabled; }
    void setZombieDrawDistance(float meters) { zombieDrawDistance_ = meters; }
    void setZombieShadows(bool enabled) { zombieShadows_ = enabled; }
    void setZombieCulling(bool enabled) { zombieCulling_ = enabled; }
    // Between frames. Returns false if the optional mapping could not be created.
    bool setPersistentZombieInstances(bool enabled);
    // Copies the observing player's attributes. Eyesight affects camera color
    // and visibility only; actor simulation and shadow lists stay independent.
    // Bare renderers keep their raw display until attributes are supplied.
    void setPlayerAttributes(const PlayerAttributes& attributes);
    void clearPlayerAttributes() { playerAttributes_.reset(); }
    const TreeRenderStats& treeStats() const { return treeStats_; }
    const ForestRenderStats& forestStats() const { return forestStats_; }
    std::size_t zombieCount() const { return zombieCount_; }
    // Unique 2D material textures across all zombie models and variants.
    std::size_t zombieTextureCount() const { return zombieTextures_.size(); }
    std::size_t zombieVisibleCount() const { return zombieVisibleCount_; }
    std::size_t zombieDrawCalls() const { return zombieDrawCalls_; }
    const ZombieRenderStats& zombieRenderStats() const { return zombieRenderStats_; }
    const ZombieUpdateStats& zombieUpdateStats() const { return zombieUpdateStats_; }
    const ZombiePaletteStats& zombiePaletteStats() const { return zombiePaletteStats_; }
    const ZombieVisibilityStats& zombieVisibilityStats() const { return zombieVisibilityStats_; }
    static void checkErrors(const char* stage);

private:
    void prepareDistantScene(const Model& model);
    void releaseDistantScene() noexcept;
    bool keepStaticBounds(const VisibilityBounds& bounds) const;
    bool keepVegetationBounds(const VisibilityBounds& bounds) const;
    bool keepStaticDraw(std::size_t index) const;
    bool hiddenScenery(const VisibilityBounds& bounds) const;
    void partitionSceneryDraws(glm::vec3 eye, const glm::mat4& projection);
    SceneryOcclusion* sceneryOcclusion_ = nullptr;
    SceneryStage sceneryStage_{};
    bool sparseCapture_ = false, partitionedScenery_ = false;
    bool shareChunkSelection_ = false;
    const VisibilityBounds& cacheBoundsForDraw(std::size_t index, glm::vec3 eye, const glm::mat4& projection) const;
    bool hasDistantStatic(const Camera& camera, const glm::mat4& projection);
    static bool largeSceneDraw(const VisibilityBounds& bounds);
    void prepareStaticChunks(std::size_t index, const Model& model);
    void selectStaticChunks(std::size_t index, const glm::mat4& projectionView, bool cull);
    bool drawSelectedChunks(std::size_t index);
    void setSpecializedSceneryMatrices(const glm::mat4& view, const glm::mat4& gpuProjection);
    void drawStaticScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& gpuProjection,
                         const glm::mat4& liveProjection);
    enum class StaticPass { All, Near, Far };
    StaticPass staticPass_ = StaticPass::All;
    bool distantEnabled_ = false;
    float distantSceneDistance_ = 1000;
    bool objectShadows_ = true, skipHighestDetail_ = false;
    friend class SceneryAtlas;
    bool useAtlas_ = false, atlasActive_ = false;
    std::unique_ptr<SceneryAtlas> atlas_;
    std::unique_ptr<DistantSceneCache> distantCache_;
    std::unique_ptr<VegetationCache> vegetationCache_;
    void invalidateVegetationCache();
    void drawCachedVegetation(const glm::mat4& projectionView, bool reuseSelection);
    DistantCacheStats vegetationStats_;
    bool capturingVegetation_ = false;
    std::optional<HorizontalVisibilityRange> liveVegetation_;
    bool adaptiveScenery_ = false, predictiveScenery_ = true, cachedTerrainShader_ = true;
    GpuFrameQueue frameQueue_;
    bool canSpecializeTerrain() const;
    DistantCacheStats distantStats_;
    struct StaticChunk { VisibilityBounds bounds; GLsizei count; std::size_t offset; };
    struct SourceRun { GLsizei firstIndex; std::uint32_t chunk; };
    struct StaticChunks {
        GLuint buffer = 0;
        double maxHorizontalSpan = 0;
        std::optional<std::size_t> lastDistant;
        std::vector<StaticChunk> chunks;
        VisibilityIndex visibility;
        FrustumCache cameraFrustum;
        std::vector<std::size_t> visible, nearVisible;
        // Consecutive index ranges in the original map-wide primitive.
        std::vector<SourceRun> sourceRuns;
        // The terrain color pass replays its depth draw after other meshes.
        bool originalOrder = false;
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
        void addRange(GLsizei count, std::size_t byteOffset);
    };
    std::vector<std::unique_ptr<StaticChunks>> staticChunks_;
    bool hasDistantChunks(StaticChunks& chunks, const glm::mat4& projectionView, glm::vec3 eye) const;
    void selectSourceRanges(StaticChunks& chunks, GLsizei endIndex);
    std::vector<unsigned char> selectedChunks_;
    std::vector<bool> staticCacheable_;
    std::vector<VisibilityBounds> fixedExteriorCacheBounds_, wallCacheBounds_, treeCacheBounds_;
    PFNGLCLIPCONTROLPROC clipControl_ = nullptr;
    SceneDepthMode sceneDepthMode_ = SceneDepthMode::Conventional32;
    const HorizontalVisibilityRange* forestVisibilityRange() const {
        return forestViewRange_ ? &*forestViewRange_ : nullptr;
    }
    struct MeshGPU {
        GLuint vao = 0, vbo = 0, ebo = 0;
        GLsizei count = 0;
        int material = -1;
        glm::vec3 center{0};
        // The first mesh owns all three GL names for a page. Other meshes
        // borrow its VAO and address their own local 16-bit index range.
        enum class Storage { Standalone, PageOwner, PageMember, WindowQuads };
        Storage storage = Storage::Standalone;
        GLint baseVertex = 0;
        GLuint firstIndex = 0; // First record for procedural glass.
        void createBuffers();
        void drawBound() const;
    };
    struct DrawGPU {
        std::size_t primitive;
        glm::mat4 transform;
        glm::mat3 normalMatrix;
        glm::vec3 center;
        bool mirrored;
        bool buildingDetail = false;
        bool terrain = false, road = false, railway = false;
        GroundSurface surface{};
        float wallFloor = 0.f;
        const BuildingDrawRange* poleCell = nullptr;
    };
    struct ModelGPU {
        std::vector<MeshGPU> meshes;
        std::vector<GLuint> textures; // Vehicle LoDs and zombie variants borrow their material textures.
        std::vector<Material> materials;
        GLuint baseTexture(const Material& material) const {
            const auto index = static_cast<std::size_t>(material.baseColorTexture);
            return index < textures.size() ? textures[index] : 0;
        }
    };
    struct SharedTextures {
        struct Entry {
            std::string digest;
            int width, height;
            Texture sampler;
            GLint format;
            GLfloat anisotropy;
            GLuint name = 0;
        };
        std::vector<Entry> entries;
        std::size_t size() const { return entries.size(); }
        bool acquire(const ImageData&, const Texture&, GLint format, GLfloat anisotropy, GLuint& binding);
        void releaseFrom(std::size_t first = 0) noexcept;
    };
    std::unique_ptr<WindowQuadBuffer> windowQuads_;
    const WindowBuilding* modifiedWindowBuilding(std::size_t draw) const;
    void drawWindowBuilding(const WindowBuilding& building);
    void drawWindowShards(glm::vec3 eye);
    struct WindowMesh { ModelGPU gpu; std::uint64_t revision=0; bool visible=false; };
    std::unordered_map<std::size_t,WindowMesh> windowMeshes_;
    const CollisionWorld* windowWorld_=nullptr;
    double windowSeconds_=0;
    WindowShards shards_;
    ModelGPU shardMesh_;
    std::size_t shardCapacity_=0;
    MeshGPU& bindWindowMesh(ModelGPU& gpu);
    void streamWindowMesh(ModelGPU& gpu, const Primitive& mesh);
    struct TreeGPUInstance {
        glm::mat4 transform;
        TreeCanopyShade canopy;
    };
    struct TreeBatch {
        ModelGPU model;
        std::vector<TreeCardRanges> cards;
        bool shrub = false;
        std::vector<std::array<GLint, 2>> textureFilters;
        std::vector<DrawGPU> draws;
        GLuint instanceBuffer = 0;
        std::array<std::vector<TreeGPUInstance>, 3> visibleInstances;
        static constexpr std::size_t depthGroupCount = 3;
        std::array<std::size_t, depthGroupCount> depthEnds{};
        std::size_t previousNearCount = 0;
        std::vector<GLuint> indexedVaos;
        std::array<std::vector<GLuint>, 3> visibleIds;
        std::optional<TreeBillboardLayout> billboard;
    };
    // Billboard selection needs just the asset and root. Keep the much
    // larger matrices and canopy samples out of that traversal.
    struct TreeDrawInfo {
        std::size_t asset;
        glm::vec3 root;
        float soilRadius;
    };
    struct VisibilityPassState {
        VisibilityQueryState scene;
        ForestTreeVisibilityQueryState billboardTrees, authoredTrees;
        VisibilityQueryState forests;
    };
    struct ForestVolumeBatchGPU {
        std::vector<ForestVolumeRange> ranges;
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
    };
    struct ZombieGPUInstance {
        glm::mat4 transform;
        float phase;
        float clipFirstFrame;
        float clipFrameCount; // Zero selects the uniform idle frame count.
        float woundBase = 0; // Triangle-mask texel offset + 1; zero is intact.
        float animationFrame;
        float liveSkinning;
        float animationStep; // Nonzero bypasses interpolation and second-pose fetches.
        float boneBase; // Matrix offset into the batch's skinning palette, or -1.
        float bodyStains; // Packed 24-bit region intensities are exact in float32.
    };
    static ZombieGPUInstance zombieGPUInstance(const AnimatedModel& asset, const ZombieInstance& instance,
                                               float boneBase = -1.0f);
    enum class ZombieRenderClip : std::uint8_t { Idle, Walk, Run, AttackLeft, AttackRight };
    struct ZombieRenderState {
        std::size_t asset = 0, local = 0;
        glm::vec3 center{0};
        float displayedDistance = 0;
        double animationSeconds = -1; // Selected clip clock; negative idle uses the shared clock.
        float displayedFrame = -1; // Last camera pose; source snapshots can already be newer.
        int severedJoint = -1;
        ZombieRenderClip clip = ZombieRenderClip::Idle;
        bool ragdoll = false, wounded = false;
        // The asset is fixed. A change of list or slot invalidates all three copies.
        struct {
            std::uint8_t list : 4;
            std::uint8_t mappedFrames : 4;
        } cameraHistory{};
        GLsizei cameraSlot = -1;
    };
    static_assert(sizeof(ZombieRenderState) <= 56, "Zombie selection state must remain compact");
    struct DisplayedZombieAttack {
        glm::mat4 transform{1}, root{1};
        std::vector<glm::mat4> bones;
    };
    struct ZombiePoseTransition {
        std::shared_ptr<ZombieAnimationBlend> blend;
        std::vector<glm::mat4> palette;
        double startSeconds = -1;
        std::uint64_t revision = 0;
    };
    struct ZombieClipTiming {
        float duration = 0;
        std::size_t frameCount = 0;
    };
    struct ZombieGeometry {
        ModelGPU model;
        bool opaquePassCompatible = false;
        // Two isolated stains can split a mesh into five consecutive draws.
        struct EarlyRange { GLsizei end; bool specialized; };
        using EarlyRanges = std::array<EarlyRange, 5>;
        std::size_t prepareEarlyRanges(EarlyRanges& ranges, bool haveStains) const;
        GLuint instanceBuffer = 0;
        std::vector<GLuint> animationBuffers, animationTextures;
        std::vector<GLuint> skinningBuffers;
        std::vector<GLint> skinningEnabled;
        GLint skinningBoneCount = 0;
        // Per primitive, matching uAnimationLayout in basic.vert.
        std::vector<glm::ivec3> animationLayouts;
        GLsizei count = 0;
        GLint frameCount = 0;
        GLsizei cameraCount = 0, earlyCameraCount = 0;
        // Only the lowest detail's regular camera list can use the current
        // segment. All other lists keep using the normal instance buffer.
        std::byte* mappedCamera = nullptr;
        std::uint8_t mappedFrameBit = 0;
        GLsizei mappedCount = 0;
        ZombieGPUInstance& cameraRecord(ZombieRenderState& render, std::size_t level, bool early,
                                        const ZombieGPUInstance& staged, bool reusable);
        // Camera exteriors are partitioned while selecting visible instances.
        // Shadow lists retain their independent geometry and masking policy.
        std::vector<ZombieGPUInstance> cameraInstances, woundedCameraInstances, earlyCameraInstances;
        std::vector<ZombieGPUInstance> depthInstances, shadowInstances, flashlightInstances;
    };
    struct ZombieBatch : ZombieGeometry {
        struct WoundRow {
            std::size_t offset;
            std::uint64_t revision;
            int severedJoint;
            // Sparse hit-query copy of the GPU mask, excluding severed-mesh
            // correspondence vertices. Changes only when this row is uploaded.
            ZombieWound displayedWound;
        };
        GLuint woundBuffer = 0, woundTexture = 0;
        std::size_t woundStride = 0, woundLimit = 0;
        std::vector<std::uint8_t> woundBytes;
        std::unordered_map<std::size_t, WoundRow> woundRows;
        std::vector<std::size_t> freeWoundRows;
        std::vector<ZombieGeometry> lods;
        std::vector<ZombieGeometry> severed;
        // Original and severed anatomical caps are camera-only, uploaded on demand.
        std::vector<ZombieWoundGeometry> woundSurfaces;
        std::vector<ZombieGeometry> closures;
        std::vector<std::size_t> sourceIndices;
        std::vector<ZombieGPUInstance> staging;
        std::array<ZombieClipTiming, 5> clipTimings; // Idle, walk, run, left/right attack.
        float idleFrameBase = 0; // Shared render time before each actor's phase.
        bool canBlendAnimations = false;
        std::unique_ptr<ZombiePaletteCache> palettes;
        VisibilityBounds animationBounds, bindBounds;
        std::vector<VisibilityBounds> instanceBounds;
        std::vector<VisibilityBounds> poseBounds;
        std::vector<std::uint64_t> poseVersions;
        std::vector<bool> livePoses;
        std::vector<bool> removedPoses;
    };
    void release() noexcept;
    void configureSceneDepth();
    static void releaseMeshes(const ModelGPU& model) noexcept;
    static void releaseModel(ModelGPU& model) noexcept;
    void uploadModel(const Model& source, ModelGPU& destination,
                     const std::vector<Primitive>* geometry = nullptr, SharedTextures* shared = nullptr,
                     const PreparedVegetation* prepared = nullptr, PlantPaint paint = {});
    template<class T> struct BuildingUploadPage;
    void uploadMeshes(const std::vector<Primitive>& source, ModelGPU& destination,
                      const Model* scene = nullptr);
    static void bindMeshAttributes(bool byteColors);
    void uploadBuildingBatches(const Model& source);
    bool drawRainSurfaces(const VisibilityBounds& area, GLint modelLocation, GLint groundLocation);
    void drawOpaqueTown(std::size_t first, const glm::mat4& query, const OcclusionView* occlusion = nullptr);
    void drawNearWallDepth(std::size_t first);
    std::size_t drawBuildingPrefix(std::size_t first, const glm::mat4& query, const OcclusionView* occlusion);
    void beginTownPass(glm::vec3 eye, const glm::mat4& projection,
                       const glm::mat4* cameraLens, bool sunShadow = false);
    std::size_t queueBuildingDraw(const BuildingDrawRange& range);
    std::size_t flushBuildingDraws();
    void drawBoxes(const glm::mat4& projectionView);
    void drawFloorplans(bool staticOnly = false);
    void updateInteriorSunMasks(const FloorplanLayer& layer);
    void applyInteriorSunOcclusion(const Camera& camera);
    void drawDoodads(const glm::mat4& projectionView, bool shadowPass = false);
    void releaseDoodads() noexcept;
    struct VehicleGlass {
        const ModelGPU* model;
        std::size_t primitive;
        glm::mat4 transform;
        float distance;
        const VehicleAppearance* appearance;
        glm::vec4 finish, damageFit;
        const VehiclePanelDraws* panels = nullptr;
        std::size_t pass = 0;
    };
    void drawVehicles(const glm::mat4& projectionView, bool shadowPass = false,
                      std::vector<VehicleGlass>* deferredGlass = nullptr);
    void submitVehicleDraws(bool shadowPass, std::vector<VehicleGlass>* deferredGlass = nullptr);
    void drawVehicleGlass(std::vector<VehicleGlass>& glass);
    void setVehiclePass(const VehiclePanelDraws* panels, std::size_t pass = 0);
    void setVehicleAppearance(const VehicleAppearance* fit, glm::vec4 damageFit = {});
    void drawVehicleMesh(const ModelGPU& model, const MeshGPU& mesh, const glm::mat4& transform,
                         bool shadowPass, bool twoSided = false);
    void renderFrame(const Camera& camera, double animationSeconds, const std::function<void()>& drawOpaque,
                     std::optional<double> presentationSeconds,
                     const std::function<void(const glm::mat4&)>& drawNpcSunShadows, bool warmZombieShadow);
    void warmInteriorDraws();
    void prepareIdleFlashlightCaster();
    void warmVehicleDraws();
    void clearVehicleDraws();
    void prepareVehicleDraws(const Camera& camera, const glm::mat4& projection);
    void releaseVehicleAssets() noexcept;
    void resetVehicleVisibility();
    void syncVehicleInstances();
    void loadVehicleRenderAsset(const VehicleConfig& config);
    void initializeVehicleInstances(ModelGPU& model, GLuint& buffer, bool body = false);
    struct SceneBeams {
        FlashlightView flashlight;
        bool handheld = false;
        // The surface shader gets compact lists of visible front and rear groups.
        // Rain samples particle centres that can lie outside the camera frustum.
        struct HeadlightBeam {
            glm::vec4 origin{0};    // World position and range in metres.
            glm::vec4 direction{0}; // Unit forward axis and number of working lamps.
            glm::vec4 shape{0};     // Unit down axis and extra near-field spread in m².
        };
        std::array<HeadlightBeam, maxHeadlightVehicles> headlights{}, rainHeadlights{};
        std::array<glm::vec4, 2 * maxHeadlightVehicles> headlightLenses{};
        std::array<glm::vec4, maxHeadlightVehicles> rearLampBounds{};
        std::array<glm::vec4, 4 * maxHeadlightVehicles> rearLamps{};
        int headlightCount = 0, rearLampGroupCount = 0;
        bool driverHeadlights = false; // The first beam belongs to the occupied car.
        float flashlightFar = 0.f;
        float muzzleFlashFar = 0.f;
        float headlightNear = std::numeric_limits<float>::max();
        float headlightFar = 0.f;
        float reach() const { return std::max(flashlightFar, headlightFar); }
    };
    SceneBeams sceneBeams(const Camera& camera, const Frustum& frustum) const;
    void addVehicleLights(SceneBeams& beams, std::size_t index, glm::vec3 eye, const Frustum& frustum) const;
    void applyVehicleLights(const SceneBeams& beams);
    glm::mat4 steeringWheelTransform(std::size_t car) const;
    void drawCockpit(const SceneBeams* lighting);
    void drawRain(const Camera& camera, double seconds, const DayNightLighting& lighting, const SceneBeams& beams);

    void setupInstanceMatrices(ModelGPU& model, GLuint& buffer);
    void releaseDroppedWeapons() noexcept;
    // Counts GL submissions, including any preceding building ranges flushed in source order.
    std::size_t drawTownSource(std::size_t index, const glm::mat4& projectionView, bool cullChunks,
                               const OcclusionView* cachedVisibility = nullptr);
    std::vector<VisibilityBounds> uploadTrees(const TreeLayer& trees, const ForestLayer* forests);
    void uploadTreeRecords(const std::string& treeDefines);
    void chooseDaylightTreeColor(const DayNightLighting& lighting, const Atmosphere& atmosphere,
                                 const SceneBeams& beams);
    void selectTreeShader();
    void drawTrees(const glm::mat4& projectionView, TreePass pass,
                   const OcclusionView* occlusion = nullptr, bool reuseCaptureSelection = false);
    enum class TreeDepth { None, Grouped, Full };
    TreeDepth treeDepthMode(TreePass pass, const OcclusionView* occlusion) const;
    // Selection belongs to this pass. Depth and colour can be separated by
    // town draws, but must consume the batches before another tree selection.
    TreeDepth prepareTreeBatches(const glm::mat4& projectionView, TreePass pass,
                                 const OcclusionView* occlusion, bool reuseCaptureSelection);
    void drawPreparedTrees(TreePass pass, TreeDepth depth, bool depthOnly = false);
    void submitTreeBatches(bool indexed, TreePass pass, std::optional<std::size_t> depthGroup = std::nullopt);
    void drawCropRows();
    void drawCropColumns(const glm::mat4& projectionView, const OcclusionView* occlusion);
    void uploadForests(const ForestLayer& forests);
    void prepareForestView(const Camera& camera);
    void drawForests(const glm::mat4& projectionView, bool shadowPass, VisibilityQueryState& temporal,
                     const OcclusionView* occlusion = nullptr);
    void uploadZombies(const ZombieLayer& zombies);
    void updateZombieInstance(std::size_t id, bool bounds, bool full);
    void updateZombieWorldBounds(std::size_t id, ZombieRenderState& render, ZombieBatch& batch);
    void beginZombiePoseTransition(std::size_t id, bool full);
    void prepareZombiePoseTransitions(double seconds);
    void finishZombiePoseTransition(std::size_t id);
    void updateZombieTransitionBounds(std::size_t id, const std::vector<glm::mat4>& palette);
    float zombieRenderAnimationFrame(std::size_t id) const;
    void updateZombieWound(std::size_t id, ZombieBatch& batch, ZombieGPUInstance& instance);
    void warmCombatDraws();
    void warmZombieMesh(const ZombieGeometry& geometry, bool torsoBackfaces);
    void warmWoundedDraws();
    void drawWoundContents(const glm::mat4& projectionView);
    void submitWoundContents(const std::array<std::vector<glm::mat4>, 3>& visible);
    void releaseWoundContents() noexcept;
    void uploadZombieGeometry(const AnimatedModel& source, ZombieGeometry& geometry, std::size_t capacity,
                              GLint maximumTexels, SharedTextures* shared = nullptr, bool severed = false);
    static void bindZombieInstances(GLuint buffer, std::size_t byteOffset);
    void prepareZombieDraws(const Frustum& cameraFrustum, const Frustum* lightFrustum,
                            const Camera& camera, const glm::mat4& projection, double seconds, const Frustum* flashlightFrustum);
    bool earlyCrowd_ = false, hasEarlyCrowd_ = false, earlyCrowdStained_ = false;
    float earlyCrowdCoverage_ = 0.f;
    std::size_t visibilityCaptureTriangles() const;
    std::unique_ptr<OpaqueCrowdPass> opaqueCrowd_;
    enum class ZombiePass { Camera, EarlyCamera, CrowdDepth, OpaqueCrowd, Surface, SunShadow, FlashlightShadow };
    void drawCrowdDepth(const Camera& camera, const glm::mat4& projection);
    void drawZombies(ZombiePass pass = ZombiePass::Camera);
    void uploadDogs(const DogLayer& dogs);
    void prepareDogDraws(const Frustum& camera, const Frustum* sun, const Frustum* flashlight,
                         const Camera& view, double seconds);
    void drawDogs(ZombiePass pass = ZombiePass::Camera);
    void releaseDogs() noexcept;
    void drawZombieGroup(ZombiePass pass, bool wounds);
    void setZombieInstanceUniforms(bool shadowPass);
    void bindZombieMesh(const ZombieGeometry& geometry, std::size_t primitive, GLuint palette, bool torsoBackfaces);
    void drawSunShadows(const SunShadowView& shadowView, double seconds, const SunReceiverRegion* region,
                        const std::function<void(const glm::mat4&)>& drawNpcSunShadows);
    void drawFlashlightShadows(const FlashlightView& view, double seconds);
    void drawShadowCasters(const glm::mat4& view, const glm::mat4& projection, double seconds,
                           ZombiePass pass, glm::vec3 detailEye, const glm::mat4& query);
    DayNightLighting lightingForFrame() const;
    void applyLighting(const Camera& camera, const SunShadowView& shadowView,
                       const DayNightLighting& lighting, const Atmosphere& atmosphere,
                       const SceneBeams& beams, bool flashlightCasting);
    void releaseZombies() noexcept;
    struct MaterialState {
        glm::vec4 baseColor;
        GLuint texture;
        int alphaMode;
        float alphaCutoff, minifiedAlphaCutoff;
        bool unlit;
        WallFinish wallFinish;
    };
    // Material uniforms belong to the active program; texture is the unit-0 2D binding.
    // Culling/winding remain explicit because individual layers override them.
    std::optional<MaterialState> materialState_;
    enum class ActorMode { Baked, Mixed, Wounded };
    void bindBasicProgram(const MaterialPrograms::Program& program) { bindBasicProgram(program.id, program.uniforms); }
    void selectBasicShader() { bindBasicProgram(materials_->general); }
    GLint selectReceiverShader(ActorMode mode, bool actorEyesight);
    void selectTownShader();
    void bindBasicProgram(GLuint program, const BasicShaderUniforms& uniforms);
    void applyBasicSamplersAndVisibility();
    void applyMaterial(const ModelGPU& model, int index, bool mirrored);
    void applyMaterial(const ModelGPU& textures, const Material& material, bool mirrored, bool packedSolid = false);
    void setGroundSurface(GroundSurface surface);
    void updateGroundField(glm::vec3 eye);
    void drawSurfaceRegion(std::size_t index, const VisibilityBounds& area, GLint modelLocation);
    const MeshGPU& applySceneDraw(const DrawGPU& draw);
    const MeshGPU& bindSceneMesh(const DrawGPU& draw);
    void draw(const DrawGPU& draw);
    void drawGrenades(const glm::mat4& projectionView);
    void gatherVisibleSceneDraws(const glm::mat4& projectionView, const glm::vec3& eye,
                                 const glm::mat4& projection, const OcclusionView* occlusion = nullptr,
                                 const TerrainHorizon* horizon = nullptr,
                                 const HorizontalVisibilityRange* liveBatches = nullptr,
                                 SceneryOcclusion* scenery = nullptr, bool expanded = false);
    const Material& material(const ModelGPU& model, int index) const;
    std::filesystem::path shaderDirectory_;
    GLuint framebuffer_ = 0, colorBuffer_ = 0, depthBuffer_ = 0;
    std::unique_ptr<AmbientOcclusion> ambientOcclusion_;
    std::unique_ptr<SurfaceBuffer> surfaceBuffer_;
    friend class WorldShadingCache;
    // Keep compiled programs, wall indexing and texture storage across mode changes.
    std::unique_ptr<WorldShadingCache> worldShading_;
    CosmeticDetail cosmeticDetail_ = CosmeticDetail::Full; // Direct rendering until preferences are applied.
    TerrainMaterial terrainMaterial_ = TerrainMaterial::Adaptive;
    std::unique_ptr<TerrainShading> terrainShading_;
    GLuint activeBasicProgram_ = 0;
    MaterialPrograms detailedMaterials_{false}, plainMaterials_{true};
    const MaterialPrograms* materials_ = &detailedMaterials_;
    std::vector<std::size_t> asphaltSources_;
    struct WetAsphalt {
        struct Surface {
            Surface(const std::filesystem::path& directory, bool daylight, bool puddles, bool plain);
            ~Surface();
            GLuint program;
            BasicShaderUniforms uniforms;
            GLint shelterMap, shelter, time, wetness;
        };
        WetAsphalt(const std::filesystem::path& directory, bool puddles);
        bool puddles;
        Surface general, daylight, plainGeneral, plainDaylight;
    };
    const WetAsphalt::Surface& selectWetAsphaltShader();
    std::unique_ptr<WetAsphalt> wetAsphalt_;
    TerrainHorizon* terrainHorizon_ = nullptr;
    bool sunReceiverCulling_ = false;
    std::optional<bool> deferredTerrainOverride_;
    BeforeTerrain beforeTerrain_ = treesBeforeShading;
    struct WaterFace {
        std::size_t triangle;
        bool doubleSided;
    };
    std::map<std::size_t, WaterFace> waterFaces_;
    std::vector<std::array<glm::vec3, 3>> waterTriangles_;
    VisibilityIndex waterIndex_;
    std::vector<std::size_t> waterCandidates_;
    std::optional<float> cabinWaterDepth_;
    float waterImmersion_ = 0.f;
    void recordWaterFaces(std::size_t source, const Primitive& mesh, const DrawGPU& draw,
                          std::vector<VisibilityBounds>& bounds);
    GLuint waterlineProgram_ = 0, waterlineVao_ = 0, waterlineDepth_ = 0;
    std::optional<glm::vec3> updateWaterImmersion(glm::vec3 eye, const glm::mat4& view, const glm::mat4& projection);
    void drawWaterline(glm::vec3 plane, const glm::mat4& projection);
    Atmosphere waterAtmosphere() const;
    enum class TerrainPass { Direct, AdaptiveDirect, Deferred };
    TerrainPass terrainPass(const glm::mat4& view, const glm::mat4& projection,
                            const OcclusionView* occlusion, bool cacheRequested) const;
    bool daylightTown_ = false;
    bool insideSunShell_ = false;
    static constexpr float maxTreeBend = .4f;
    GLint treeWindLocation_ = -1;
    GLuint treeProgram_ = 0;
    BasicShaderUniforms treeUniforms_;
    struct IndexedTreeShader {
        GLuint program = 0;
        BasicShaderUniforms uniforms;
        GLint records = -1, wind = -1;
    };
    IndexedTreeShader indexedTreeColor_, indexedTreeDepth_, indexedTreeClippedDepth_;
    IndexedTreeShader daylightTreeColor_;
    std::array<IndexedTreeShader, cosmeticDetailNames.size()> clearDayTreeColors_{};
    const IndexedTreeShader& cameraTreeColorShader() const {
        if (sceneStats_.clearDayTrees) return clearDayTreeColors_.at(static_cast<std::size_t>(cosmeticDetail_));
        return sceneStats_.daylightTrees ? daylightTreeColor_ : indexedTreeColor_;
    }
    const IndexedTreeShader& cameraTreeDepthShader() const {
        return forestViewRange_ ? indexedTreeClippedDepth_ : indexedTreeDepth_;
    }
    GLuint treeRecordBuffer_ = 0, treeRecordTexture_ = 0;
    bool indexedTrees_ = false;
    std::unique_ptr<GroundDetail> groundDetail_;
    bool groundDetailEnabled_ = true;
    bool groundTexturesEnabled() const { return groundDetailEnabled_ && cosmeticDetail_ != CosmeticDetail::Off; }
    bool groundFieldEnabled() const { return groundDetail_ && groundDetailEnabled_ && cosmeticDetail_ >= CosmeticDetail::Cached; }
    GLint activeGroundSurface_ = -1;
    std::optional<PlayerAttributes> playerAttributes_;
    EyesightRenderSettings actorEyesight_;
    struct ActorProgram {
        GLuint id = 0;
        BasicShaderUniforms uniforms;
        GLint eyesight = -1;
    };
    std::array<ActorProgram, 2> bakedActors_, mixedActors_; // Without and with player eyesight.
    ActorProgram woundedEyesight_;
    int width_ = 0, height_ = 0;
    GLuint overlayFramebuffer_ = 0, overlayColor_ = 0;
    int overlayWidth_ = 0, overlayHeight_ = 0;
    bool overlayActive_ = false; // Reset by render(); other callers can present the scene directly.
    std::unique_ptr<TunnelVisionRenderer> tunnelVision_;
    MuzzleFlashLight muzzleFlash_;
    const WaterWorld* particleWater_ = nullptr;
    WaterSplashes splashes_;
    double waterSeconds_ = 0;
    std::vector<BloodMistBurst> localBloodMist_;
    std::optional<double> bloodEffectSeconds_;
    std::array<MuzzleFlashLight, maxExplosionLights> explosionLights_{};
    std::size_t explosionLightCount_ = 0;
    Atmosphere atmosphere_;
    bool haze_ = true;
    bool groundFog_ = true;
    glm::vec3 backgroundSrgb_{0.10f, 0.14f, 0.20f};
    SunLighting lighting_;
    NightLighting nightLighting_;
    bool flashlightEnabled_ = true;
    std::array<FlashlightView, maxRemoteFlashlights> remoteFlashlights_{};
    std::size_t remoteFlashlightCount_ = 0;
    bool night_ = false;
    std::optional<DayNightLighting> dayNight_;
    std::unique_ptr<ShadowMap> shadowMap_;
    MaterialPrograms::Program sunDepth_;
    GLuint sunMaskVao_ = 0;
    GLint sunMaskLocation_ = -1, sunFootprintLocation_ = -1;
    GpuTimer* sunShadowTimer_ = nullptr;
    double sunShadowCpuMs_ = 0;
    std::unique_ptr<ShadowMap> flashlightShadowMap_;
    bool flashlightShadows_ = false;
    bool shadows_ = true;
    std::vector<std::size_t> shadowScene_;
    ModelGPU model_;
    ModelGPU vehicleModel_; // Procedural fallback retains independently posed wheels.
    std::unique_ptr<VehiclePatchRenderer> vehiclePatches_;
    static constexpr GLint vehicleFinishUnit = 12; // Vehicle damage lattice uses 11.
    GLuint vehicleNoise_ = 0;
    struct VehicleBodyInstance {
        glm::mat4 transform{1};
        glm::vec4 finish{0}; // Linear paint multiplier, 2 lamp, 16 damage and 6 weathering bits.
    };
    struct CloseVehicleWheels {
        RollingWheels rolling;
        ModelGPU geometry; // Uses LOD0 materials, textures and instance buffer.
        std::vector<VehicleBodyInstance> transforms;
        std::vector<glm::mat4> wheelPoses;
        bool used = false;
    };
    struct VehicleInteriorGPU {
        std::size_t cabinMesh, wheelMesh;
        PlayerSeatFit seat;
        std::vector<VehicleBodyInstance> cabins, wheels;
    };
    struct VehicleLodGPU {
        ModelGPU model;
        const VehicleAppearance* appearance = nullptr;
        glm::vec4 damageFit{0}; // Half width and length, tire top and LoD.
        GLuint finishMap = 0; // All LoDs borrow the same linear mask from vehicleTextures_.
        glm::vec4 finishUV{0};
        float paintLuminance = 0;
        bool masked = false;
        std::vector<DrawInstance> draws;
        std::unique_ptr<VehicleInteriorGPU> interior;
        std::unique_ptr<CloseVehicleWheels> wheels;
        float radius = 2.6f;
        GLuint instanceBuffer = 0;
        std::vector<VehicleBodyInstance> transforms;
        std::vector<std::size_t> articulated;
    };
    struct VehicleRenderInstance {
        std::vector<VehicleLodGPU>* lods = nullptr;
        std::uint64_t revision = 0;
        glm::vec3 center{0};
        glm::mat4 chassis{1};
        glm::vec4 finish{0};
        std::array<glm::mat4,4> wheels;
        VehicleDetail detail;
        VehiclePanelDraws panels;
        std::uint8_t weathering = 0;
        bool closeWheels = false, wheelsAtRest = true;
        bool engineSmoke = false;
        float radius = 2.6f;
    };
    std::filesystem::path vehicleAssetDirectory_;
    PlayerSeatFits vehicleSeatFits_;
    SharedTextures vehicleTextures_;
    std::map<std::string, std::vector<VehicleLodGPU>> vehicleAssets_;
    std::vector<VehicleRenderInstance> vehicleInstances_;
    std::vector<VisibilityBounds> vehicleBounds_;
    VisibilityIndex vehicleVisibility_;
    std::vector<std::size_t> vehicleRangeCandidates_, visibleVehicles_;
    VisibilityBounds vehicleRange_;
    std::uint64_t vehicleSourceIdentity_ = 0;
    bool vehicleRangeLimited_ = false, vehicleInstancing_ = true;
    bool vehicleLighting_ = true;
    int remoteHeadlightRange_ = remoteHeadlightRanges.back();
    bool vehicleThirdPerson_ = false, cameraInCabin_ = false;
    float vehicleProjectionScale_ = 1;
    GLuint vehicleInstanceBuffer_ = 0;
    std::vector<glm::mat4> vehicleChassisTransforms_, vehicleWheelTransforms_;
    glm::vec3 vehicleEye_{0};
    bool vehicleDistanceDetail_ = true;
    VehicleStats vehicleStats_;
    const VehicleLayer* vehicleSource_ = nullptr;
    std::optional<std::size_t> vehicleDriver_;
    std::vector<std::size_t> headlightVehicles_;
    ModelGPU floorplanModel_;
    std::vector<DrawInstance> floorplanDraws_;
    std::vector<std::size_t> floorplanDepthDraws_;
    bool floorplanDepthPrepass_ = true;
    struct InteriorSunTexture {
        explicit InteriorSunTexture(const HouseFloorplan& plan);
        ~InteriorSunTexture();
        InteriorSunTexture(const InteriorSunTexture&) = delete;
        InteriorSunTexture& operator=(const InteriorSunTexture&) = delete;
        GLuint texture = 0;
        glm::vec4 grid{};
    };
    static constexpr GLint interiorSunUnit = 19; // After the grass views.
    bool interiorSunMaskEnabled_ = true;
    std::map<std::string, InteriorSunTexture> interiorSunMasks_;
    const FloorplanLayer* floorplanSource_ = nullptr;
    std::uint64_t floorplanRevision_ = 0;
    ModelGPU boxModel_;
    std::array<ModelGPU,2> grenadeModels_;
    std::array<ModelGPU,3> woundContentsModels_; // Torso, brain, rope segment.
    std::array<GLuint,3> woundContentsBuffers_{};
    std::array<std::vector<DrawInstance>,2> grenadeDraws_;
    std::vector<GrenadePose> grenadePoses_;
    GLuint boxInstanceBuffer_ = 0;
    std::vector<glm::mat4> boxTransforms_, visibleBoxTransforms_;
    std::vector<std::size_t> visibleBoxes_;
    VisibilityIndex boxVisibility_;
    const BoxLayer* boxSource_ = nullptr;
    std::uint64_t boxRevision_ = 0;
    struct DoodadModelGPU {
        ModelGPU model;
        std::vector<DrawInstance> draws;
        GLuint instances = 0;
        std::vector<glm::mat4> visible;
    };
    std::array<DoodadModelGPU,3> doodadModels_;
    const DoodadLayer* doodadSource_ = nullptr;
    VisibilityIndex doodadVisibility_;
    std::vector<std::size_t> visibleDoodads_;
    std::uint64_t doodadRevision_ = 0;
    std::size_t doodadVisibleCount_ = 0;
    ModelGPU buildingModel_;
    std::unique_ptr<BuildingNormalTable> buildingNormals_;
    std::vector<BuildingDrawRange> fixedExteriorRanges_, wallRanges_, poleRanges_;
    std::vector<float> railingSpans_;
    float railingScale_ = 0;
    // Non-owning, scoped to the OpenGL 4.3 scenery comparison.
    friend class GpuBuildings;
    GpuBuildings* gpuBuildings_ = nullptr;
    std::vector<GLsizei> buildingCounts_;
    std::vector<const void*> buildingOffsets_;
    std::size_t pendingBuildingPage_ = 0, pendingBuildingMaterial_ = 0;
    std::vector<std::size_t> fixedExteriorBatchForDraw_;
    std::vector<bool> fixedExteriorBatchDrawn_;
    bool fixedExteriorBatching_ = true;
    BuildingVisibility buildingVisibility_;
    BuildingVisibilityState buildingCameraVisibility_;
    std::vector<std::size_t> wallBatchForDraw_;
    std::vector<BuildingBatchDetail> wallBatchDetails_;
    enum class WallBatchState { Unchecked, Individual, Ready, Drawn };
    std::vector<WallBatchState> wallBatchStates_;
    bool wallBatching_ = true, wallBatchSunShadow_ = false;
    glm::vec3 wallBatchEye_{0};
    glm::mat4 wallBatchProjection_{1};
    std::vector<DrawGPU> sceneDraws_;
    std::vector<std::size_t> visibleScene_, opaqueScene_, transparentScene_, nearOpaqueScene_;
    OpaqueSceneOrder opaqueOrder_;
    ModelVisibility sceneVisibility_;
    // Plane-order hints belong to each view; alternating camera/light volumes
    // and billboard/authored bounds must not overwrite one another's history.
    VisibilityPassState cameraVisibility_, sunShadowVisibility_, flashlightVisibility_;
    FrustumCache flashlightSceneFrustum_;
    SceneRenderStats sceneStats_;
    bool sceneCulling_ = true;
    CameraOcclusion* cameraOcclusion_ = nullptr;
    std::vector<TreeBatch> treeBatches_;
    friend class GpuTrees;
    GpuTrees* gpuTrees_ = nullptr;
    bool gpuTreesActive_ = false;
    std::vector<TreeDrawInfo> treeInstances_;
    std::vector<TreeGPUInstance> treeRecords_;
    std::vector<VisibilityBounds> treeAuthoredBounds_;
    TreeDepthOrder treeDepthOrder_;
    bool treeDepthOrdering_ = true;
    TreeCardShape treeCardShape_ = defaultTreeCardShape;
    bool shrubOutlines_ = false;
    TreeCardShape cardShape(const TreeBatch& batch) const {
        return batch.shrub ? (shrubOutlines_ ? TreeCardShape::Outline : TreeCardShape::Original) : treeCardShape_;
    }
    VegetationBlastMotion vegetationBlastMotion_;
    std::vector<VegetationBend> vegetationBends_;
    std::vector<std::size_t> visibleTrees_, shadowTrees_;
    ForestTreeVisibility treeVisibility_;
    ForestTreeVisibility treeAuthoredVisibility_;
    TreeFrustumCache treeFrustum_{treeVisibility_};
    TreeFrustumCache captureFrustum_{treeVisibility_};
    glm::vec3 treeViewEye_{0};
    glm::vec3 treeViewForward_{0,0,-1};
    bool treeBillboardsForFrame_ = true;
    bool treeCulling_ = true;
    bool treeShadows_ = true;
    bool treeCanopyShading_ = true;
    static constexpr GLint canopyUnit = 17; // Building normals use unit 16.
    GLuint canopyMap_ = 0;
    glm::vec4 canopyUV_{0};
    glm::vec2 canopyHeight_{0};
    float treeBillboardDistance_ = 100;
    TreeRenderStats treeStats_;
    std::unique_ptr<CropRenderer> crops_;
    ModelGPU cropModel_;
    CropRenderStats cropStats_;
    bool cropsEnabled_ = false;
    ModelGPU forestModel_;
    std::vector<ForestVolumeBatchGPU> forestBatches_;
    std::vector<ForestPatch> forestPatches_;
    OldForestVisibility oldForestVisibility_;
    float oldForestDistance_ = OldForestVisibility::distance;
    std::optional<HorizontalVisibilityRange> forestViewRange_;
    std::vector<std::size_t> visibleForests_;
    std::vector<bool> forestDetail_, forestVolumeVisible_;
    VisibilityIndex forestVisibility_;
    ForestRenderStats forestStats_;
    float forestDetailDistance_ = 350;
    std::vector<DogInstance> displayedDogs_;
    double displayedDogSeconds_ = 0;
    const DogLayer* dogSource_ = nullptr;
    std::vector<std::vector<ZombieGeometry>> dogBatches_;
    std::vector<std::unique_ptr<ZombiePaletteCache>> dogPalettes_;
    std::size_t dogVisibleCount_ = 0;
    float dogDrawDistance_ = 200;
    std::vector<ZombieBatch> zombieBatches_;
    SharedTextures zombieTextures_;
    std::unique_ptr<ZombieInstanceStream> zombieStream_;
    friend class ZombieGpuCrowd;
    ZombieGpuCrowd* zombieGpuCrowd_ = nullptr; // Scoped OpenGL 4.3 benchmark.
    // Shared groups across assets; bounds storage in batches stays fixed-size.
    ZombieVisibility zombieVisibility_;
    std::vector<std::size_t> zombieBatchLocals_;
    std::vector<std::size_t> zombieBatchAssets_;
    // Source-ID order matches visibility results. Refresh through the existing
    // render notifications; selection avoids gathering the larger gameplay state.
    std::vector<ZombieRenderState> zombieRenderStates_;
    std::unordered_map<std::size_t, DisplayedZombieAttack> displayedZombieAttacks_;
    std::unordered_map<std::size_t, ZombiePoseTransition> zombiePoseTransitions_;
    std::vector<ZombieVisibilityResult> visibleZombies_;
    std::vector<std::size_t> zombieShotCandidates_;
    ZombieVisibilityStats zombieVisibilityStats_;
    // Borrowed until the next update; the fixed population must outlive render().
    const ZombieLayer* zombieSource_ = nullptr;
    std::uint64_t zombieUpdateRevision_ = 0;
    ZombieUpdateStats zombieUpdateStats_;
    ZombiePaletteStats zombiePaletteStats_;
    std::vector<std::size_t> displayedZombieSources_;
    // Reused next-frame camera list; both lists stay in ascending source-ID order.
    std::vector<std::size_t> nextDisplayedZombieSources_;
    ZombieRenderStats zombieRenderStats_;
    bool zombieCulling_ = true;
    bool zombieDistanceDetail_ = true, zombieShadows_ = true;
    float zombieDrawDistance_ = 200;
    // Conservative infinity-norm distance from roots to geometry bounds,
    // updated with existing bound changes so root-based sight preserves the BVH.
    float zombieEyesightPadding_ = 0;
    std::size_t zombieCount_ = 0, zombieVisibleCount_ = 0, zombieDrawCalls_ = 0;
    Material fallback_;
    std::unique_ptr<SkyRenderer> sky_;
    std::filesystem::path streetlightPoles_;
    std::unique_ptr<StreetlightRenderer> streetlights_;
    StreetlightRenderer* streetlightFrame_ = nullptr;
    struct GroundEffects;
    std::unique_ptr<GroundEffects> groundEffects_;
    WeatherState weather_;
    std::optional<double> weatherSeconds_;
    std::unique_ptr<RainRenderer> rain_;
    bool flashlightDustEnabled_ = false;
    std::unique_ptr<FlashlightDust> flashlightDust_;
    std::unique_ptr<BloodMistRenderer> bloodMist_;
    std::unique_ptr<LiquidRenderer> liquids_;
    std::unique_ptr<PaintRenderer> paintRenderer_;
    const PaintLayer* paintLayer_=nullptr;
    const CollisionWorld* paintWorld_=nullptr;
    const std::vector<PaintStroke>* paintPreview_=nullptr;
    std::vector<TorchFlame> torchFlames_;
    double torchSeconds_ = 0;
    std::unique_ptr<BindingRenderer> bindings_;
    std::unique_ptr<GripRenderer> grips_;
    std::unique_ptr<FireRenderer> fire_;
    const FireEffects* fireSource_ = nullptr; // Borrowed through rendering.
    double fireSeconds_ = 0;
    struct DroppedModelGPU {
        ModelGPU model;
        std::vector<DrawInstance> draws;
        GLuint instances = 0;
        glm::vec3 center{0};
    };
    struct ItemBatches {
        struct Batch { const DroppedModelGPU* model; GLsizei count; };
        std::vector<Batch> draws;
        std::size_t firstOpaqueItem = 0;
        float projectedArea = 0;
    };
    ItemBatches prepareDroppedWeapons(const glm::mat4& projectionView, bool estimateArea = false);
    void drawDroppedWeapons(const ItemBatches& batches, bool depthOnly = false);
    std::array<DroppedModelGPU,weaponIds.size()+2> droppedModels_;
    std::map<std::string,DroppedModelGPU> groundItemModels_;
    const GroundItems* groundSource_ = nullptr;
};

} // namespace viewer
