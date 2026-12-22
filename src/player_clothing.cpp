#include "player_clothing.hpp"
#include "player_rig.hpp"
#include "../assets/player/wardrobe.hpp"
#include "../assets/player/work_gloves.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace viewer {
namespace {
using Vertex = PlayerSkinVertex;

glm::vec3 tint(const ClothingItem& item, int channel) {
    const auto& c = item.colors[channel];
    return glm::vec3(c[0], c[1], c[2]) / 255.f;
}

void selectItem(PlayerOutfit& outfit, std::string_view name) {
    for (const auto& hat : wardrobe::hats) {
        if (hat.name != name) continue;
        if (outfit.hat) throw std::invalid_argument("Choose one hat");
        outfit.hat = &hat;
        return;
    }
    for (const auto& style : gloves::styles) {
        if (style.name != name) continue;
        if (outfit.glove) throw std::invalid_argument("Choose one pair of gloves");
        outfit.glove = &style;
        return;
    }
    for (const auto& item : wardrobe::garments) {
        if (item.name != name) continue;
        auto& slot = outfit.layers[item.slot];
        if (slot) throw std::invalid_argument("Cannot combine " + std::string(slot->name) + " and " + std::string(name));
        slot = &item;
        return;
    }
    throw std::invalid_argument("Unknown garment '" + std::string(name) + "'");
}

// The endpoints may store the same bone in different slots. Merge by joint
// ID, so both faces at an edge use identical weights throughout a pose.
Vertex interpolate(const Vertex& a, const Vertex& b, float t) {
    Vertex result{glm::mix(a.position, b.position, t)};
    result.weights = {};
    int count = 0;
    const auto add = [&](const Vertex& v, float scale) {
        for (int i = 0; i < 4; ++i) {
            if (!v.weights[i]) continue;
            int k = 0;
            while (k < count && result.joints[k] != v.joints[i]) ++k;
            if (k == 4) throw std::runtime_error("Clothing cut exceeds four joint influences");
            if (k == count) result.joints[count++] = v.joints[i];
            result.weights[k] += scale * v.weights[i];
        }
    };
    add(a, 1 - t);
    add(b, t);
    return result;
}
} // namespace

PlayerOutfit fitOutfit(const CharacterOutfit& items) {
    PlayerOutfit outfit;
    for (const auto& item : items.slots) {
        if (!item.style) continue;
        selectItem(outfit, item.style->pattern);
        if (!item.style->pads.empty()) selectItem(outfit, item.style->pads);
    }
    outfit.dyes = items;
    return outfit;
}

glm::vec3 PlayerOutfit::gloveColor(unsigned material) const {
    const auto& item = dyes[ClothingSlot::Hands];
    if (!item.style) return glove->colors[material];
    if (material == gloves::binding) return tint(item, item.style->channels() - 1);
    return tint(item, material == gloves::leather || material == gloves::rubber ? 1 : 0);
}

glm::vec3 PlayerOutfit::sleeveColor() const {
    const auto& item = dyes[ClothingSlot::Upper];
    if (!item.style) return layers[Garment::shirt]->color;
    return tint(item, item.style->sleeveDye);
}

glm::vec3 PlayerOutfit::padColor(const Garment& pad) const {
    const auto& item = dyes[pad.slot == Garment::elbows ? ClothingSlot::Upper : ClothingSlot::Lower];
    return item.style ? tint(item, 2) : pad.color;
}

PlayerOutfit parsePlayerOutfit(std::string_view items) {
    PlayerOutfit outfit;
    for (;;) {
        const auto end = items.find(',');
        selectItem(outfit, items.substr(0, end));
        if (end == items.npos) return outfit;
        items.remove_prefix(end + 1);
    }
}

const PlayerOutfit& playerOutfit() {
    static const auto selected = [] {
        const char* names = std::getenv("GD_PLAYER_OUTFIT");
        if (names && *names) {
            try {
                auto outfit = parsePlayerOutfit(names);
                std::clog << "Player outfit: " << names << '\n';
                return outfit;
            } catch (const std::invalid_argument& e) {
                std::cerr << e.what() << ". Using work gloves.\n";
            }
        }
        return parsePlayerOutfit("work");
    }();
    return selected;
}

namespace {
void fitBody(std::vector<Vertex>& skin, const PlayerOutfit& outfit) {
    const auto cover = [&](Vertex& v, unsigned mask) {
        for (const auto* layer : outfit.layers) {
            if (!layer || !(layer->bit & mask)) continue;
            if (layer->slot == Garment::elbows || layer->slot == Garment::knees) {
                v.garment = glm::vec4(outfit.padColor(*layer), 1);
                return;
            }
            v.garment = glm::vec4(layer->color, 1);
            constexpr ClothingSlot slots[]{ClothingSlot::Face, ClothingSlot::Upper, ClothingSlot::Lower, ClothingSlot::Feet};
            const auto& item = outfit.dyes[slots[layer->slot - Garment::head]];
            if (item.style) {
                v.fabric = layer->slot;
                const bool sleeve = layer->slot == Garment::shirt && std::abs(v.position.x) > .18f;
                v.garment = glm::vec4(sleeve ? outfit.sleeveColor() : tint(item, 0), 1);
            }
            return;
        }
    };
    std::vector<Vertex> points(std::size(wardrobe::points));
    for (const auto& v : skin) points[v.controlPoint] = v;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& fit = wardrobe::points[i];
        float offset = 0;
        for (const auto* layer : outfit.layers)
            if (layer && (layer->bit & fit.coverage)) offset = std::max(offset, layer->clearance);
        points[i].position += glm::vec3(fit.x, fit.y, fit.z) * (offset / 127.f);
    }
    points.reserve(points.size() + std::size(wardrobe::cuts));
    for (const auto& cut : wardrobe::cuts)
        points.push_back(interpolate(points[cut.a], points[cut.b], cut.t));

    for (std::size_t i = 0; i < skin.size(); ++i) {
        skin[i] = points[skin[i].controlPoint];
        cover(skin[i], wardrobe::coverage[i / 3]);
    }
    // Subdivide both sides of every cut, even where an outer layer hides
    // the seam. A T-junction would open when the adjacent bones rotate.
    int previous = -1;
    for (const auto& panel : wardrobe::panels) {
        auto index = panel.face == previous ? skin.size() : 3 * panel.face;
        if (index == skin.size()) skin.resize(index + 3);
        for (auto id : {panel.a, panel.b, panel.c}) {
            skin[index] = points[id];
            cover(skin[index++], panel.coverage);
        }
        previous = panel.face;
    }
}

void appendHat(std::vector<Vertex>& skin, const wardrobe::Hat& hat, const ClothingItem& item) {
    // Hats move as one piece with the skull. Append after panel cuts to
    // preserve source corners used by the glove and sleeve patterns.
    skin.reserve(skin.size() + 3 * hat.count);
    for (unsigned i = 0; i < hat.count; ++i) {
        const auto& face = hat.faces[i];
        for (auto index : {face.a, face.b, face.c}) {
            const auto& p = hat.points[index];
            Vertex v{glm::vec3(p.x, p.y, p.z) * .001f, {playerRig::head, 0, 0, 0}};
            v.garment = glm::vec4(item.style ? tint(item, face.accent && item.style->channels() > 1) : hat.colors[face.accent], 1);
            skin.push_back(v);
        }
    }
}
} // namespace

bool fitPlayerClothing(std::vector<Vertex>& skin, const PlayerOutfit& outfit) {
    if (skin.size() != 3 * std::size(wardrobe::coverage)) return false;
    unsigned order = 2166136261u;
    for (const auto& v : skin) {
        if (v.controlPoint >= std::size(wardrobe::points)) return false;
        order = (order ^ v.controlPoint) * 16777619u;
    }
    if (order != wardrobe::order) return false;
    if (std::any_of(outfit.layers.begin(), outfit.layers.end(), [](auto* layer) { return layer; }))
        fitBody(skin, outfit);
    if (outfit.hat) appendHat(skin, *outfit.hat, outfit.dyes[ClothingSlot::Head]);
    return true;
}
} // namespace viewer
