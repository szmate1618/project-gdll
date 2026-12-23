#include "body_storage_layout.hpp"
#include "body_diagram.hpp"
#include "inventory/storage_config.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace viewer {
namespace {
constexpr int width = BodyStorageLayout::width, viewport = BodyStorageLayout::viewportHeight;
constexpr int inset = 8, header = 30, footer = 32, gutter = 8;
constexpr int columnGap = 12, rowGap = 10;
using Equipment = std::vector<StorageEquipment>;

// A jacket can put its pockets on opposite hips, while a vest can keep a
// whole bank of pouches together. Legacy panel coordinates stay independent.
std::vector<BodyStorageCard> groupPockets(const Equipment& equipment) {
    std::vector<BodyStorageCard> cards;
    for (std::size_t i = 0; i < equipment.size(); ++i) {
        const auto& slots = equipment[i].slots;
        std::map<std::pair<double, double>, std::size_t> anchors;
        for (std::size_t j = 0; j < slots.size(); ++j) {
            const auto& anchor = slots[j].bodyAnchor;
            if (!anchor) {
                cards.push_back({i, {{j}}});
                continue;
            }
            const auto [it, inserted] = anchors.emplace(std::pair{anchor->x, anchor->y}, cards.size());
            if (inserted) cards.push_back({i, {}});
            cards[it->second].pockets.push_back({j});
        }
    }
    for (auto& card : cards) {
        const auto& slots = equipment[card.equipment].slots;
        std::sort(card.pockets.begin(), card.pockets.end(), [&](const auto& a, const auto& b) {
            const auto& l = slots[a.slot];
            const auto& r = slots[b.slot];
            // Front view: the wearer's right is on screen left.
            if (l.y != r.y) return l.y < r.y;
            if (l.x != r.x) return l.x > r.x;
            return l.id < r.id;
        });
    }
    return cards;
}

void measure(BodyStorageCard& card, const StorageEquipment& gear, int cell) {
    // Pack each authored row in order, wrapping before crossing the panel.
    // Always reserve the caption and summary, even for empty compartments.
    card.width = 92;
    int top = header;
    auto first = card.pockets.begin();
    while (first != card.pockets.end()) {
        auto end = first;
        int w = 0, h = 0;
        for (; end != card.pockets.end(); ++end) {
            const auto& slot = gear.slots[end->slot];
            const int left = w ? w + columnGap : 0;
            if (slot.y != gear.slots[first->slot].y || left + slot.grid.width * cell > width - 2 * inset) break;
            end->left = left;
            end->top = top;
            w = left + slot.grid.width * cell;
            h = std::max(h, slot.grid.height * cell);
        }
        card.width = std::max(card.width, w + 2 * inset);
        for (auto it = first; it != end; ++it) it->left -= w / 2;
        top += h + rowGap;
        first = end;
    }
    for (auto& pocket : card.pockets) pocket.left += card.width / 2;
    card.height = top - rowGap + footer;
}

// A lower-body anchor may extend the figure below the initial viewport.
// Keep trying to fit the torso independently of that extra space.
bool positionAtAnchor(BodyStorageCard& card, const StorageSlot& slot) {
    constexpr double scale = BodyStorageLayout::figureScale;
    const auto& anchor = slot.bodyAnchor;
    const double x = anchor ? width / 2 - anchor->x * scale * bodyDiagram::halfWidth : (slot.x + 1) * width / 2;
    const double y = anchor ? anchor->y * scale * bodyDiagram::height : (slot.y + 1) * viewport / 2;
    card.left = std::clamp(int(std::round(x)) - card.width / 2, 0, width - card.width);
    card.top = std::max(0, int(std::round(y)) - card.height / 2);
    if (y > viewport) return false;
    card.top = std::min(card.top, std::max(0, viewport - card.height));
    return true;
}

// Between consecutive card edges the free horizontal intervals don't change.
// Try the requested Y and the nearest edges, projecting X into each free gap.
void place(BodyStorageCard& card, const std::vector<const BodyStorageCard*>& placed) {
    const int desiredX = card.left, desiredY = card.top;
    double best = std::numeric_limits<double>::infinity();
    const auto tryRow = [&](int top) {
        if (top < 0) return;
        const double dy = top - desiredY;
        if (dy * dy >= best) return;
        int left = 0;
        const auto gap = [&](int right) {
            if (right - left < card.width) return;
            const int x = std::clamp(desiredX, left, right - card.width);
            const double dx = x - desiredX;
            const double distance = dx * dx + dy * dy;
            if (distance < best) {
                best = distance;
                card.left = x;
                card.top = top;
            }
        };
        for (const auto* other : placed) {
            if (other->top + other->height + gutter <= top || top + card.height + gutter <= other->top) continue;
            gap(other->left - gutter);
            left = std::max(left, other->left + other->width + gutter);
        }
        gap(width);
    };
    tryRow(desiredY);
    for (const auto* other : placed) {
        tryRow(other->top - gutter - card.height);
        tryRow(other->top + other->height + gutter);
    }
}
} // namespace

BodyStorageLayout layoutBodyStorage(const Equipment& equipment) {
    BodyStorageLayout layout;
    layout.cards = groupPockets(equipment);
    // Keep cells usable. If even the compact layout doesn't fit, grow the
    // scrollable canvas downwards instead of hiding a grid or shrinking again.
    constexpr int minimumCell = 18;
    int largestCell = 28;
    for (const auto& gear : equipment)
        for (const auto& slot : gear.slots)
            largestCell = std::min(largestCell, (width - 2 * inset) / slot.grid.width);
    largestCell -= largestCell % 2;
    for (int cell = largestCell; cell >= minimumCell; cell -= 2) {
        layout.cell = cell;
        layout.height = viewport;
        for (auto& card : layout.cards) measure(card, equipment[card.equipment], cell);
        // Place the least flexible cards first. IDs make this independent of
        // loadout order, including gear sharing the exact same body position.
        if (cell == largestCell) std::sort(layout.cards.begin(), layout.cards.end(), [&](const auto& a, const auto& b) {
            const auto& l = equipment[a.equipment];
            const auto& r = equipment[b.equipment];
            if (a.width * a.height != b.width * b.height) return a.width * a.height > b.width * b.height;
            return std::tie(l.id, l.slots[a.pockets.front().slot].id) < std::tie(r.id, r.slots[b.pockets.front().slot].id);
        });
        std::vector<const BodyStorageCard*> placed;
        bool fits = true;
        for (auto& card : layout.cards) {
            const auto& gear = equipment[card.equipment];
            const bool torso = positionAtAnchor(card, gear.slots[card.pockets.front().slot]);
            place(card, placed);
            placed.insert(std::lower_bound(placed.begin(), placed.end(), card.left,
                [](const auto* other, int x) { return other->left < x; }), &card);
            layout.height = std::max(layout.height, card.top + card.height);
            if (torso && card.top + card.height > viewport) fits = false;
        }
        if (fits) break;
    }
    return layout;
}
} // namespace viewer
