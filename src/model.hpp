#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace viewer {
struct AuthoredFloorplan;
struct BuildingGeometry;

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f};
    glm::vec2 uv{0.0f};
    glm::vec4 color{1.0f};
};

// RGBA8 pixels in the glTF image's native orientation (no vertical flip).
struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

struct Texture {
    int image = -1;
    int minFilter = 9987;
    int magFilter = 9729;
    int wrapS = 10497;
    int wrapT = 10497;
};

// Runtime only. Detailed generated walls sample a shared pattern texture
// instead of a glTF base color. Values are shared with basic.frag.
enum class WallFinish : std::uint8_t { None, Plaster, Panels, Cladding, Blocks };

struct Material {
    glm::vec4 baseColor{1.0f};
    int baseColorTexture = -1;
    bool doubleSided = false;
    std::string alphaMode = "OPAQUE";
    float alphaCutoff = 0.5f;
    bool unlit = false;
    // Runtime tuning for generated thin fence masks. Zero uses the glTF cutoff
    // at every texture footprint; a positive value requests a distant floor.
    // Upload raises that floor if needed to stay above the image's mean opacity.
    float minifiedAlphaCutoff = 0.0f;
    WallFinish wallFinish = WallFinish::None;
    // Runtime only. Split generated shell normals at hard edges during GPU upload.
    bool flatWallNormals = false;
};

struct Primitive {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    int material = -1;
    // Replaces building detail arrays after the final OpenGL upload.
    // Runtime readers of those meshes use BuildingMeshView.
    std::shared_ptr<const BuildingGeometry> buildingGeometry{};
};

struct DrawInstance {
    std::size_t primitive = 0;
    glm::mat4 transform{1.0f};
    // Preserve scene semantics for collision classification and diagnostics.
    std::string name;
    // Building detail range in world meters at the normal 60° FOV. Zero keeps
    // legacy draws always eligible. Walking uses the original low-detail shell.
    float detailDistance = 0.0f;
    bool lowDetail = false;
    std::string detailGroup{}; // All wall/panel alternatives switch together.
    // Runtime-only conservative horizontal padding for a movable panel's sweep.
    float horizontalMotionRadius = 0.0f;
    bool fence = false; // Generated fence panels/posts, independent of material.
    bool terrainOverlay = false; // Exactly fitted road/path/railway; terrain supplies collision.
    std::optional<float> buildingFloor{}; // Transformed main-floor datum for basement shells, metres Y up.
};

struct Model {
    struct BuildingUse {
        std::string type, levels; // Original OSM building / building:levels values; empty means absent.
        std::map<std::string,std::string> activityTags{}; // Direct source-object tags; never inferred POI containment.
    };
    std::map<std::string, BuildingUse> buildingUses; // Stable building identity, independent of layout geometry.
    std::map<std::string, std::shared_ptr<const AuthoredFloorplan>> authoredFloorplans;
    std::vector<ImageData> images;
    std::vector<Texture> textures;
    std::vector<Material> materials;
    std::vector<Primitive> primitives;
    std::vector<DrawInstance> draws;
    glm::vec3 boundsMin{0.0f};
    glm::vec3 boundsMax{0.0f};
    std::vector<std::string> warnings;
    // Generator georeference: projected east/north meters before the Y-up export.
    struct GeographicFrame {
        std::string crs;
        glm::dvec2 origin;
    };
    std::optional<GeographicFrame> geographicFrame;
    // Water keeps the original vertices first. These are layout hints only.
    // A consumer must check which original triangles actually survived.
    struct TerrainPatch {
        std::size_t primitive, originalVertices, gridStride;
    };
    std::optional<TerrainPatch> terrainPatch;
};

// Throws std::runtime_error including the input path on invalid/unsupported data.
Model loadModel(const std::filesystem::path& path);

// Remove active fence instances before constructing collision, doors or the
// renderer. Primitive indices and shared asset buffers remain valid.
std::size_t removeFenceDraws(Model& model);

}  // namespace viewer
