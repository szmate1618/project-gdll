#include "campaign_config.hpp"
#include "protocol.hpp"
#include "resources.hpp"
#include "zombie_scenario_parse.hpp"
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
CampaignGroup group(viewer::ZombieHordeConfig horde, const Table& r, std::size_t mission) {
    CampaignGroup g{};
    g.count = {horde.count, count(r,"extra_per_survivor",0), count(r,"cap")};
    require(g.count.solo <= g.count.cap && horde.spawn && horde.spawnDensity.empty() &&
            horde.destinationDensity.empty(), horde.name);
    const auto on = text(r,"on");
    if (on == "deploy") {
        keys(r,{"on","extra_per_survivor","cap"});
        g.event = CampaignEvent::Deploy;
    } else {
        g.cue = text(r,"cue");
        if (on == "approach_entered") {
            keys(r,{"on","extra_per_survivor","cap","cue","center","radius_m"});
            g.event = CampaignEvent::Approach;
            g.center = point(r.get("center"));
            g.radius = positive(r,"radius_m");
        } else if (mission == 1 && on == "first_ignition") {
            keys(r,{"on","extra_per_survivor","cap","cue"});
            g.event = CampaignEvent::Ignition;
        } else if (mission == 2 && on == "decoy_or_first_entry") {
            keys(r,{"on","extra_per_survivor","cap","cue","decoy_destination"});
            g.event = CampaignEvent::Reserve;
            g.diversion = bounds(r,"decoy_destination");
        } else throw std::runtime_error("Unknown release event for this mission: " + on);
    }
    const bool travel = g.event != CampaignEvent::Deploy;
    require((horde.movement == viewer::ZombieScenarioMovement::travel) == travel &&
            horde.destination.has_value() == travel, "movement for " + horde.name);
    g.horde = std::move(horde);
    return g;
}
void mission(CampaignConfig& c, const Table& t, std::size_t i, const std::filesystem::path& path) {
    auto& m = c.missions[i];
    constexpr const char* ids[] = {"escape","supply","basilica"};
    expect(t,"id",ids[i]);
    m.id = ids[i];
    m.title = text(t,"title");
    m.briefing = text(t,"briefing",480);
    expect(t,"finish","checkpoint");
    if (i) {
        expect(t,"start","checkpoint");
        expect(t,"target",i == 1 ? "cache" : "basilica");
    }
    std::size_t required = 0;
    if (i == 0) {
        keys(t,{"id","title","briefing","finish","houses","zombies","release"});
        const auto& h = table(t,"houses");
        keys(h,{"bounds","max_separation_m","interior_per_house","safe_room","min_enemy_distance_m","starting_item"});
        c.houses = bounds(h,"bounds");
        c.separation = positive(h,"max_separation_m");
        c.perHouse = count(h,"interior_per_house");
        c.enemyDistance = positive(h,"min_enemy_distance_m");
        require(h["safe_room"].value_exact<bool>() == true, "safe_room");
        expect(h,"starting_item","hunting_knife");
        required = maxPlayers * c.perHouse;
    } else if (i == 1) {
        keys(t,{"id","title","briefing","start","target","finish","truck","zombies","release"});
        const auto& truck = table(t,"truck");
        keys(truck,{"route","cargo_layout","charge_seconds","reward_flag"});
        expect(truck,"route","home");
        expect(truck,"cargo_layout","three_racks");
        expect(truck,"reward_flag","decoy_charged");
        c.chargeSeconds = positive(truck,"charge_seconds");
    } else {
        keys(t,{"id","title","briefing","start","target","finish","sanctuary","zombies","release"});
        const auto& s = table(t,"sanctuary");
        keys(s,{"reverse_route","kit","garrison_solo","garrison_extra_per_survivor","garrison_cap",
                "last_seen_threshold","last_seen_delay_seconds","bonus_flag","decoy_xz"});
        expect(s,"reverse_route","home");
        expect(s,"kit","standard_basilica");
        expect(s,"bonus_flag","decoy_charged");
        c.garrison = {count(s,"garrison_solo"), count(s,"garrison_extra_per_survivor",0), count(s,"garrison_cap")};
        require(c.garrison.solo <= c.garrison.cap, "garrison cap");
        c.searchThreshold = count(s,"last_seen_threshold",1,3);
        c.searchDelay = positive(s,"last_seen_delay_seconds");
        c.decoy = point(s.get("decoy_xz"));
        required = c.garrison.cap;
    }
    const auto& releases = table(t,"release");
    auto hordes = viewer::parseZombieHordes(table(t,"zombies"),path,6);
    require(hordes.size() == releases.size(), "release count");
    for (auto& horde : hordes) {
        const auto& r = table(releases,horde.name);
        m.groups.push_back(group(std::move(horde),r,i));
        required += m.groups.back().count.cap;
    }
    require(required <= c.slots,"actor budget for " + m.id);
}
}

std::size_t CampaignCount::forTeam(std::size_t deployed) const {
    return std::min(cap,solo + (deployed-1)*extra);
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
    const auto root = toml::parse_file(path.string());
    keys(root,{"schema","version","id","title","level","defaults","location","route","mission"});
    expect(root,"schema","godollo.campaign");
    require(count(root,"version") == 1, "version");
    expect(root,"id","mariabesnyo");
    c.title = text(root,"title",48);
    c.level = text(root,"level");
    require(c.level == "mariabesnyo/mariabesnyo.glb","level");
    const auto& d = table(root,"defaults");
    keys(d,{"actor_slots","retry_layout","extraction_radius_m","extraction_height_m","min_hostile_spawn_from_checkpoint_m"});
    c.slots = count(d,"actor_slots");
    expect(d,"retry_layout","same");
    c.radius = positive(d,"extraction_radius_m");
    c.height = positive(d,"extraction_height_m");
    c.safeDistance = positive(d,"min_hostile_spawn_from_checkpoint_m");
    require(c.radius <= 10000 && c.safeDistance >= c.radius,"checkpoint clearance");
    const auto& locations = table(root,"location");
    keys(locations,{"checkpoint","cache","basilica"});
    const auto& checkpoint = table(locations,"checkpoint");
    const auto& cache = table(locations,"cache");
    const auto& church = table(locations,"basilica");
    keys(checkpoint,{"xz","label"});
    keys(cache,{"xz","label"});
    keys(church,{"building","label"});
    c.checkpoint = point(checkpoint.get("xz"));
    c.cache = point(cache.get("xz"));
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
        mission(c,*(*missions)[i].as_table(),i,path);
    }
    return c;
} catch (const std::exception& e) {
    throw std::runtime_error(path.string() + ": " + e.what());
}
}
