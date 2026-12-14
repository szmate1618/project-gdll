#pragma once

#include <cstddef>
#include <vector>

namespace viewer {

// Restore source order after spatial selection so coplanar opaque surfaces
// keep the same depth winner. Each ID indexes the original scene draw list.
class OpaqueSceneOrder {
public:
    void sort(std::vector<std::size_t>& sources, std::size_t sourceCount);
private:
    // Shared between the bitset and radix paths, and between near/far lists.
    std::vector<std::size_t> scratch_;
};

} // namespace viewer
