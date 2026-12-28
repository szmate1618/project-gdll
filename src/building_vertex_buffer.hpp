#pragma once

#include "model.hpp"
#include "opengl.hpp"

namespace viewer {

// Zero UVs and byte-exact colors only. Normal indices are optional per page.
struct SolidBuildingVertex {
    glm::vec3 position, normal;
    glm::u8vec4 color;
};
static_assert(sizeof(SolidBuildingVertex) == 28);

// One table per scene. Build it while uploading the individual and merged
// buildings, then discard the CPU dictionary before the first frame.
class BuildingNormalTable {
public:
    static constexpr GLint unit = 16; // Separate from the fragment samplers.
    // Zero when the context lacks three-component buffer textures.
    static std::size_t supportedEntries();
    explicit BuildingNormalTable(std::size_t maxEntries = 1u << 24);
    ~BuildingNormalTable();
    BuildingNormalTable(const BuildingNormalTable&) = delete;
    BuildingNormalTable& operator=(const BuildingNormalTable&) = delete;

    // The caller binds a fresh, non-instanced VAO and its array buffer.
    void upload(std::vector<SolidBuildingVertex>& vertices);
    void finish();
    void bind() const;
    GLuint buffer() const { return buffer_; }

private:
    struct Builder;
    std::unique_ptr<Builder> builder_;
    GLuint buffer_ = 0, texture_ = 0;
};

} // namespace viewer
