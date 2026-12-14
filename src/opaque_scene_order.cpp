#include "opaque_scene_order.hpp"

#include <algorithm>
#include <array>
#include <limits>

#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace viewer {
namespace {
constexpr std::size_t wordBits = std::numeric_limits<std::size_t>::digits;

unsigned lowestBit(std::size_t word) {
#ifdef _MSC_VER
    unsigned long bit;
#ifdef _WIN64
    _BitScanForward64(&bit, word);
#else
    _BitScanForward(&bit, word);
#endif
    return bit;
#elif defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(word);
#else
    unsigned bit = 0;
    while (!(word & 1)) { word >>= 1; ++bit; }
    return bit;
#endif
}

bool orderByBitset(std::vector<std::size_t>& sources, std::vector<std::size_t>& words) {
    // The visibility query emits unique IDs per list. Leave the input intact
    // for the radix fallback if a repeated submission ever needs preserving.
    for (const auto id : sources) {
        auto& word = words[id / wordBits];
        const auto bit = std::size_t{1} << (id % wordBits);
        if (word & bit) return false;
        word |= bit;
    }
    auto out = sources.begin();
    for (std::size_t i = 0; i < words.size(); ++i)
        for (auto word = words[i]; word; word &= word - 1)
            *out++ = i * wordBits + lowestBit(word);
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
    const auto words = 1 + (sourceCount - 1) / wordBits;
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
