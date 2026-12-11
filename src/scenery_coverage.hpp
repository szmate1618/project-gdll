#pragma once

#include <array>
#include <cstdint>

namespace viewer {

// Each set bit is a completely covered tile of the capture rectangle.
// Start a capture with clear(), add nonempty clipped spans [left, right),
// then call finish() before querying half-open rectangles with contains().
class SceneryCoverage {
public:
    static constexpr int columns = 240, rows = 135;

    void clear() { tiles_ = {}; }

    void cover(int y, int left, int right) {
        const int first = left / 64, last = (right - 1) / 64;
        const auto start = from(left), end = through(right - 1);
        auto& row = tiles_[y];
        if (first == last) {
            row[first] |= start & end;
        } else {
            row[first] |= start;
            for (int i = first + 1; i < last; ++i) row[i] = ~Word{0};
            row[last] |= end;
        }
    }

    unsigned finish() {
        // A byte supplies eight horizontal prefix counts at once. Adding the
        // previous row converts them to a summed-area table of open tiles.
        for (int y = 0; y < rows; ++y) {
            unsigned before = 0;
            for (int x = 0; x < columns; x += 8) {
                const auto bits = static_cast<std::uint8_t>(tiles_[y][x / 64] >> (x % 64));
                const auto& prefix = openPrefix_[bits];
                for (int i = 0; i < 8; ++i)
                    open_[y+1][x+i+1] = open_[y][x+i+1] + before + prefix[i];
                before += prefix.back();
            }
        }
        return columns * rows - open_[rows][columns];
    }

    bool contains(int left, int bottom, int right, int top) const {
        return open_[top][right] - open_[top][left] == open_[bottom][right] - open_[bottom][left];
    }

private:
    using Word = std::uint64_t;
    static constexpr int words = (columns + 63) / 64;
    static_assert(columns % 8 == 0 && rows * columns < 65536);
    static constexpr auto openPrefix_ = [] {
        std::array<std::array<std::uint16_t, 8>, 256> table{};
        for (unsigned bits = 0; bits < table.size(); ++bits) {
            unsigned open = 0;
            for (int i = 0; i < 8; ++i) {
                open += (bits & (1u << i)) == 0;
                table[bits][i] = open;
            }
        }
        return table;
    }();
    static Word from(int x) { return ~Word{0} << (x % 64); }
    static Word through(int x) { return ~Word{0} >> (63 - x % 64); }
    std::array<std::array<Word, words>, rows> tiles_;
    std::array<std::array<std::uint16_t, columns + 1>, rows + 1> open_{};
};
} // namespace viewer
