#include "gui/body_storage_layout.hpp"
#include "inventory/storage_config.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace viewer;
using Equipment = std::vector<StorageEquipment>;
using Positions = std::map<std::string, std::array<int, 2>>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Rect { int left, top, right, bottom; };
void checkSpace(std::vector<Rect>& others, Rect rect, int width, int height) {
    require(rect.left >= 0 && rect.top >= 0 && rect.right <= width && rect.bottom <= height,
            "Body storage extends outside its container");
    for (auto other : others)
        require(rect.left > other.right || rect.right < other.left ||
                rect.top > other.bottom || rect.bottom < other.top, "Body storage needs a gap between compartments");
    others.push_back(rect);
}

Positions checkLayout(const Equipment& gear, const BodyStorageLayout& layout) {
    Positions result;
    std::vector<Rect> cards;
    require(layout.cell >= 18, "Crowded gear must retain usable cells");
    for (const auto& card : layout.cards) {
        const auto& item = gear.at(card.equipment);
        checkSpace(cards, {card.left, card.top, card.left + card.width, card.top + card.height},
                   layout.width, layout.height);
        std::vector<Rect> pockets;
        for (const auto& pocket : card.pockets) {
            const auto& slot = item.slots.at(pocket.slot);
            const int w = slot.grid.width * layout.cell, h = slot.grid.height * layout.cell;
            checkSpace(pockets, {pocket.left, pocket.top, pocket.left + w, pocket.top + h}, card.width, card.height);
            require(pocket.top >= 26 && pocket.top + h <= card.height - 26,
                    "Grid overlaps its label or summary");
            const std::array center{card.left + pocket.left + w / 2, card.top + pocket.top + h / 2};
            require(result.emplace(item.id + "/" + slot.id, center).second, "Duplicate compartment");
        }
    }
    for (const auto& item : gear)
        for (const auto& slot : item.slots)
            require(result.count(item.id + "/" + slot.id), "A compartment disappeared from body storage");
    return result;
}

void starter() {
    auto gear = loadStorageLoadout(VIEWER_STORAGE_DIR).equipment;
    const auto layout = layoutBodyStorage(gear);
    require(layout.height == layout.viewportHeight && layout.cards.size() == 5,
            "All starter gear should fit at once with the vest grouped");
    const auto positions = checkLayout(gear, layout);
    const auto right = positions.at("right_shoulder_sling/carry");
    const auto left = positions.at("left_shoulder_sling/carry");
    const auto hip = positions.at("hip_holster/holster");
    const auto chest = positions.at("tactical_vest/upper_center");
    require(right[0] < chest[0] && chest[0] < left[0] && right[1] == left[1] && left[1] < chest[1],
            "Front view must put the wearer's right shoulder on screen left and flank the chest");
    require(hip[0] < chest[0] && hip[1] > positions.at("tactical_vest/lower_center")[1],
            "Pistol should be on the right hip below the vest");
    const auto waist = positions.at("utility_belt/outer_right");
    require(waist[1] > positions.at("tactical_vest/lower_center")[1], "Belt must sit below the vest");
    int lastX = waist[0];
    for (const auto* id : {"inner_right", "inner_left", "outer_left"}) {
        const auto pocket = positions.at(std::string("utility_belt/") + id);
        require(pocket[0] > lastX && pocket[1] == waist[1], "Belt slots must form one row in wearer order");
        lastX = pocket[0];
    }
    for (const auto& row : {"upper_", "lower_"}) {
        const auto prefix = std::string("tactical_vest/") + row;
        const auto r = positions.at(prefix + "right"), c = positions.at(prefix + "center"), l = positions.at(prefix + "left");
        require(r[0] < c[0] && c[0] < l[0] && r[1] == c[1] && c[1] == l[1], "Incorrect vest row");
    }
    std::reverse(gear.begin(), gear.end());
    for (auto& item : gear) std::reverse(item.slots.begin(), item.slots.end());
    require(positions == checkLayout(gear, layoutBodyStorage(gear)), "Catalog order changed the layout");
}

void futureGear() {
    auto gear = loadStorageLoadout(VIEWER_STORAGE_DIR).equipment;
    const auto belt = gear.back();
    gear.push_back({"jacket", "Jacket", {
        {"l", "L", 0, 0, {1, 2, .5}, StorageBodyAnchor{-.38, .36}},
        {"r", "R", 0, 0, {1, 2, .5}, StorageBodyAnchor{.38, .36}}}});
    auto positions = checkLayout(gear, layoutBodyStorage(gear));
    require(positions.at("hip_holster/holster")[1] > positions.at("jacket/r")[1],
            "Extra layers must not move the holster to the head to avoid scrolling");

    // Coincident anchors, equal local positions, maximum-size compartments,
    // a wrapping row and ankle pockets all share a single scrollable canvas.
    for (int i = 0; i < 16; ++i) {
        auto item = belt;
        item.id = "gear" + std::to_string(i);
        for (auto& slot : item.slots) {
            slot.x = 0;
            slot.grid.width = i + 1;
            slot.grid.height = i % 2 ? i + 1 : 1;
        }
        gear.push_back(item);
    }
    gear.push_back({"boots", "Boots", {
        {"left", "Left", 0, 0, {1, 1, 0}, StorageBodyAnchor{-.2, .93}},
        {"right", "Right", 0, 0, {1, 1, 0}, StorageBodyAnchor{.2, .93}}}});
    const auto crowded = layoutBodyStorage(gear);
    require(crowded.height > crowded.viewportHeight, "An overfull loadout must scroll");
    positions = checkLayout(gear, crowded);
    std::reverse(gear.begin(), gear.end());
    require(positions == checkLayout(gear, layoutBodyStorage(gear)), "Conflicting anchors need deterministic tie breaking");
    require(layoutBodyStorage({}).cards.empty(), "No equipment should produce no grids");
    const Equipment boots{{"boot", "Boot", {{"knife", "Knife", 0, 0, {1, 2, .5}, StorageBodyAnchor{-0.2, .94}}}}};
    const auto bootLayout = layoutBodyStorage(boots);
    require(checkLayout(boots, bootLayout).at("boot/knife")[1] > bootLayout.viewportHeight,
            "A boot pocket should extend the figure down to the ankle");
}
} // namespace

int main() {
    try {
        starter();
        futureGear();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
