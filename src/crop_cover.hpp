#pragma once

#include <glm/glm.hpp>
#include <memory>

namespace viewer {
struct CropLayout;
// The vegetation layer supplies a sight-only index. Collision queries do
// not need to know about field layouts, terrain sampling or plant textures.
class CropCover {
public:
    virtual ~CropCover() = default;
    virtual bool blocksSight(glm::vec3 origin, glm::vec3 target) const = 0;
};
std::unique_ptr<CropCover> makeCropCover(CropLayout layout);
} // namespace viewer
