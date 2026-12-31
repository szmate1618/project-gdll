#include "campaign_config.hpp"
#include "inventory/spray_can.hpp"
#include "protocol.hpp"
#include "resources.hpp"
#include "zombie_scenario_parse.hpp"
#include <glm/geometric.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
using Table = toml::table;
using Keys = std::initializer_list<std::string_view>;
void require(bool ok, const std::string& detail) {
    if (!ok) throw std::runtime_error("Invalid campaign " + detail);
}
void keys(const Table& t, Keys allowed) {
    for (const auto& entry : t)
        require(std::find(allowed.begin(), allowed.end(), entry.first.str()) != allowed.end(),
                "setting '" + std::string(entry.first.str()) + "'");
}
const Table& table(const Table& parent, std::string_view name) {
    const auto* t = parent[name].as_table();
    require(t && !t->empty(), "table " + std::string(name));
    return *t;
}
std::string text(const Table& t, const char* key, std::size_t limit = 100) {
    auto s = t[key].value_or(std::string{});
    require(!s.empty() && s.size() <= limit && s.find_first_of("\r\n\t") == std::string::npos, key);
    return s;
}
void expect(const Table& t, const char* key, const char* value) {
    require(text(t,key) == value, std::string(key) + ", expected " + value);
}
bool flag(const Table& t, const char* key) {
    const auto value=t[key].value_exact<bool>();
    require(value.has_value(),key);
    return *value;
}
std::size_t count(const Table& t, const char* key, int minimum = 1, int maximum = 256) {
    auto n = t[key].value_exact<std::int64_t>();
    require(n && *n >= minimum && *n <= maximum, key);
    return std::size_t(*n);
}
double number(const toml::node* node, const char* key) {
    require(node && node->is_number(), key);
    const auto n = node->value<double>();
    require(n && std::isfinite(*n) && std::abs(*n) < 1e6, key);
    return *n;
}
float positive(const Table& t, const char* key) {
    const auto n = float(number(t.get(key),key));
    require(n > 0, key);
    return n;
}
glm::vec2 point(const toml::node* node) {
    const auto* a = node ? node->as_array() : nullptr;
    require(a && a->size() == 2, "X/Z point");
    return {number(a->get(0),"X"),number(a->get(1),"Z")};
}
CampaignBounds bounds(const Table& t, const char* key) {
    const auto* a = t[key].as_array();
    require(a && a->size() == 4, key);
    CampaignBounds result{};
    for (std::size_t i=0; i<4; ++i) result[i] = number(a->get(i),key);
    require(result[0] < result[2] && result[1] < result[3],key);
    return result;
}
void mission(CampaignConfig& c, const Table& t, std::size_t i, std::size_t version, const std::filesystem::path& path) {
    auto& m = c.missions[i];
    constexpr const char* ids[] = {"escape","supply","basilica"};
    expect(t,"id",ids[i]);
    m.id = ids[i];
    require(!t.contains("rebuild_world") || t["rebuild_world"].is_boolean(),"rebuild_world must be a boolean");
    m.rebuildWorld = t["rebuild_world"].value_or(false);
    if (i && !m.rebuildWorld) m.firstActor = c.missions[i-1].firstActor + c.missions[i-1].actorSlots;
    m.title = text(t,"title");
    m.briefing = text(t,"briefing",480);
    if (t.contains("debriefing")) m.debriefing = text(t,"debriefing",240);
    if (t.contains("failure_debriefing")) m.failureDebriefing = text(t,"failure_debriefing",240);
    expect(t,"finish",version>=8 && !i ? "extraction" : "checkpoint");
    if (i) {
        expect(t,"start",version>=8 && i==1 ? "ridge" : "checkpoint");
        expect(t,"target",i == 1 ? "cache" : "basilica");
    }
    std::size_t required = 0;
    if (i == 0) {
        keys(t,{"id","title","briefing","debriefing","failure_debriefing","rebuild_world","finish","houses","zombies"});
        const auto& h = table(t,"houses");
        keys(h,{"bounds","pool_size","max_separation_m","interior_per_house","safe_room","min_enemy_distance_m",
                "starting_item","equipped_item","house_item","spray_cans","neighbor_weapons"});
        c.houses = bounds(h,"bounds");
        if (version >= 6) c.housePoolSize = count(h,"pool_size",maxPlayers);
        else require(!h.contains("pool_size"),"pool_size requires version 6");
        if (version>=8) {
            c.neighborWeapons=flag(h,"neighbor_weapons");
            // Each slot picks two of the nearest four unreserved homes.
            require(!c.neighborWeapons || c.housePoolSize>=3*maxPlayers+2,"pool_size for neighboring weapons");
        } else require(!h.contains("neighbor_weapons"),"neighbor_weapons requires version 8");
        c.separation = positive(h,"max_separation_m");
        c.perHouse = count(h,"interior_per_house");
        c.enemyDistance = positive(h,"min_enemy_distance_m");
        require(h["safe_room"].value_exact<bool>() == true, "safe_room");
        if (version >= 7) {
            require(!h.contains("starting_item"),"use equipped_item and house_item in version 7");
            c.equippedItem = text(h,"equipped_item");
            c.houseItem = text(h,"house_item");
            require(c.equippedItem=="hunting_knife" && c.houseItem=="reference_axe","escape melee items");
            const auto* cans = h["spray_cans"].as_array();
            require(cans && cans->size()<=maxPlayers,"spray_cans");
            for (const auto& entry : *cans) {
                auto id = entry.value_or(std::string{});
                require(viewer::sprayColorIndex(id)!=viewer::noSprayColor,"spray can "+id);
                c.sprayCans.push_back(std::move(id));
            }
        } else {
            require(!h.contains("equipped_item") && !h.contains("house_item") && !h.contains("spray_cans"),
                    "escape loadout requires version 7");
            c.houseItem = text(h,"starting_item");
            require(c.houseItem=="hunting_knife","starting_item");
        }
        required = maxPlayers * c.perHouse;
    } else if (i == 1) {
        keys(t,{"id","title","briefing","debriefing","failure_debriefing","rebuild_world","start","target","finish","truck","zombies"});
        const auto& truck = table(t,"truck");
        expect(truck,"route","home");
        if (version>=8) {
            keys(truck,{"route","cargo_layout","supplies_optional","stops"});
            expect(truck,"cargo_layout","nine_crates");
            c.optionalSupplies=flag(truck,"supplies_optional");
            const auto* stops=truck["stops"].as_array();
            require(stops && stops->size()==3,"three supply stops");
            for (const auto& entry:*stops) {
                const auto* stop=entry.as_table();
                require(stop,"supply stop");
                keys(*stop,{"label","crates"});
                const auto* pair=(*stop)["crates"].as_array();
                require(pair && pair->size()==2,"two crates per stop");
                CampaignSupplyStop site{text(*stop,"label",32),{point(pair->get(0)),point(pair->get(1))}};
                const auto gap=glm::distance(site.crates[0],site.crates[1]);
                require(gap>=3 && gap<=12,"crate separation");
                c.supplyStops.push_back(std::move(site));
            }
        } else {
            keys(truck,{"route","cargo_layout"});
            expect(truck,"cargo_layout","three_racks");
        }
    } else {
        keys(t,{"id","title","briefing","debriefing","failure_debriefing","rebuild_world","start","target","finish","sanctuary","zombies"});
        const auto& s = table(t,"sanctuary");
        keys(s,{"reverse_route","reverse_until","kit","garrison_solo","garrison_extra_per_survivor","garrison_cap",
                "last_seen_threshold","last_seen_delay_seconds"});
        expect(s,"reverse_route","home");
        auto end = c.road.rend();
        if (version >= 6) {
            const auto stop = point(s.get("reverse_until"));
            const auto found = std::find(c.road.rbegin()+1,c.road.rend(),stop);
            require(found != c.road.rend(),"reverse_until must be a waypoint on the home route");
            end = found+1;
        } else require(!s.contains("reverse_until"),"reverse_until requires version 6");
        c.basilicaRoad.assign(c.road.rbegin(),end);
        expect(s,"kit","standard_basilica");
        c.garrisonSolo = count(s,"garrison_solo");
        c.garrison = {count(s,"garrison_extra_per_survivor",0), count(s,"garrison_cap")};
        require(c.garrisonSolo <= c.garrison.cap, "garrison cap");
        c.searchThreshold = count(s,"last_seen_threshold",1,3);
        c.searchDelay = positive(s,"last_seen_delay_seconds");
        required = c.garrison.cap;
    }
    if (t.contains("zombies")) {
        m.zombies.hordes = viewer::parseZombieHordes(table(t,"zombies"),path,m.zombies.version);
        (void)m.zombies.count();
    }
    for (const auto& horde : m.zombies.hordes) {
        require(horde.spawn || !horde.spawnDensity.empty(), "missing spawn region for " + horde.name);
        const bool travel = horde.movement == viewer::ZombieScenarioMovement::travel;
        const bool hasGoal = horde.destination || !horde.destinations.empty() || !horde.destinationDensity.empty();
        require(hasGoal == travel, "movement for " + horde.name);
        required += horde.scaling ? horde.scaling->cap : horde.count;
    }
    m.actorSlots = required;
    require(m.firstActor + required <= c.slots,"actor budget for " + m.id);
}
}

std::vector<std::filesystem::path> CampaignConfig::densityImages() const {
    std::vector<std::filesystem::path> images;
    for (const auto& mission : missions) {
        for (const auto& horde : mission.zombies.hordes) {
            for (const auto* path : {&horde.spawnDensity, &horde.destinationDensity}) {
                if (path->empty()) continue;
                const auto image = path->lexically_normal();
                if (std::find(images.begin(), images.end(), image) == images.end()) images.push_back(image);
            }
        }
    }
    return images;
}

std::filesystem::path campaignConfigPath() {
    return resourceRoot()/"scenarios/campaign/mariabesnyo/scenario.toml";
}
const CampaignConfig& campaignConfig() {
    static const CampaignConfig config = loadCampaignConfig(campaignConfigPath());
    return config;
}
CampaignConfig loadCampaignConfig(const std::filesystem::path& path) try {
    CampaignConfig c{};
    const auto root = toml::parse_file(path.u8string());
    keys(root,{"schema","version","id","title","level","defaults","location","route","mission"});
    expect(root,"schema","godollo.campaign");
    const auto version = count(root,"version");
    require(version >= 4 && version <= 8, "version");
    expect(root,"id","mariabesnyo");
    c.title = text(root,"title",48);
    c.level = text(root,"level");
    require(c.level == "mariabesnyo/mariabesnyo.glb","level");
    const auto& d = table(root,"defaults");
    keys(d,{"actor_slots","retry_layout","extraction_radius_m","extraction_height_m","min_hostile_spawn_from_checkpoint_m"});
    c.slots = count(d,"actor_slots",1,maxOutdoorZombies);
    expect(d,"retry_layout","same");
    c.radius = positive(d,"extraction_radius_m");
    c.height = positive(d,"extraction_height_m");
    c.safeDistance = positive(d,"min_hostile_spawn_from_checkpoint_m");
    require(c.radius <= 10000 && c.safeDistance >= c.radius,"checkpoint clearance");
    const auto& locations = table(root,"location");
    if (version>=8) keys(locations,{"extraction","checkpoint","ridge","cache","basilica"});
    else keys(locations,{"checkpoint","cache","basilica"});
    const auto& checkpoint = table(locations,"checkpoint");
    const auto& cache = table(locations,"cache");
    const auto& church = table(locations,"basilica");
    keys(checkpoint,{"xz","label"});
    keys(cache,{"xz","label"});
    keys(church,{"building","label"});
    c.checkpoint = point(checkpoint.get("xz"));
    c.cache = point(cache.get("xz"));
    c.extraction=c.supplyStart=c.checkpoint;
    if (version>=8) {
        const auto& extraction=table(locations,"extraction");
        const auto& ridge=table(locations,"ridge");
        keys(extraction,{"xz"});
        keys(ridge,{"xz"});
        c.extraction=point(extraction.get("xz"));
        c.supplyStart=point(ridge.get("xz"));
        require(glm::distance(c.supplyStart,c.checkpoint)>c.radius,"supply start inside field HQ");
    }
    c.church = text(church,"building");
    c.checkpointLabel = text(checkpoint,"label",32);
    c.cacheLabel = text(cache,"label",32);
    c.churchLabel = text(church,"label",32);
    const auto& routes = table(root,"route");
    keys(routes,{"home"});
    const auto& road = table(routes,"home");
    keys(road,{"from","to","vehicle","via"});
    expect(road,"from","cache");
    expect(road,"to","checkpoint");
    expect(road,"vehicle","japanese_kei_truck_1990s");
    c.vehicle = text(road,"vehicle");
    const auto* via = road["via"].as_array();
    require(via && !via->empty() && via->size() <= 256, "route waypoints");
    c.road.push_back(c.cache);
    for (const auto& node : *via) c.road.push_back(point(&node));
    c.road.push_back(c.checkpoint);
    const auto* missions = root["mission"].as_array();
    require(missions && missions->size() == c.missions.size(), "mission count");
    for (std::size_t i=0; i<c.missions.size(); ++i) {
        require((*missions)[i].is_table(),"mission table");
        c.missions[i].zombies.version = version >= 5 ? viewer::zombieRoutesVersion : viewer::namedZombieGroupsVersion;
        mission(c,*(*missions)[i].as_table(),i,version,path);
    }
    return c;
} catch (const std::exception& e) {
    throw std::runtime_error(path.string() + ": " + e.what());
}
}
