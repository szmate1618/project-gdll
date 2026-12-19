#pragma once

#include <cstddef>
#include <limits>
#include <vector>

#ifdef _MSC_VER
#include <intrin.h>
#endif

// Reusable scratch for emitting stable source IDs in ascending order.
namespace viewer::source_id_bits {
constexpr std::size_t wordBits = std::numeric_limits<std::size_t>::digits;
constexpr std::size_t wordCount(std::size_t count) {
    return count / wordBits + (count % wordBits != 0);
}

// Caller supplies wordCount(population) zeroed words. Return true on first insertion.
inline bool mark(std::vector<std::size_t>& words, std::size_t id) {
    auto& word = words[id / wordBits];
    const auto bit = std::size_t{1} << (id % wordBits);
    const bool fresh = !(word & bit);
    word |= bit;
    return fresh;
}

inline unsigned lowestBit(std::size_t word) {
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

template<class Emit>
void forEach(const std::vector<std::size_t>& words, Emit emit) {
    for (std::size_t i = 0; i < words.size(); ++i)
        for (auto word = words[i]; word; word &= word - 1)
            emit(i * wordBits + lowestBit(word));
}
} // namespace viewer::source_id_bits
