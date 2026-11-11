#include "race_scenario_generator.hpp"
#include "zombie_scenario_config.hpp"
#include "collision_world.hpp"
#include "model.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Function> void rejects(Function function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void rectangle(viewer::Model& model, const char* name, float x0, float z0, float x1, float z1, float y) {
    viewer::Primitive mesh;
    for (const glm::vec3 p : {glm::vec3{x0,y,z0},{x0,y,z1},{x1,y,z1},{x1,y,z0}}) {
        viewer::Vertex vertex; vertex.position = p; vertex.normal = {0,1,0}; mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,1,2,0,2,3};
    model.draws.push_back({model.primitives.size(),glm::mat4(1),name}); model.primitives.push_back(std::move(mesh));
}
viewer::Model fixture() {
    viewer::Model model;
    rectangle(model,"terrain",-20,-20,220,220,0);
    rectangle(model,"roads_asphalt",0,0,200,12,.01f);
    rectangle(model,"roads_asphalt",0,188,200,200,.01f);
    rectangle(model,"roads_asphalt",0,0,12,200,.01f);
    rectangle(model,"roads_asphalt",188,0,200,200,.01f);
    model.boundsMin = {-20,0,-20}; model.boundsMax = {220,.01f,220};
    return model;
}
std::string serialize(const viewer::RaceScenarioConfig& race, std::uint32_t seed) {
    std::ostringstream output; output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "version = 7\nseed = " << seed << "\nlevel = '" << race.level.generic_string() << "'\n\n[race]\nvehicle = '" << race.vehicle
           << "'\nlaps = " << race.laps << "\n";
    const auto gate = [&](const viewer::RaceGate& value) { output << "[[" << value.a.x << ',' << value.a.y << "],[" << value.b.x << ',' << value.b.y << "]]"; };
    output << "start_finish = "; gate(race.startFinish); output << "\ncheckpoints = [\n";
    for (const auto& checkpoint : race.checkpoints) { output << "  "; gate(checkpoint); output << ",\n"; }
    output << "]\n";
    for (const auto& start : race.starts) output << "\n[[race.starts]]\nposition = [" << start.position.x << ',' << start.position.y << "]\nyaw = " << start.yawDegrees << "\n";
    return output.str();
}
void parsing(const viewer::RaceScenarioConfig& race) {
    const auto directory = std::filesystem::temp_directory_path() / ("race-config-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(path,ignored); } } cleanup{directory};
    const auto path = directory/"scenario.toml";
    const auto load = [&](const std::string& content) { std::ofstream(path) << content; return viewer::loadZombieScenarioConfig(path); };
    const auto content = serialize(race,42);
    const auto config = load(content);
    require(config.race && config.count() == 0 && config.dogCount() == 0 && config.seed == 42,
            "A race without ambient actors must preserve its race and seed");
    require(config.race->level == race.level && config.race->vehicle == race.vehicle && config.race->starts.size() == 8 &&
            config.race->checkpoints.size() == race.checkpoints.size(), "Race parsing lost level, vehicle or course geometry");
    const auto populated = load(content+"\n[zombies.trackside]\ncount=5\n[dogs.yards]\ncount=2\n");
    require(populated.count() == 5 && populated.dogCount() == 2 && populated.race,
            "Races must reuse ordinary zombie and dog population settings");
    rejects([&] { load("version=7\n"); }, "A normal empty scenario was accepted");
    rejects([&] { load("version=7\nlevel='output/map.glb'\n[zombies.one]\ncount=1\n"); }, "A level without a race was accepted");
    auto old = content; old.replace(old.find("version = 7"),11,"version = 6");
    rejects([&] { load(old); }, "Old scenario versions must reject racing fields");
    const auto invalid = [&](viewer::RaceScenarioConfig value, const char* message) {
        rejects([&] { viewer::validateRaceScenarioConfig(value); },message);
    };
    auto bad = race; bad.level = "../map.glb"; invalid(bad,"Parent-relative race levels were accepted");
    bad = race; bad.level = "/tmp/map.glb"; invalid(bad,"Absolute race levels were accepted");
    for (const auto& level : {std::string("./output/test.glb"),std::string("output/./test.glb"),std::string(237,'x')+".glb"}) {
        bad = race; bad.level = level; invalid(bad,"Race level validation disagrees with portable session keys");
        auto malformed = content;
        const auto original = race.level.generic_string();
        malformed.replace(malformed.find(original),original.size(),level);
        rejects([&] { load(malformed); }, "The race parser accepted a level rejected by session negotiation");
    }
    bad = race; bad.vehicle = "../car"; invalid(bad,"A vehicle path was accepted as an ID");
    bad = race; bad.laps = 0; invalid(bad,"Zero laps were accepted");
    bad = race; bad.laps = 1001; invalid(bad,"Unbounded laps were accepted");
    bad = race; bad.startFinish.b = bad.startFinish.a; invalid(bad,"A degenerate finish line was accepted");
    bad = race; bad.checkpoints.clear(); invalid(bad,"A course without checkpoints was accepted");
    bad = race; bad.starts.clear(); invalid(bad,"A course without start positions was accepted");
    bad = race; bad.starts.push_back(bad.starts.front()); invalid(bad,"A course exceeding player capacity was accepted");
    bad = race; bad.starts.front().yawDegrees = std::numeric_limits<float>::quiet_NaN(); invalid(bad,"Nonfinite start orientations were accepted");
    auto unknown = content; unknown.insert(unknown.find("[race]")+7,"unknown = true\n");
    rejects([&] { load(unknown); }, "Unknown race settings were accepted");
}
}

int main(int argc, char** argv) {
    try {
        const auto model = fixture(); const viewer::CollisionWorld collision(model);
        viewer::RaceGenerationOptions options; options.level = "output/test.glb";
        const auto first = viewer::generateRaceScenario(model,collision,options);
        const auto second = viewer::generateRaceScenario(model,collision,options);
        require(serialize(first,options.seed) == serialize(second,options.seed), "A race seed must reproduce the exact course");
        options.seed = 43;
        require(serialize(first,42) != serialize(viewer::generateRaceScenario(model,collision,options),42), "Different seeds must select different road circuits");
        require(first.starts.size() == 8 && first.checkpoints.size() >= 3, "Generated courses need all starts and ordered checkpoints");
        const auto finishEdge = first.startFinish.b-first.startFinish.a;
        const auto startOffset = first.starts.front().position-first.startFinish.a;
        require(finishEdge.x*startOffset.y-finishEdge.y*startOffset.x < 0,
                "The leading car must approach the finish from its negative side");
        const float yaw = glm::radians(first.starts.front().yawDegrees);
        require(finishEdge.x*std::sin(yaw)-finishEdge.y*std::cos(yaw) > 0,
                "The starting heading must cross the finish in its forward direction");
        parsing(first);
        auto noRoads = model; noRoads.draws.resize(1); const viewer::CollisionWorld empty(noRoads);
        rejects([&] { viewer::generateRaceScenario(noRoads,empty,options); }, "Maps without road circuits must fail generation");
        auto blocked = model; rectangle(blocked,"building_roof",-20,-20,220,220,.5f);
        const viewer::CollisionWorld obstructed(blocked);
        rejects([&] { viewer::generateRaceScenario(blocked,obstructed,options); }, "Road geometry must not bypass static obstacle clearance");
        auto transformed = model;
        for (auto& draw : transformed.draws) draw.transform = glm::translate(glm::mat4(1),{330,7,-500});
        transformed.boundsMin += glm::vec3(330,7,-500); transformed.boundsMax += glm::vec3(330,7,-500);
        const viewer::CollisionWorld shifted(transformed);
        const auto shiftedRace = viewer::generateRaceScenario(transformed,shifted,options);
        for (const auto& start : shiftedRace.starts)
            require(start.position.x >= 330 && start.position.x <= 530 && start.position.y >= -500 && start.position.y <= -300,
                    "Generated starts must apply the road node transform exactly once");
        if (argc > 1) {
            const auto actual = viewer::loadModel(argv[1]); const viewer::CollisionWorld world(actual);
            options.level = argv[1]; options.seed = 42;
            if (argc > 3) options.vehicle = viewer::loadVehicleConfig(argv[3]);
            const auto generated = viewer::generateRaceScenario(actual,world,options);
            if (argc > 2) { std::ofstream output(argv[2]); output << serialize(generated,options.seed); require(bool(output),"Cannot write generated course capture"); }
            std::cout << "Actual-map course: " << generated.checkpoints.size() << " checkpoints, " << generated.starts.size() << " starts\n";
        }
        std::cout << "Race parsing, validation, deterministic road circuits and unsuitable-map rejection passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
