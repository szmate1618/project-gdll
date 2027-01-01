#include "loadout_ids.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    std::filesystem::path root = std::filesystem::current_path() /
        ("item-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() {
        std::filesystem::create_directory(root);
        std::filesystem::create_directories(root / "storage");
        std::filesystem::copy(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", root / "storage/weapons",
            std::filesystem::copy_options::recursive);
        std::filesystem::copy(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/ammo", root / "storage/ammo",
            std::filesystem::copy_options::recursive);
        std::filesystem::copy(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/medical", root / "storage/medical",
            std::filesystem::copy_options::recursive);
        std::filesystem::copy(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/items", root / "storage/items",
            std::filesystem::copy_options::recursive);
        std::filesystem::copy_file(std::filesystem::path(VIEWER_ITEM_ROOT) / "inventory.toml", root / "inventory.toml");
        std::filesystem::copy_file(std::filesystem::path(VIEWER_ITEM_ROOT) / "skills.toml", root / "skills.toml");
        std::filesystem::copy(std::filesystem::path(VIEWER_ITEM_ROOT) / "skills", root / "skills", std::filesystem::copy_options::recursive);
    }
    ~Fixture() { std::filesystem::remove_all(root); }
    void inventory(const char* text) { std::ofstream(root / "inventory.toml") << text; }
    void replace(const char* filename, const std::string& from, const std::string& to) {
        std::ifstream file(root / filename);
        std::string text{std::istreambuf_iterator<char>(file), {}};
        const auto position = text.find(from);
        require(position != std::string::npos, "Fixture text missing");
        text.replace(position, from.size(), to);
        std::ofstream(root / filename) << text;
    }
    void rejects(const char* file, const char* reason) {
        try { viewer::loadInventoryContents(root); }
        catch (const std::exception& error) {
            const std::string message(error.what());
            require(message.find(file) != std::string::npos, "Error omitted filename");
            require(message.find(reason) != std::string::npos, "Error omitted invalid field");
            return;
        }
        throw std::runtime_error("Invalid item configuration was accepted");
    }
};
void starterInventory() {
    const auto inventory = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    const std::array<const char*, 6> expected{"pistol", "submachine_gun", "shotgun", "sniper", "he_grenade", "molotov"};
    require(inventory.owned.size() == 46 && inventory.quantities.size() == 18,
        "Starting ownership must include weapons, consumables, shelter items and crafting supplies");
    require(inventory.quantities.at(loadoutId("bandages")) == 4 && inventory.quantities.at(loadoutId("advanced_bandages")) == 2 &&
            inventory.quantities.at(loadoutId("painkillers")) == 3 && inventory.quantities.at(loadoutId("splints")) == 2,
            "The starter inventory must include four stocked medical stacks");
    require(inventory.owned.at(loadoutId("reference_axe")).inventory().name == "Reference Axe" &&
        inventory.owned.at(loadoutId("reference_axe")).hasTag("crafting"),
        "The reference axe must be available in the starter crafting inventory");
    const auto weapons = std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons";
    const auto axe = viewer::loadItem(weapons, "axe");
    const auto sword = viewer::loadItem(weapons, "sword");
    require(axe.hasTag("legacy") && !axe.hasTag("legendary") && !inventory.owned.at(loadoutId("reference_axe")).hasTag("legacy"),
        "Only the native axe should carry the legacy tag");
    require(sword.hasTag("legendary") && !sword.hasTag("legacy") &&
            sword.inventory().name == "Laser Sword" && sword.gameplay().name == "Laser Sword",
            "The Laser Sword must have a consistent name and remain legendary");
    const auto& arming = inventory.owned.at(loadoutId("arming_sword"));
    require(arming.hasTag("sword") && arming.hasTag("crafting") && !arming.hasTag("legacy") &&
        !arming.hasTag("legendary") && !arming.inventory().meleeDamage && arming.grips().size() == 1,
        "The Arming Sword must start gripped and use impact damage");
    for (std::size_t slot = 0; slot < expected.size(); ++slot) {
        if (slot < 5) require(inventory.hotbar[slot + 2] == loadoutId(expected[slot]), "Weapon hotbar order must match slots 2–6");
        const auto& item = inventory.owned.at(loadoutId(expected[slot]));
        require(item.gameplay().id == expected[slot] && item.inventory().type == "weapon", "Item gameplay reference was lost");
        require(item.inventory().width > 0 && item.inventory().height > 0 && !item.tags().empty(), "Item footprint/tags missing");
        const std::string category = slot == 0 ? "handgun" : slot >= 4 ? "grenade" : "long_gun";
        require(std::find(item.tags().begin(), item.tags().end(), category) != item.tags().end(),
            "Weapon category must come from its comma-separated tags file");
    }
    require(inventory.hotbar[1] == viewer::Shortcut::forSkill("punch") && inventory.skills.at("punch") == "Punch", "Punch shortcut must reference the registered skill");
    require(inventory.hotbar[0] == viewer::Shortcut::forSkill("object_handling") && inventory.skills.at("object_handling") == "Object handling",
            "Slot 0 must contain the Object handling skill");
    require(inventory.hotbar[7] == viewer::Shortcut::forSkill("kick") && inventory.skills.at("kick") == "Kick" && inventory.owned.count(loadoutId("molotov")),
        "Kick must replace the Molotov shortcut while keeping the bottle in storage");
    require(inventory.hotbar[8] == loadoutId("stake") && inventory.owned.at(loadoutId("stake")).hasTag("throwable"), "Slot 8 must select the owned throwable stake");
    require(inventory.hotbar[9] == viewer::Shortcut::forSkill("axe"), "Slot 9 must create the axe melee weapon");
    const auto& pistol = inventory.owned.at(loadoutId("pistol"));
    require(pistol.inventory().width == 2 && pistol.inventory().height == 1, "Pistol must have a 2x1 cell footprint");
    const auto& sniper = inventory.owned.at(loadoutId("sniper"));
    require(sniper.inventory().width == 5 && sniper.inventory().height == 2, "Sniper footprint must come from its item descriptor");
    Fixture fixture;
    fixture.inventory("[weapons]\npistol=0\n[hotbar]\n9='pistol'\n");
    const auto partial = viewer::loadInventoryContents(fixture.root);
    require(partial.owned.size() == 1 && partial.hotbar[9] == viewer::loadoutItemIds(fixture.root).at("pistol") && partial.hotbar[0].empty(),
        "Ownership must follow the inventory, including an owned empty firearm, and allow sparse shortcuts");
    fixture.replace("storage/weapons/pistol.inventory.toml", "width = 2", "width = 3");
    require(viewer::loadInventoryContents(fixture.root).owned.at(viewer::loadoutItemIds(fixture.root).at("pistol")).inventory().width == 3,
        "Editing the item descriptor must change its grid footprint independently of gameplay");
    fixture.replace("storage/weapons/pistol.gameplay.toml", "magazine_capacity = 12", "magazine_capacity = 7");
    const auto configured = viewer::loadInventoryContents(fixture.root).owned.at(viewer::loadoutItemIds(fixture.root).at("pistol"));
    require(configured.inventory().width == 3 && configured.gameplay().magazineCapacity == 7,
        "One loaded item must retain both independently configured components");
    fixture.replace("storage/weapons/pistol.inventory.toml", R"(["handgun", "ranged"])", "['handgun', 'ranged', 'utility']");
    require(viewer::loadInventoryContents(fixture.root).owned.at(viewer::loadoutItemIds(fixture.root).at("pistol")).tags() ==
        std::vector<std::string>{"handgun", "ranged", "utility"}, "Tag parsing must preserve descriptor order");
    fixture.replace("storage/items/arming_sword.inventory.toml", "grip_part = \"handle\"", "grip_part = \"guard\"");
    fixture.inventory("[weapons]\n[equipment.spare]\nitem='arming_sword'\n");
    const auto spare = viewer::loadInventoryContents(fixture.root).owned.at(viewer::loadoutItemIds(fixture.root).at("spare"));
    require(spare.id() == viewer::loadoutItemIds(fixture.root).at("spare") && spare.prototype() == "arming_sword" &&
        spare.grips().at(0).position == glm::vec3(0, .09f, 0),
        "A renamed instance must retain the grip at the selected part's center");
    fixture.inventory("[weapons]\n");
    require(viewer::loadInventoryContents(fixture.root).owned.empty(), "No ownership entries must mean no owned items");
}
void ammoDefinitionsAndStacks() {
    {
        Fixture fixture;
        fixture.inventory("[weapons]\n[equipment.roof]\nitem='canopy'\n");
        const auto contents=viewer::loadInventoryContents(fixture.root);
        const auto& item=contents.owned.at(viewer::loadoutItemIds(fixture.root).at("roof"));
        require(item.inventory().type=="equipment" && item.id()==viewer::loadoutItemIds(fixture.root).at("roof") && item.prototype()=="canopy" && item.gameplay().id.empty() &&
                item.inventory().acoustics=="canopy" && !item.inventory().stackable,
                "Equipment aliases must retain starting-instance identity and their shared physical definition");
        fixture.inventory("[weapons]\n[equipment.'bad/id']\nitem='canopy'\n");
        fixture.rejects("inventory.toml","equipment ID");
    }
    Fixture fixture;
    fixture.inventory("[weapons]\n[ammo.first]\nitem='pistol_rounds'\nquantity=60\n"
        "[ammo.empty]\nitem='pistol_rounds'\nquantity=0\n");
    const auto inventory = viewer::loadInventoryContents(fixture.root);
    const auto& stack = inventory.owned.at(viewer::loadoutItemIds(fixture.root).at("first"));
    require(stack.id() == viewer::loadoutItemIds(fixture.root).at("first") && stack.prototype() == "pistol_rounds" && stack.gameplay().id.empty() && stack.inventory().type == "ammo" &&
        stack.inventory().ammoType == "pistol_rounds" && stack.inventory().stackable && stack.inventory().maxStack == 60,
        "Ammo stack must retain its unique ID, ammo type and stack limit without weapon gameplay");
    require(inventory.owned.at(viewer::loadoutItemIds(fixture.root).at("empty")).id() == viewer::loadoutItemIds(fixture.root).at("empty") && inventory.quantities.at(viewer::loadoutItemIds(fixture.root).at("empty")) == 0 &&
        inventory.quantities.at(viewer::loadoutItemIds(fixture.root).at("first")) == 60, "Independent stacks of one ammo item must preserve configured quantities, including zero");
    for (const auto* quantity : {"-1", "61", "1.5", "'3'"}) {
        fixture.inventory((std::string("[weapons]\n[ammo.rounds]\nitem='pistol_rounds'\nquantity=") + quantity).c_str());
        fixture.rejects("inventory.toml", "quantity");
    }
    fixture.inventory("[weapons]\n[ammo]\npistol_rounds=120\n");
    fixture.rejects("inventory.toml", "item and quantity");
    fixture.inventory("[weapons]\n[ammo.rounds]\nitem='pistol_rounds'\nquantity=1\n");
    fixture.replace("storage/ammo/pistol_rounds.inventory.toml", "max_stack = 60", "max_stack = 0");
    fixture.rejects("pistol_rounds.inventory.toml", "max_stack");
    fixture.replace("storage/ammo/pistol_rounds.inventory.toml", "max_stack = 0", "max_stack = 60");
    fixture.replace("storage/ammo/pistol_rounds.inventory.toml", "stackable = true", "stackable = false");
    fixture.rejects("pistol_rounds.inventory.toml", "stackable");
}
void unitAndStackMasses() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const auto rounds=viewer::loadItem(root/"storage/ammo","pistol_rounds");
    const auto tape=viewer::loadItem(root/"storage/items","duct_tape");
    const auto wire=viewer::loadItem(root/"storage/items","wire_spool");
    const auto molotov=viewer::loadItem(root/"storage/weapons","molotov");
    const auto bottles=viewer::loadPlayerInventory(root);
    require(std::abs(viewer::itemMassKg(rounds,60)-.72f)<1e-6f &&
            std::abs(viewer::itemMassKg(rounds,7)-.084f)<1e-6f,
        "Ammunition mass must sum individual cartridges for full and partial stacks");
    require(viewer::itemMassKg(rounds,0)==0 && viewer::itemMassKg(tape,0)==0,
        "An empty count or metre stack must have no contents mass");
    require(std::abs(viewer::itemMassKg(tape,250)-.00125f)<1e-7f &&
            std::abs(viewer::itemMassKg(wire,20000)-.4f)<1e-6f,
        "Metre stack mass must use displayed metres rather than raw millimetres");
    require(std::abs(viewer::itemMassKg(molotov,0)-.8f)<1e-6f &&
            std::abs(viewer::itemMassKg(*bottles.find(loadoutId("molotovs_1")),0)-.8f)<1e-6f &&
            !molotov.inventory().stackable && bottles.find(loadoutId("molotovs_2"))->gameplay().id == molotov.prototype(),
        "Equipped and spare Molotovs must use the same individual bottle mass");
    require(std::abs(viewer::itemMassKg(rounds,13)+viewer::itemMassKg(rounds,47)-viewer::itemMassKg(rounds,60))<1e-6f,
        "Splitting and merging a stack must conserve mass");
    viewer::ItemInventoryConfig config;
    config.name="Weighted parts"; config.type="equipment"; config.width=config.height=1;
    config.stackable=true; config.maxStack=10; config.model.massKg=.4f;
    viewer::ItemModelPart part; part.name="light"; part.material="wood"; part.massKg=.1f;
    config.model.parts.push_back(part);
    part.name="heavy"; part.massKg=.3f; config.model.parts.push_back(part);
    const auto modeled=viewer::Item("weighted_parts",config,{}, {"crafting"});
    const auto stack=viewer::itemStackModel(modeled,5);
    require(std::abs(stack.massKg-2)<1e-6f && stack.parts[0].massKg && stack.parts[1].massKg &&
            std::abs(*stack.parts[0].massKg-.5f)<1e-6f && std::abs(*stack.parts[1].massKg-1.5f)<1e-6f &&
            modeled.inventory().model.parts[0].massKg==.1f,
        "Stack models must scale every component mass while preserving the unit definition");
}
void liquidContainers() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can");
    require(can.inventory().type=="liquid_container" && !can.inventory().stackable &&
            can.inventory().liquidContainer && can.inventory().liquidContainer->capacityLitres==20.5f &&
            can.liquidFillLitres()==20 && std::abs(viewer::itemMassKg(can,0)-16)<1e-5f,
        "The gasoline can must have a 20.5 litre cavity and mass from its dry shell and current fuel");
    const auto poured=can.withLiquidFill(3.25f).withId(102);
    require(poured.liquidFillLitres()==3.25f && can.liquidFillLitres()==20 &&
            std::abs(viewer::itemMassKg(poured,0)-3.605f)<1e-5f,
        "Fill must belong to each container instance and survive renaming");
    for (const auto fill : {-1.f,20.501f,std::numeric_limits<float>::quiet_NaN()}) {
        bool rejected=false;
        try { (void)can.withLiquidFill(fill); } catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"Liquid fill must be finite and fit the cavity");
    }
    Fixture fixture;
    fixture.inventory("[weapons]\n[equipment.can]\nitem='gasoline_can'\nfill_litres=12.5\n");
    require(viewer::loadInventoryContents(fixture.root).owned.at(viewer::loadoutItemIds(fixture.root).at("can")).liquidFillLitres()==12.5f,
        "Initial inventory must support per-instance liquid fill in litres");
    fixture.inventory("[weapons]\n[equipment.can]\nitem='gasoline_can'\nfill_litres=20.6\n");
    fixture.rejects("inventory.toml","fill_litres");
    for (const auto& replacement : {std::pair{"capacity_litres = 20.5","capacity_litres = 21.0"},
                                    std::pair{"initial_fill_litres = 20.0","initial_fill_litres = -1.0"},
                                    std::pair{"opening_depth = 0.005","opening_depth = 0.5"}}) {
        Fixture malformed;
        malformed.replace("storage/items/gasoline_can.inventory.toml",replacement.first,replacement.second);
        malformed.rejects("gasoline_can.inventory.toml","");
    }
    Fixture stacked;
    stacked.replace("storage/items/gasoline_can.inventory.toml","height = 3","height = 3\nstackable = true\nmax_stack = 2");
    stacked.rejects("gasoline_can.inventory.toml","cannot stack");
}
void craftingDefinitionsAndQuantities() {
    Fixture fixture;
    const std::string descriptor =
        "schema_version=3\nid='test_tape'\nname='Test tape'\ntype='equipment'\n"
        "width=1\nheight=1\nstackable=true\nquantity_unit='m'\nmax_stack=50.0\n";
    const auto define = [&](const std::string& tags) {
        std::ofstream(fixture.root / "storage/items/test_tape.inventory.toml") << descriptor << "tags=" << tags << '\n';
    };
    define("['crafting','bind']");
    fixture.inventory("[weapons]\n[equipment.tape]\nitem='test_tape'\nquantity=1.275\n");
    auto contents = viewer::loadInventoryContents(fixture.root);
    const auto& tape = contents.owned.at(viewer::loadoutItemIds(fixture.root).at("tape"));
    require(tape.inventory().stackable && tape.inventory().maxStack == 50000 &&
            tape.inventory().quantityUnit == "m" && contents.quantities.at(viewer::loadoutItemIds(fixture.root).at("tape")) == 1275 &&
            tape.inventory().acoustics == "test_tape" && tape.tags() == std::vector<std::string>{"crafting","bind"},
        "Inline equipment descriptors must retain tags, definition identity and fractional metres as integer millimetres");
    require(viewer::formatItemQuantity(tape.inventory(),1275) == "1.275 m" &&
            viewer::formatItemQuantity(tape.inventory(),12300) == "12.3 m" &&
            viewer::formatItemQuantity(tape.inventory(),1001) == "1.001 m" &&
            viewer::formatItemQuantity(tape.inventory(),0) == "0 m",
        "Metre quantities must display their exact useful precision and unit");
    for (const auto* quantity : {"-1.0", "50.001", "0.0001", "inf", "nan", "'2'", "5000000"}) {
        fixture.inventory((std::string("[weapons]\n[equipment.tape]\nitem='test_tape'\nquantity=") + quantity + "\n").c_str());
        fixture.rejects("inventory.toml", "quantity");
    }
    fixture.inventory("[weapons]\n[equipment.tape]\nitem='test_tape'\nquantity=0\n");
    require(viewer::loadInventoryContents(fixture.root).quantities.at(viewer::loadoutItemIds(fixture.root).at("tape")) == 0,
        "Empty metre stacks must retain their configured identity");
    for (const auto* tags : {"[]", "'crafting'", "['crafting','crafting']", "['crafting',4]", "['']", "['wrong tag']"}) {
        define(tags);
        fixture.rejects("test_tape.inventory.toml", "tag");
    }
    define("['crafting','bind']");
    fixture.replace("storage/items/test_tape.inventory.toml", "max_stack=50.0", "max_stack=0.0001");
    fixture.rejects("test_tape.inventory.toml", "max_stack");
    define("['crafting','bind']");
    fixture.replace("storage/items/test_tape.inventory.toml", "quantity_unit='m'", "quantity_unit='kg'");
    fixture.rejects("test_tape.inventory.toml", "quantity_unit");
    define("['crafting','bind']");
    fixture.replace("storage/items/test_tape.inventory.toml", "quantity_unit='m'", "quantity_unit='count'");
    fixture.replace("storage/items/test_tape.inventory.toml", "max_stack=50.0", "max_stack=50");
    fixture.inventory("[weapons]\n[equipment.tape]\nitem='test_tape'\nquantity=1.5\n");
    fixture.rejects("inventory.toml", "integer");
    fixture.inventory("[weapons]\n[equipment.tape]\nitem='test_tape'\nquantity=12\n");
    contents = viewer::loadInventoryContents(fixture.root);
    require(contents.quantities.at(viewer::loadoutItemIds(fixture.root).at("tape")) == 12 && viewer::formatItemQuantity(contents.owned.at(viewer::loadoutItemIds(fixture.root).at("tape")).inventory(),12) == "12",
        "Counted equipment stacks must retain the existing integer quantity contract");
}
void meleeDamageOverrides() {
    Fixture fixture;
    const auto directory=fixture.root/"storage/items";
    const auto file=directory/"test_damage.inventory.toml";
    const std::string descriptor="schema_version=3\nid='test_damage'\nname='Test damage'\ntype='equipment'\n"
        "tags=['crafting']\nwidth=1\nheight=1\n";
    { std::ofstream output(file); output<<descriptor; }
    require(!viewer::loadItem(directory,"test_damage").inventory().meleeDamage,
        "Omitting damage must select the impact-based fallback");
    for (const float amount : {0.f,.35f,1.f}) {
        { std::ofstream output(file); output<<descriptor<<"damage="<<amount<<'\n'; }
        require(viewer::loadItem(directory,"test_damage").inventory().meleeDamage==amount,
            "An explicit damage override, including zero, must be retained");
    }
    for (const auto* value : {"-0.1", "1.1", "nan", "inf", "'strong'"}) {
        { std::ofstream output(file); output<<descriptor<<"damage="<<value<<'\n'; }
        bool rejected=false;
        try { (void)viewer::loadItem(directory,"test_damage"); }
        catch (const std::runtime_error& error) {
            rejected=true;
            require(std::string(error.what()).find(file.string())!=std::string::npos,
                "Invalid damage errors must identify the descriptor");
        }
        require(rejected,"An invalid explicit damage override was accepted");
    }
}
void invalidInventory() {
    Fixture fixture;
    for (const auto* angle : {"0", "90", "180", "270"}) {
        fixture.inventory((std::string("[weapons]\npistol=1\n[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0\ny=0\nrotation=") + angle).c_str());
        require(viewer::loadInventoryContents(fixture.root).placements.at(viewer::loadoutItemIds(fixture.root).at("pistol")).rotation == std::stoi(angle), "Configured rotation was not parsed");
    }
    for (const auto* angle : {"-90", "45", "360", "90.5", "'90'"}) {
        fixture.inventory((std::string("[weapons]\npistol=1\n[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0\ny=0\nrotation=") + angle).c_str());
        fixture.rejects("inventory.toml", "rotation");
    }
    for (const auto* text : {
        "[weapons]\npistol=1\n[hotbar]\n0='sniper'\n",
        "[weapons]\npistol=1\n[hotbar]\n0=5\n",
        "[weapons]\npistol=1\n[hotbar]\n10='pistol'\n",
        "[weapons]\npistol=1\n[hotbar]\n'01'='pistol'\n",
        "[weapons]\npistol=1\n[hotbar]\n'-1'='pistol'\n",
        "hotbar=[]\n[weapons]\npistol=1\n"}) {
        fixture.inventory(text);
        fixture.rejects("inventory.toml", "hotbar");
    }
    fixture.inventory("[weapons]\npistol=-1\n");
    fixture.rejects("inventory.toml", "round count");
    fixture.inventory("[weapons]\nbackup={item='he_grenade', loaded=0}\n");
    fixture.rejects("inventory.toml", "round count");
    fixture.inventory("[weapons]\nbackup={item='he_grenade', loaded=1, quantity=5}\n");
    fixture.rejects("inventory.toml", "quantity");
    fixture.inventory("[weapons]\nbackup={item='../pistol', loaded=1}\n");
    fixture.rejects("inventory.toml", "weapon");
    fixture.inventory("[weapons]\nbackup={item='pistol', loaded=1}\n[ammo.backup]\nitem='pistol_rounds'\nquantity=1\n");
    fixture.rejects("inventory.toml", "duplicate owned item ID");
    fixture.inventory("[weapons]\n'../pistol'=1\n");
    fixture.rejects("inventory.toml", "weapon ID");
    for (const auto* text : {
        "[weapons]\npistol=1\n[placements.sniper]\nstorage='body/hip_holster/holster'\nx=0\ny=0\n",
        "[weapons]\npistol=1\n[placements.pistol]\nstorage='body/hip_holster/holster'\nx=-1\ny=0\n",
        "[weapons]\npistol=1\n[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0.5\ny=0\n",
        "[weapons]\npistol=1\n[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0\ny=16\n"}) {
        fixture.inventory(text);
        fixture.rejects("inventory.toml", "placements");
    }

}
void invalidDefinitions() {
    {
        Fixture fixture;
        fixture.replace("storage/items/arming_sword.inventory.toml", "grip_part = \"handle\"", "grip_part = \"missing\"");
        fixture.rejects("arming_sword.inventory.toml", "grip_part");
    }
    {
        Fixture fixture;
        fixture.replace("storage/items/arming_sword.inventory.toml", "width = 1", "width = 1\nstackable = true\nmax_stack = 2");
        fixture.rejects("arming_sword.inventory.toml", "grip_part");
    }
    {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.gameplay.toml", "shot_interval_seconds = 0.3", "shot_interval_seconds = -1");
        fixture.rejects("pistol.gameplay.toml", "interval");
    }
    for (const auto* value : {"0", "17", "2.5", "'two'"}) {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.inventory.toml", "width = 2", std::string("width = ") + value);
        fixture.rejects("pistol.inventory.toml", "width");
    }
    {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.inventory.toml", "height = 1", "height = 0");
        fixture.rejects("pistol.inventory.toml", "height");
    }
    {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.inventory.toml", "schema_version = 3", "schema_version = 2");
        fixture.rejects("pistol.inventory.toml", "schema_version");
    }
    {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.inventory.toml", "weapon = \"pistol\"", "weapon = \"sniper\"");
        fixture.rejects("pistol.inventory.toml", "matching item/weapon IDs");
    }
    {
        Fixture fixture;
        fixture.replace("storage/weapons/pistol.inventory.toml", "tags = ", "other = ");
        fixture.rejects("pistol.inventory.toml", "tags");
    }
    {
        Fixture fixture;
        std::filesystem::remove(fixture.root / "storage/weapons/pistol.gameplay.toml");
        fixture.rejects("pistol.inventory.toml", "gameplay definition");
    }
    {
        Fixture fixture;
        std::filesystem::remove(fixture.root / "storage/weapons/pistol.inventory.toml");
        fixture.rejects("pistol.inventory.toml", "");
    }
}
void ragAndSoakingMetadata() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const auto rag=viewer::loadItem(root/"storage/items","rag");
    require(rag.hasTag("bind") && rag.hasTag("crafting") && rag.hasTag("absorbent") &&
            rag.inventory().stackable && rag.inventory().model.parts.size()==1 &&
            rag.inventory().model.parts[0].tags==rag.tags(),
        "A rag must be a modeled absorbent crafting material and binding");
    const auto soaked=rag.withTag("soaked_gasoline").withPartTag(0,"soaked_gasoline");
    require(!rag.hasTag("soaked_gasoline") && soaked.hasTag("soaked_gasoline") &&
            soaked.inventory().type==rag.inventory().type && soaked.prototype()==rag.prototype() && !soaked.custom() &&
            std::find(soaked.inventory().model.parts[0].tags.begin(),soaked.inventory().model.parts[0].tags.end(),"soaked_gasoline")!=soaked.inventory().model.parts[0].tags.end(),
        "Runtime soaking metadata must preserve native identity without modifying the shared dry definition");
    require(soaked.withId(103).tagState().partTags==soaked.tagState().partTags &&
            !viewer::itemStacksCompatible(rag,soaked) && viewer::itemStacksCompatible(soaked,soaked.withId(101)),
        "Soaking must survive transfers and keep dry/wet materials in separate stacks");
    const auto bottle=viewer::loadItem(root/"storage/items","bottle").withLiquidFill(.2f).withTag("marked");
    require(bottle.inventory().liquidContainer->liquidId=="water" && bottle.liquidFillLitres()==.2f,
        "Runtime tags must preserve a container's current fill and liquid identity");
    for (const auto* tag:{"", "soaked gasoline", "bad/tag"}) {
        bool rejected=false;
        try { (void)rag.withPartTag(0,tag); } catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"Invalid component tag strings must be rejected");
    }
    auto invalid=rag.tagState(); invalid.partTags.clear();
    bool rejected=false;
    try { (void)rag.withTagState(invalid); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected,"Runtime tag state must match the definition's component count");
    Fixture fixture;
    fixture.replace("storage/items/rag.inventory.toml","tags = [\"crafting\", \"bind\", \"rag\", \"cloth\", \"absorbent\"]\ncenter", "tags = [\"rag\", \"rag\"]\ncenter");
    fixture.rejects("rag.inventory.toml","tag");
}
} // namespace
int main() {
    try {
        starterInventory(); ammoDefinitionsAndStacks(); unitAndStackMasses(); liquidContainers(); ragAndSoakingMetadata(); craftingDefinitionsAndQuantities(); meleeDamageOverrides(); invalidInventory(); invalidDefinitions();
        std::cout << "Item definitions and inventory shortcuts passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
