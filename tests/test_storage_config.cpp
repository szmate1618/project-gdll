#include "inventory/storage_config.hpp"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    std::filesystem::path directory = std::filesystem::current_path() /
        ("storage-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() {
        std::filesystem::create_directory(directory);
        for (const auto* name : {"equipment.toml", "backpacks.toml", "loadout.toml"})
            std::filesystem::copy_file(std::filesystem::path(VIEWER_STORAGE_DIR) / name, directory / name);
    }
    ~Fixture() { std::filesystem::remove_all(directory); }
    void write(const char* name, const std::string& text) { std::ofstream(directory / name) << text; }
    void replace(const char* name, const std::string& from, const std::string& to) {
        std::ifstream file(directory / name);
        std::string text{std::istreambuf_iterator<char>(file), {}};
        const auto position = text.find(from);
        require(position != std::string::npos, "Fixture text missing");
        text.replace(position, from.size(), to);
        write(name, text);
    }
    void rejects(const char* file, const char* reason) {
        try { viewer::loadStorageLoadout(directory); }
        catch (const std::exception& error) {
            const std::string message = error.what();
            require(message.find(file) != std::string::npos, "Error omitted source file");
            require(message.find(reason) != std::string::npos, "Error omitted invalid field/reason");
            return;
        }
        throw std::runtime_error("Invalid storage configuration was accepted");
    }
};
void selectedStorage() {
    const auto loadout = viewer::loadStorageLoadout(VIEWER_STORAGE_DIR);
    require(loadout.equipment.size() == 5 && loadout.equipment[0].id == "hip_holster" &&
        loadout.equipment[1].id == "tactical_vest" &&
        loadout.equipment[2].id == "left_shoulder_sling" && loadout.equipment[3].id == "right_shoulder_sling" &&
        loadout.equipment[4].id == "utility_belt",
        "Selection must resolve only equipped equipment, in order");
    for (std::size_t index = 2; index < 4; ++index) {
        const auto& sling = loadout.equipment[index].slots.at(0);
        require(sling.grid.width == 2 && sling.grid.height == 5 && sling.id == "carry",
            "Shoulder slings must be vertical 2x5 compartments");
        require(sling.grid.allowedTags == std::vector<std::string>{"long_gun"}, "Each sling must only accept long guns");
        require(sling.bodyAnchor && sling.bodyAnchor->y < .25 &&
                (index == 2 ? sling.bodyAnchor->x < 0 : sling.bodyAnchor->x > 0),
            "Shoulder slings must be anchored on opposite shoulders");
    }
    const auto& vest = loadout.equipment[1];
    require(vest.slots.size() == 6, "Vest must have six pouches");
    for (std::size_t index = 0; index < vest.slots.size(); ++index) {
        const auto& slot = vest.slots[index];
        require(slot.grid.width == 1 && slot.grid.height == 2 && slot.grid.accessTime == .65,
            "Vest pouches must be 1x2 with fixed access");
        require(slot.x == static_cast<double>(index % 3) - 1 &&
            slot.y == vest.slots[(index / 3) * 3].y && vest.slots[0].y < vest.slots[3].y,
            "Vest pouches must form two rows of three");
        require(slot.bodyAnchor && slot.bodyAnchor->x == 0 && slot.bodyAnchor->y == .28,
            "Each vest pouch must inherit the vest's chest position");
    }
    const auto& belt = loadout.equipment[4];
    require(belt.slots.size() == 4, "Utility belt must have four slots");
    for (const auto& slot : belt.slots) {
        require(slot.grid.width == 1 && slot.grid.height == 1 && slot.grid.accessTime == .6 &&
            slot.grid.allowedTags.empty(), "Belt slots must accept any single-cell item with 0.60s access");
        require(slot.bodyAnchor && slot.bodyAnchor->x == 0 && slot.bodyAnchor->y == .4,
            "Each belt slot must inherit the waist position");
    }
    const auto& holster = loadout.equipment[0].slots.at(0);
    require(holster.grid.width == 2 && holster.grid.height == 1 && holster.grid.accessTime == .35,
        "Holster dimensions and timing were lost");
    require(holster.bodyAnchor && holster.bodyAnchor->x > 0 && holster.bodyAnchor->y > .4,
        "The holster belongs on the wearer's right hip");
    require(holster.grid.allowedTags == std::vector<std::string>{"handgun"}, "Holster must only accept handguns");
    require(loadout.equipment[1].slots.at(0).grid.allowedTags.empty(), "Omitted restrictions must allow any tag");
    require(loadout.backpack && loadout.backpack->id == "tactical_backpack" &&
        loadout.backpack->grid.width == 8 && loadout.backpack->grid.height == 10 &&
        loadout.backpack->slots.size() == 5, "Starter tactical pack must have an 8x10 grid, four pockets and a scabbard");
    const auto& scabbard = loadout.backpack->slots.at(4);
    require(scabbard.id == "scabbard" && scabbard.grid.width == 5 && scabbard.grid.height == 1 &&
        scabbard.grid.allowedTags == std::vector<std::string>{"sword"}, "The tactical scabbard must only accept swords");
    require(loadout.backpack->grid.accessTime == 3.08,
        "Backpack base access time was lost");
    require(loadout.backpack->grid.backpackAccess && loadout.backpack->grid.backpackAccess->obstructionTimePerCell == .12 &&
        loadout.backpack->grid.backpackAccess->supportTimePerCell == .12, "Backpack occupancy adjustment coefficients were lost");
    require(!holster.grid.backpackAccess && !loadout.backpack->slots[0].grid.backpackAccess,
        "Only main backpack compartments may apply occupancy adjustments");
    Fixture fixture;
    fixture.write("loadout.toml", "schema_version=1\nbackpack='hiking_backpack'\nequipment=['jacket']\n");
    const auto alternative = viewer::loadStorageLoadout(fixture.directory);
    require(alternative.backpack->grid.accessTime == 4.45, "Hiking backpack must use its former bottom-row base access time");
    require(alternative.backpack->grid.width == 10 && alternative.backpack->grid.height == 14 &&
        alternative.backpack->slots.size() == 3 && alternative.equipment[0].slots.size() == 2,
        "Alternate catalog selection must change storage capacity and compartments");
    require(!alternative.backpack->slots[0].bodyAnchor &&
        alternative.backpack->slots[0].x == -1 && alternative.backpack->slots[1].x == 1 &&
        alternative.backpack->slots[2].y == -1, "Edge coordinates must remain panel-relative");
    fixture.write("loadout.toml", "schema_version=1\nbackpack='small_sling_bag'\nequipment=[]\n");
    require(viewer::loadStorageLoadout(fixture.directory).backpack->grid.accessTime == 1.22,
        "Sling bag must use its former bottom-row base access time");
    fixture.write("loadout.toml", "schema_version=1\nequipment=[]\n");
    const auto empty = viewer::loadStorageLoadout(fixture.directory);
    require(empty.equipment.empty() && !empty.backpack, "Unequipped loadout must not invent storage");
}
void anchorDescriptions() {
    Fixture fixture;
    fixture.write("loadout.toml", "schema_version=1\nequipment=['belt']\n");
    fixture.write("equipment.toml", R"(schema_version=2
[[equipment]]
id="belt"
name="Utility belt"
body_anchor=[0, 0.4]
[[equipment.slots]]
id="center"
name="Center"
width=2
height=1
access_time=0.5
[[equipment.slots]]
id="side"
name="Side"
body_anchor=[-1, 0.46]
width=1
height=1
access_time=1
)");
    const auto gear = viewer::loadStorageLoadout(fixture.directory).equipment.at(0);
    require(gear.slots[0].bodyAnchor && gear.slots[0].bodyAnchor->y == .4 &&
        gear.slots[0].x == 0 && gear.slots[0].y == 0, "Anchored gear must support default local coordinates");
    require(gear.slots[1].bodyAnchor && gear.slots[1].bodyAnchor->x == -1 && gear.slots[1].bodyAnchor->y == .46,
        "A compartment must be able to override its gear's anchor");
    fixture.replace("equipment.toml", "body_anchor=[-1, 0.46]", "body_anchor=[0, inf]");
    fixture.rejects("equipment.toml", "belt.side.body_anchor");
    for (const auto* pair : {"true", "[]", "[1]", "[0,0,0]", "[1.1,0]", "[0,-0.1]", "[0,1.1]", "[nan,0]", "['left',0]"}) {
        Fixture invalid;
        invalid.replace("equipment.toml", "body_anchor = [0.42, 0.47]", std::string("body_anchor = ") + pair);
        invalid.rejects("equipment.toml", "hip_holster.body_anchor");
    }
    Fixture unanchored;
    unanchored.replace("equipment.toml", "body_anchor = [0.42, 0.47]", "");
    unanchored.rejects("equipment.toml", "hip_holster.holster.body_anchor");
    Fixture old;
    old.replace("equipment.toml", "schema_version = 2", "schema_version = 1");
    old.rejects("equipment.toml", "schema_version");
}
void invalidReferences() {
    Fixture fixture;
    fixture.write("loadout.toml", "schema_version=1\nbackpack='missing'\nequipment=[]\n");
    fixture.rejects("loadout.toml", "unknown id missing");
    fixture.write("loadout.toml", "schema_version=1\nequipment=['missing']\n");
    fixture.rejects("loadout.toml", "unknown id missing");
    fixture.write("loadout.toml", "schema_version=1\nequipment=['hip_holster','hip_holster']\n");
    fixture.rejects("loadout.toml", "duplicate id");
    fixture.write("loadout.toml", "schema_version=1\nequipment=[7]\n");
    fixture.rejects("loadout.toml", "string IDs");
    fixture.write("loadout.toml", "schema_version=2\nequipment=[]\n");
    fixture.rejects("loadout.toml", "schema_version");
}
void invalidCatalogs() {
    for (const auto* field : {"obstruction_time_per_cell", "support_time_per_cell"}) {
        for (const auto* value : {"-1", "nan", "inf", "'slow'"}) {
            Fixture fixture;
            fixture.replace("backpacks.toml", std::string(field) + " = 0.08", std::string(field) + " = " + value);
            fixture.rejects("backpacks.toml", field);
        }
        Fixture missing;
        missing.replace("backpacks.toml", std::string(field) + " = 0.08", "");
        missing.rejects("backpacks.toml", field);
    }
    for (const auto* value : {"'handgun'", "[1]", "['']", "['wrong tag']", "['Handgun']", "['handgun','handgun']"}) {
        Fixture fixture;
        fixture.replace("equipment.toml", "allowed_tags = [\"handgun\"]", std::string("allowed_tags = ") + value);
        fixture.rejects("equipment.toml", "allowed_tags");
    }
    {
        Fixture fixture;
        fixture.replace("equipment.toml", "allowed_tags = [\"handgun\"]", "allowed_tags = []");
        require(viewer::loadStorageLoadout(fixture.directory).equipment[0].slots[0].grid.allowedTags.empty(),
            "An empty allowed_tags array must be unrestricted");
        // Main backpack grids use the same field and parsing rules as pockets.
        fixture.replace("backpacks.toml", "access_time = 3.08", "access_time = 3.08\nallowed_tags = ['utility','long_gun']");
        require(viewer::loadStorageLoadout(fixture.directory).backpack->grid.allowedTags ==
            std::vector<std::string>{"utility", "long_gun"}, "Backpack grid restrictions were lost");
    }
    for (const auto& value : {"0", "17", "2.5", "'four'"}) {
        Fixture fixture;
        fixture.replace("backpacks.toml", "width = 4", std::string("width = ") + value);
        fixture.rejects("backpacks.toml", "width");
    }
    for (const auto& value : {"-0.1", "nan", "inf"}) {
        Fixture fixture;
        fixture.replace("equipment.toml", "access_time = 0.35", std::string("access_time = ") + value);
        fixture.rejects("equipment.toml", "access_time");
    }
    for (const auto& value : {"1.01", "-1.01", "nan"}) {
        Fixture fixture;
        fixture.replace("equipment.toml", "x = 0", std::string("x = ") + value);
        fixture.rejects("equipment.toml", "coordinates");
    }
    {
        Fixture fixture;
        fixture.replace("backpacks.toml", "access_time = 1.22", "access_time = -1");
        fixture.rejects("backpacks.toml", "access_time");
    }
    {
        Fixture fixture;
        fixture.replace("equipment.toml", "id = \"jacket\"", "id = \"hip_holster\"");
        fixture.rejects("equipment.toml", "duplicate id");
    }
    {
        Fixture fixture;
        fixture.replace("equipment.toml", "id = \"right_pocket\"", "id = \"left_pocket\"");
        fixture.rejects("equipment.toml", "duplicate id");
    }
    {
        Fixture fixture;
        std::filesystem::remove(fixture.directory / "equipment.toml");
        fixture.rejects("equipment.toml", "");
    }
}
} // namespace
int main() {
    try {
        selectedStorage(); anchorDescriptions(); invalidReferences(); invalidCatalogs();
        std::cout << "Storage configuration checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
