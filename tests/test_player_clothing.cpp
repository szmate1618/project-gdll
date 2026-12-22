#include "player_fists.hpp"
#include "player_model.hpp"
#include "../assets/player/wardrobe.hpp"
#include "../assets/player/work_gloves.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace viewer;
using Mesh = PlayerFistMesh::Mesh;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Rotate the joints independently. Different skin weights at the same bind
// position would otherwise hide cracks along hems and cuffs.
void checkSeams(const PlayerFistMesh& parts) {
    PlayerPalette pose;
    for (auto& m : pose) m = glm::mat4(1);
    pose[playerRig::head] = glm::rotate(glm::mat4(1), .6f, {0,1,0});
    for (int i = 0; i < 2; ++i) {
        const playerRig::Side s(i);
        const auto bend = [](glm::vec3 origin, float angle) {
            return glm::translate(glm::rotate(glm::translate(glm::mat4(1), origin), angle, {1,0,0}), -origin);
        };
        pose[s.shin] = bend(s.knee, 1.1f);
        pose[s.foot] = pose[s.shin] * bend(s.ankle, -.3f);
        pose[s.forearm] = bend(s.elbow, -1.3f);
        pose[s.hand] = pose[s.forearm] * bend(s.wrist, .51f);
    }
    using Point = std::array<float, 3>;
    const auto position = [&](const PlayerSkinVertex& v) -> Point {
        glm::vec4 p{};
        for (int j = 0; j < 4; ++j)
            p += v.weights[j] * (pose.at(int(v.joints[j])) * glm::vec4(v.position, 1));
        require(std::isfinite(glm::length(p)) && std::abs(p.w - 1) < 1e-5f, "Invalid clothing skin weights");
        return {p.x, p.y, p.z};
    };
    for (const auto& hands : {&parts.open, &parts.closed}) {
        std::map<std::pair<Point, Point>, int> edges;
        for (const auto* mesh : {&parts.torso, &parts.arms[0], &parts.arms[1], &(*hands)[0], &(*hands)[1]}) {
            for (std::size_t i = 0; i < mesh->size(); i += 3) {
                for (int k = 0; k < 3; ++k) {
                    const auto& v = mesh->at(i + k);
                    require(v.garment == mesh->at(i).garment, "Blended clothing seam");
                    auto a = position(v), b = position(mesh->at(i + (k + 1) % 3));
                    require(a != b, "Collapsed clothing edge");
                    if (a > b) std::swap(a, b);
                    ++edges[{a,b}];
                }
            }
        }
        for (const auto& edge : edges) require(edge.second == 2, "Open or overlapping seam after bending");
    }
}

void checkEditorOutfits(const Mesh& skin) {
    // Every fitted garment, including the pads, should be reachable in the six tabs.
    const auto listed = [](std::string_view name) {
        require(std::any_of(std::begin(clothingStyles), std::end(clothingStyles), [&](const auto& style) {
            return style.pattern == name || style.pads == name;
        }), "A fitted garment is missing from the editor");
    };
    for (const auto& pattern : wardrobe::garments) listed(pattern.name);
    for (const auto& hat : wardrobe::hats) listed(hat.name);
    for (const auto& glove : gloves::styles) listed(glove.name);
    for (const auto& style : clothingStyles) {
        require(clothingStyle(style.id) == &style, "Clothing IDs must be unique");
        require(style.sleeveDye >= 0 && style.sleeveDye < style.channels(), "Invalid sleeve dye");
        require(style.pads.empty() || style.channels() == 3, "Pads require a third dye");
    }
    CharacterOutfit character;
    auto& upper = character[ClothingSlot::Upper];
    auto& lower = character[ClothingSlot::Lower];
    upper = ClothingItem(*clothingStyle("elbowpads"));
    lower = ClothingItem(*clothingStyle("kneepads"));
    upper.colors[2] = dye(0xff0000);
    lower.colors[2] = dye(0x0000ff);
    const auto outfit = fitOutfit(character);
    require(outfit.longSleeve() && outfit.layers[Garment::bottoms], "Pads must include their base clothing");
    const PlayerFistMesh parts(skin, outfit);
    const auto hasPad = [](const Mesh& mesh, glm::vec4 color) {
        return std::any_of(mesh.begin(), mesh.end(), [&](const auto& v) {
            return v.fabric == 0 && v.garment == color;
        });
    };
    for (const auto& arm : parts.arms)
        require(hasPad(arm, {1,0,0,1}), "Elbow pads must use the upper body's third dye");
    require(hasPad(parts.torso, {0,0,1,1}), "Knee pads must use the lower body's third dye");
    upper = ClothingItem(*clothingStyle("tactical_vest"));
    const auto vest = fitOutfit(character);
    require(!vest.layers[Garment::elbows] && vest.layers[Garment::knees], "Changing shirts should only remove the elbow pads");
}

void checkHats(const Mesh& skin) {
    const PlayerFistMesh bare(skin, PlayerOutfit{});
    for (const auto name : {"baseballcap", "reversedcap", "watchcap", "tophat", "beanie", "beret", "fedora"}) {
        const auto outfit = parsePlayerOutfit(name);
        const PlayerFistMesh parts(skin, outfit);
        require(outfit.hat && parts.torso.size() > bare.torso.size(), "Missing hat");
        for (auto i = bare.torso.size(); i < parts.torso.size(); ++i) {
            const auto& v = parts.torso[i];
            require(v.garment.a == 1 && v.joints.x == playerRig::head && v.weights.x == 1,
                    "Hat must follow the head and keep its own color");
        }
        checkSeams(parts);
    }
}

void checkOutfit(const Mesh& skin, std::string_view names) {
    const auto outfit = parsePlayerOutfit(names);
    const PlayerFistMesh parts(skin, outfit);
    checkSeams(parts);
    for (const auto* item : outfit.layers) {
        if (!item) continue;
        const auto painted = [&](const auto& v) { return v.garment == glm::vec4(item->color, 1); };
        if (item->slot == Garment::elbows || item->slot == Garment::shirt) {
            for (const auto& arm : parts.arms)
                require(std::any_of(arm.begin(), arm.end(), painted), "Missing sleeve or elbow pad");
        } else {
            require(std::any_of(parts.torso.begin(), parts.torso.end(), painted), "Missing body garment");
        }
    }
    const auto covered = [](const auto& v) { return v.garment.a == 1; };
    for (const auto& arm : parts.arms)
        require(std::all_of(arm.begin(), arm.end(), covered) == bool(outfit.longSleeve()), "Wrong sleeve length");
    for (const auto* hands : {&parts.open, &parts.closed}) {
        for (const auto& hand : *hands) {
            require(std::any_of(hand.begin(), hand.end(), covered) == bool(outfit.glove), "Wrong glove coverage");
            const bool full = outfit.glove && !outfit.glove->fingerless;
            require(std::all_of(hand.begin(), hand.end(), covered) == full, "Wrong fingertip coverage");
        }
    }
}
} // namespace

int main() try {
    const auto skin = viewer::playerModel({}, {});
    checkEditorOutfits(skin);
    checkHats(skin);
    for (const auto names : {"leather,tshirt,jeans", "tactical,longsleeve,trousers,elbowpads,kneepads",
                             "gardening,tshirt,shorts,socks", "rubber,underwear", "winter,balaclava,watchcap,longsleeve,jeans,socks",
                             "fingerless,tshirt,shorts,kneepads,elbowpads", "longsleeve,socks", "underwear"})
        checkOutfit(skin, names);
    for (const auto bad : {"tshirt,longsleeve", "shorts,jeans", "rubber,leather", "beret,beanie", "socks,", "unknown"}) {
        try {
            viewer::parsePlayerOutfit(bad);
            throw std::runtime_error("Accepted invalid outfit");
        } catch (const std::invalid_argument&) {}
    }
    std::cout << "Player clothing checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
