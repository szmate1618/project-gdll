#include "opaque_scene_order.hpp"
#include "source_id_bits.hpp"

#include <algorithm>
#include <array>

namespace viewer {
namespace {
bool orderByBitset(std::vector<std::size_t>& sources, std::vector<std::size_t>& words) {
    // The visibility query emits unique IDs per list. Leave the input intact
    // for the radix fallback if a repeated submission ever needs preserving.
    for (const auto id : sources)
        if (!source_id_bits::mark(words, id)) return false;
    auto out = sources.begin();
    source_id_bits::forEach(words, [&](std::size_t id) { *out++ = id; });
    return true;
}
} // namespace

void OpaqueSceneOrder::sort(std::vector<std::size_t>& sources, std::size_t sourceCount) {
    if (sources.size() <= 256) {
        std::sort(sources.begin(), sources.end());
        return;
    }
    // Limit clearing and scanning to four words per result. Sparse views of
    // very large maps are cheaper to order by the bytes of the selected IDs.
    const auto words = source_id_bits::wordCount(sourceCount);
    if (words <= 4 * sources.size()) {
        scratch_.assign(words, 0);
        if (orderByBitset(sources, scratch_)) return;
    }

    scratch_.resize(sources.size());
    auto* input = &sources;
    auto* output = &scratch_;
    for (std::size_t remaining = sourceCount - 1, shift = 0; remaining; remaining >>= 8, shift += 8) {
        std::array<std::size_t, 256> offsets{};
        for (const auto id : *input) ++offsets[(id >> shift) & 0xffu];
        std::size_t prefix = 0;
        for (auto& offset : offsets) {
            const auto count = offset;
            offset = prefix;
            prefix += count;
        }
        // Forward scattering preserves the ordering of lower bytes.
        for (const auto id : *input) (*output)[offsets[(id >> shift) & 0xffu]++] = id;
        std::swap(input, output);
    }
    if (input != &sources) sources.swap(scratch_);
}
} // namespace viewer
