#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "simulation_clock.hpp"
#include "vehicle_layer.hpp"
#include "zombie_active_attack_fixture.hpp"
#include "zombie_melee_attack.hpp"

#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace viewer;
using Part = VehiclePart;
using glm::vec3;
constexpr float dt = 1.f/60;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Model street() {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-10,0,-10}, {-10,0,10}, {10,0,10}, {10,0,-10}, "terrain");
    interior_fixture::bounds(model);
    return model;
}

struct Encounter {
    Model model = street();
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    VehicleLayer cars;
    CollisionWorld world{model};
    PhysicsScene scene{physics,world,model.boundsMin,model.boundsMax};
    ZombieLayer zombies;
    ZombiePlayer driver{{},1.7f,1.8f,7};
    int hits = 0;

    explicit Encounter(const VehicleConfig& car) : cars(physics,{car}) {
        SimulationClock::instance().reset();
        cars.add({0,vehiclePivotHeight,0});
        cars.setCabinOccupied(0,true);
        world.setVehicles(&cars);
        driver.feet = car.seats.front().eyePosition + vec3(0,vehiclePivotHeight-driver.eyeHeight,0);
        driver.cabinCar = 0;
    }

    void approach(const std::vector<vec3>& starts, const std::filesystem::path& asset = {}) {
        std::vector<glm::mat4> placements;
        for (auto feet : starts) {
            const auto delta = driver.feet-feet;
            placements.push_back(glm::rotate(glm::translate(glm::mat4(1),feet), std::atan2(delta.x,delta.z), vec3(0,1,0)));
        }
        if (asset.empty()) {
            zombies.assets.push_back(zombie_attack_fixture::humanoid());
            for (auto root : placements) {
                auto& z = zombies.instances.emplace_back();
                z.transform = z.restTransform = z.restRoot = root;
            }
        } else {
            zombies = loadZombieLayer(asset,placements);
            zombies.releaseAnimationVertices();
        }
        zombies.attachPhysics(physics);
        zombies.setPerceptionEnabled(true);
        zombies.rebuildSpatialIndex();
        for (std::size_t id = 0; id < starts.size(); ++id) {
            auto& b = zombies.behaviors.create(id,0,starts[id]);
            b.state = ZombieState::chasing;
            b.target = driver.feet;
            b.targetPlayer = driver.id;
            b.awareness.level = 100;
        }
    }

    void step() {
        auto& clock = SimulationClock::instance();
        clock.advance(1./60);
        zombies.updateBehaviorForPlayers(dt,{driver},world,clock.seconds());
        for (const auto& hit : zombies.attackHits()) {
            require(hit.player == driver.id && hit.damage == zombieBaseAttackDamage, "Unexpected window swing damage");
            ++hits;
        }
        zombies.prepareAttackPhysics(scene);
        physics->step(dt);
        zombies.synchronizePhysics();
    }
};

void physicalStrikes(const VehicleConfig& sedan) {
    Encounter e(sedan);
    e.approach({{-3,0,e.driver.feet.z}});
    const auto& z = e.zombies.instances.front();
    int brokenAt = 0;
    for (int tick = 0; tick < 900; ++tick) {
        e.step();
        if (!brokenAt && e.cars.panels(0).brokenPane(Part::LeftGlass)) {
            brokenAt = int(z.attackRevision);
            require(brokenAt >= 3 && !e.hits, "One swing counted twice or broke through and injured the driver");
        }
    }
    require(brokenAt && z.attackRevision > unsigned(brokenAt), "Physical swipes must break glass and then continue");
    require(!e.hits, "A short swipe must not receive automatic damage through an opening");
}

void crowdAndDeparture(const VehicleConfig& truck) {
    Encounter e(truck);
    e.approach({{-3,0,-.8f},{-2,0,-2.5f},{0,0,-4},{2,0,-3}});
    std::set<Part> windows;
    for (int tick = 0; tick < 240; ++tick) {
        e.step();
        for (const auto& b : e.zombies.behaviors.entries())
            if (b.lunge.targetsWindow) windows.insert(b.vehicle.window);
    }
    require(windows.size() >= 3 && windows.count(Part::LeftGlass), "Crowd failed to spread to reachable windows");
    require(!windows.count(Part::BackLeft) && !windows.count(Part::BackRight), "Reach crossed the truck bed");
    auto pose = e.cars.pose(0);
    e.driver.velocity = {0,0,-2};
    for (int tick = 0; tick < 120; ++tick) {
        pose.chassis.center += e.driver.velocity*dt;
        e.driver.feet += e.driver.velocity*dt;
        e.cars.setPose(0,pose,e.driver.velocity);
        e.step();
    }
    bool followed = false;
    for (const auto& b : e.zombies.behaviors.entries()) {
        require(b.vehicle.window == Part::None && !b.lunge.targetsWindow, "Departing truck retained a window attacker");
        followed |= e.zombies.instances[b.zombie].locomotionVelocity.z < -.5f;
    }
    require(followed, "Nobody followed the moving truck");
}

void panelWear(const VehicleConfig& truck) {
    Encounter e(truck);
    auto& cars = e.cars;
    const auto start = cars.pose(0);
    for (int i = 0; i < 2; ++i) {
        require(!cars.strikePane(0,Part::LeftGlass) && !cars.strikePane(0,Part::RightGlass),
                "Different windows shared a damage counter");
    }
    require(cars.strikePane(0,Part::LeftGlass) && !cars.panels(0).brokenPane(Part::RightGlass),
            "The third hit must only break the struck pane");
    cars.resetParked(0,start);
    require(!cars.strikePane(0,Part::RightGlass) && !cars.panels(0).broken, "Restart retained pane wear");
}

void preparedSwings(const VehicleConfig& truck, const std::filesystem::path& asset) {
    enum class Window { closed, broken, lowered, raiseDuringWindup };
    for (auto window : {Window::closed,Window::broken,Window::lowered,Window::raiseDuringWindup}) {
        Encounter e(truck);
        const bool protectedByGlass = window == Window::closed || window == Window::raiseDuringWindup;
        if (window == Window::broken) e.cars.breakPane(0,Part::LeftGlass);
        if (window == Window::lowered || window == Window::raiseDuringWindup)
            e.cars.movePanel(0,Part::LeftGlass,255);
        e.approach({{-3,0,e.driver.feet.z}},asset);
        const auto& z = e.zombies.instances.front();
        unsigned brokenAt = 0;
        bool raised = false;
        for (int tick = 0; tick < 900 && !e.hits; ++tick) {
            e.step();
            if (window == Window::raiseDuringWindup && z.attackClip && !raised) {
                e.cars.movePanel(0,Part::LeftGlass,0);
                raised = true;
            }
            if (!protectedByGlass) continue;
            if (!brokenAt && e.cars.panels(0).brokenPane(Part::LeftGlass)) brokenAt = z.attackRevision;
            if (!brokenAt || brokenAt == z.attackRevision)
                require(!e.hits, "Intact glass or the breaking blow failed to protect the driver");
        }
        if (protectedByGlass) require(brokenAt >= 3, "Glass shattered without repeated impacts");
        if (window == Window::lowered) require(!e.cars.panels(0).broken, "A lowered pane had to shatter before an open swing");
        require(e.hits && z.attackRevision > brokenAt, "The existing swing could not hit through a clear window");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::filesystem::path vehicles = argv[1];
        const auto truck = viewer::loadVehicleConfig(vehicles/"japanese_kei_truck_1990s.toml");
        if (argc > 2) preparedSwings(truck,argv[2]);
        else {
            panelWear(truck);
            physicalStrikes(viewer::loadVehicleConfig(vehicles/"toyota_corolla_1999.toml"));
            crowdAndDeparture(truck);
        }
        std::cout << "Zombie vehicle attacks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
