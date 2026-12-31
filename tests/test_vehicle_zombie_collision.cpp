#include "vehicle_zombie_collision.hpp"
#include "vehicle_player.hpp"
#include "zombie_layer.hpp"
#include "zombie_active_attack_fixture.hpp"
#include "zombie_movement.hpp"
#include "zombie_navigation.hpp"
#include "simulation_clock.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "interior_fixture.hpp"
#include <box3d/box3d.h>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model ground(bool wall) {
    viewer::Model model; model.materials.emplace_back();
    interior_fixture::quad(model,{-80,0,-80},{-80,0,80},{80,0,80},{80,0,-80},"terrain");
    if (wall) interior_fixture::quad(model,{-10,0,-2},{10,0,-2},{10,4,-2},{-10,4,-2},"building_walls",glm::mat4(1),true);
    interior_fixture::bounds(model); model.boundsMax.y=8; return model;
}
struct Fixture {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars;
    viewer::CollisionWorld world;
    viewer::PhysicsScene scene;
    viewer::ZombieLayer zombies;
    viewer::VehicleZombieCollision impacts;
    Fixture(bool wall=false,bool active=true,viewer::VehicleConfig config={},float yaw=0)
        : model(ground(wall)),cars(physics,{config}),world(model),scene(physics,world,model.boundsMin,model.boundsMax) {
        world.setVehicles(&cars); cars.add({0,.8f,0},yaw); if(active) cars.setDriven(0,true);
        zombies.assets.emplace_back(); zombies.attachPhysics(physics);
    }
    void add(glm::vec3 feet) {
        viewer::ZombieInstance z; z.restRoot=z.restTransform=z.transform=glm::translate(glm::mat4(1),feet);
        zombies.instances.push_back(z);
    }
    void tick(int frames) {
        for(int n=0;n<frames;++n) physics->step(1.f/60,[&](float step) {
            viewer::prepareVehicleScene(cars,scene); cars.beforeStep(step); impacts.capture(cars);
        },[&](float step) { impacts.resolve(cars,zombies,world,step,0); });
    }
    void move(glm::vec3 delta,glm::vec3 velocity) {
        auto pose=cars.pose(0); pose.chassis.center+=delta;
        for(auto& wheel:pose.wheels) wheel[3]+=glm::vec4(delta,0);
        cars.setPose(0,pose,velocity);
    }
};
void thresholdAndPublication() {
    for(float speed:{.6f,1.f,2.f,4.99f,5.f,5.1f}) {
        Fixture f; f.add({0,0,-2.12f}); f.zombies.rebuildSpatialIndex();
        f.impacts.capture(f.cars); f.move({0,0,-speed/60},{0,0,-speed});
        f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
        std::vector<std::size_t> ids;
        if (speed >= 2 && speed < 5) {
            const auto& z = f.zombies.instances[0];
            require(z.downed() && z.activeRagdoll && !z.ragdoll && !z.vehicleImpactRagdoll &&
                    !f.zombies.ragdollCount(), "A nonlethal car hit must start a living knockdown");
            require(f.cars.velocity(0).z > -speed, "A knockdown did not slow the car");
            const auto revision = z.attackRevision;
            f.impacts.capture(f.cars);
            f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
            require(z.attackRevision == revision, "Sustained bumper contact retriggered a standing collision");
        } else if(speed<5) {
            require(!f.zombies.instances[0].hasPhysicalPose() && f.zombies.instances[0].restRoot[3].z<-2.12f,
                    "A slow chassis impact must push the living zombie");
            require(!f.zombies.instances[0].vehicleImpactRagdoll, "A slow push must not mark a vehicle ragdoll");
            f.zombies.queryLivingNear(glm::vec3(f.zombies.instances[0].restRoot[3]),.01f,ids);
            require(ids==std::vector<std::size_t>{0},"Pushing left the spatial membership behind");
            require(f.cars.velocity(0).z>-speed,"A pushed zombie supplied no reaction impulse to the car");
        } else {
            require(f.zombies.ragdollCount()==1 && !f.zombies.instances[0].activeRagdoll,
                    "A fast chassis hit must create an ordinary loose ragdoll");
            require(f.zombies.instances[0].vehicleImpactRagdoll, "A car knockdown must retain its replication cause");
            f.zombies.queryLivingNear({0,0,-2.12f},3,ids);
            require(ids.empty(),"Car ragdoll remained in living collision queries");
            f.zombies.removeRagdoll(0);
            require(!f.zombies.instances[0].vehicleImpactRagdoll, "Retiring a car corpse retained its replication cause");
        }
    }
}
void carRecovery() {
    Fixture f;
    f.zombies.assets[0] = zombie_attack_fixture::humanoid();
    f.add({0,0,-2.12f});
    f.zombies.rebuildSpatialIndex();
    require(!viewer::zombieStandingFeet({0,.17f,0}, f.world), "Standing clearance ignored the chassis");
    f.impacts.capture(f.cars);
    f.move({0,0,-.04f},{0,0,-2.4f});
    f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
    const auto& z = f.zombies.instances[0];
    require(z.downed(), "Moderate car impact was not a knockdown");
    f.move({0,0,8},{});
    bool rising = false;
    for (int tick = 0; tick < 420; ++tick) {
        f.zombies.updateBehaviorForPlayers(1.f/60, {}, f.world, tick/60.);
        f.zombies.prepareAttackPhysics(f.scene);
        f.tick(1);
        f.zombies.synchronizePhysics();
        rising |= z.fallPhase == viewer::ZombieFallPhase::rising;
    }
    require(rising && !z.hasPhysicalPose() && !z.downed() && z.restRoot[3].z < -2.22f,
            "Car victim failed to get up at the landing site");
}

void closingSpeedAndSecondHit() {
    Fixture f;
    f.add({0,0,-2.12f});
    auto& z = f.zombies.instances[0];
    z.locomotionVelocity = {0,0,-2.5f};
    f.zombies.rebuildSpatialIndex();
    f.impacts.capture(f.cars);
    f.move({0,0,-.045f},{0,0,-2.7f});
    f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
    require(!z.hasPhysicalPose(), "A target moving with the car fell from a gentle relative contact");

    z.locomotionVelocity = {};
    f.impacts.capture(f.cars);
    f.move({0,0,-.08f},{0,0,-3.f});
    f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
    require(z.downed(), "A second, faster contact did not topple the survivor");
    const auto handle = z.ragdollHandle;
    f.impacts.capture(f.cars);
    f.move({0,0,-.55f},{0,0,-8.f});
    f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
    require(z.ragdoll && z.vehicleImpactRagdoll && !z.downed() && z.ragdollHandle == handle &&
            f.zombies.ragdollCount() == 1, "A lethal bumper follow-up missed or duplicated the fallen body");
}

void normalDrivingKnocksDown() {
    for (float direction : {-1.f,1.f}) {
        Fixture f; f.tick(120); f.add({0,0,-12*direction}); f.zombies.rebuildSpatialIndex();
        f.cars.drive(0,direction,0,false);
        for(int n=0;n<360 && !f.zombies.instances[0].ragdoll;++n) f.tick(1);
        require(f.zombies.ragdollCount()==1,"A normally accelerating car failed to ragdoll its victim");
    }
}
void reverseKeiTruck() {
    const auto type=viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "japanese_kei_truck_1990s.toml");
    for (float distance : {2.4f,12.f}) for (float x : {0.f,.55f}) {
        Fixture f(false,true,type);
        f.tick(120);
        f.add({x,0,distance});
        f.zombies.rebuildSpatialIndex();
        f.cars.drive(0,-1,0,false);
        for (int i=0;i<360 && !f.zombies.instances[0].hasPhysicalPose();++i) {
            f.tick(1);
            const auto body=f.cars.pose(0).chassis;
            const auto feet=glm::vec3(f.zombies.instances[0].restRoot[3]);
            const auto local=glm::conjugate(body.rotation)*(feet-body.center);
            if (!f.zombies.instances[0].hasPhysicalPose() && std::abs(local.x)<.69f)
                require(local.z>type.dimensions.z*.5f+.18f,"Kei truck backed through a living zombie");
        }
        require(f.zombies.instances[0].hasPhysicalPose() || f.zombies.instances[0].restRoot[3].z>distance+.1f,
                "Reversing kei truck produced no response");
    }
}
void fleetImpacts() {
    for (const auto& type : viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS)) {
        for (float direction : {-1.f,1.f}) {
            Fixture f(false,true,type);
            f.add({0,0,direction*(type.dimensions.z*.5f+.36f)});
            f.zombies.rebuildSpatialIndex();
            f.impacts.capture(f.cars);
            f.move({0,0,direction*.18f},{0,0,direction*10.8f});
            f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
            if (!f.zombies.instances[0].vehicleImpactRagdoll)
                throw std::runtime_error(type.id + " missed a moving bumper impact");
        }
    }
}
void raisedTruckBody() {
    Fixture f(false,true,viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "ural_4320.toml"));
    // Both feet are above the old lower chassis. Only the zombie in the
    // tailgate's path should be knocked down when the truck reverses.
    f.add({0,1.6f,4.05f});
    f.add({0,3.005f+.8f-viewer::vehiclePivotHeight,1.5f});
    f.zombies.rebuildSpatialIndex();
    f.impacts.capture(f.cars);
    f.move({0,0,.2f},{0,0,12});
    f.impacts.resolve(f.cars,f.zombies,f.world,1.f/60,0);
    require(f.zombies.instances[0].vehicleImpactRagdoll && !f.zombies.instances[1].ragdoll,
            "The raised gate should strike a zombie without sweeping a rider off the roof");
}
void sweptRotatedAndOccluded() {
    Fixture sweep; sweep.add({0,0,-3}); sweep.zombies.rebuildSpatialIndex();
    sweep.impacts.capture(sweep.cars); sweep.move({0,0,-7},{0,0,-20});
    sweep.impacts.resolve(sweep.cars,sweep.zombies,sweep.world,.1f,0);
    require(sweep.zombies.ragdollCount()==1,"Fast travel skipped a zombie between chassis poses");
    // The sweep covered seven metres in 0.1 s even though the final speed was only 20 m/s.
    require(sweep.cars.pose(0).damage.level(viewer::VehicleDamage::FrontLeft)==3,
            "An extreme swept hit must retain the pre-stop closing speed");
    Fixture ordinary;
    ordinary.add({0,0,-2.34f}); ordinary.zombies.rebuildSpatialIndex();
    ordinary.impacts.capture(ordinary.cars); ordinary.move({0,0,-.3f},{0,0,-18});
    ordinary.impacts.resolve(ordinary.cars,ordinary.zombies,ordinary.world,1.f/60,0);
    require(ordinary.cars.pose(0).damage.level(viewer::VehicleDamage::FrontLeft)==1,
            "A road-speed zombie impact should only scuff the bumper");
    viewer::VehicleConfig config; config.dimensions={2.4f,1.9f,5.8f};
    Fixture rotated(false,true,config,glm::half_pi<float>()); rotated.add({-3.22f,0,0}); rotated.zombies.rebuildSpatialIndex();
    rotated.impacts.capture(rotated.cars); rotated.move({-.08f,0,0},{-6,0,0});
    rotated.impacts.resolve(rotated.cars,rotated.zombies,rotated.world,1.f/60,0);
    require(rotated.zombies.ragdollCount()==1,"Scaled, turned cars used the old prototype collision dimensions");
    Fixture occluded(true); occluded.add({0,0,-2.25f}); occluded.zombies.rebuildSpatialIndex();
    occluded.impacts.capture(occluded.cars); occluded.move({0,0,-.2f},{0,0,-9});
    occluded.impacts.resolve(occluded.cars,occluded.zombies,occluded.world,1.f/60,0);
    require(!occluded.zombies.instances[0].ragdoll && occluded.zombies.instances[0].restRoot[3].z==-2.25f,
            "A wall did not shield a zombie from a nearby chassis");
}
void livingCrowdStaysKinematic() {
    Fixture f; f.tick(120);
    for(int n=0;n<2000;++n) f.add({float(n%40)-20,0,-4-float(n/40)});
    f.zombies.rebuildSpatialIndex();
    const auto before=b3World_GetCounters(f.physics->id()); f.tick(10);
    const auto after=b3World_GetCounters(f.physics->id());
    require(before.bodyCount==after.bodyCount && before.shapeCount==after.shapeCount && before.jointCount==after.jointCount,
            "Driving near a living crowd allocated experimental native zombie bodies");
    Fixture parked(false,false);
    for(int n=1;n<1000;++n) parked.cars.add({float(n%40)*4,1,float(n/40)*5});
    parked.add({0,0,-2.12f}); parked.zombies.rebuildSpatialIndex(); parked.tick(2);
    require(parked.cars.simulatedCars().empty() && parked.zombies.ragdollCount()==0 &&
            parked.zombies.instances[0].restRoot[3].z==-2.12f && b3World_GetCounters(parked.physics->id()).jointCount==0,
            "Parked fleets acquired wheel/zombie simulation or pushed stationary bystanders");
}
void scenarioKeepsNormalMovement() {
    Fixture f; f.add({8,0,0}); f.zombies.rebuildSpatialIndex();
    using namespace viewer::navmesh_path;
    auto mesh=Mesh({{-70,-70},{70,-70},{70,70},{-70,70}},{{0,4}},
                   {{0,noPolygon},{1,noPolygon},{2,noPolygon},{3,noPolygon}});
    f.zombies.enableNavigation(std::make_unique<viewer::ZombieNavigation>(std::move(mesh),1));
    f.zombies.setScenarioRoutes({glm::vec3{8,0,-4}}); f.zombies.setPerceptionEnabled(false);
    const auto before=b3World_GetCounters(f.physics->id()).bodyCount;
    for(int n=0;n<120;++n) {
        viewer::SimulationClock::instance().advance(1.f/60);
        f.zombies.updateBehavior(1.f/60,{{10000,0,10000}},f.world,0);
    }
    require(f.zombies.instances[0].restRoot[3].z<-2 && f.zombies.instances[0].walkSeconds>.5 &&
            before==b3World_GetCounters(f.physics->id()).bodyCount,
            "Nearby cars replaced normal scenario navigation with native capsule motors");
}
}
int main() {
    try {
        thresholdAndPublication(); carRecovery(); closingSpeedAndSecondHit(); normalDrivingKnocksDown(); reverseKeiTruck(); fleetImpacts(); raisedTruckBody(); sweptRotatedAndOccluded();
        livingCrowdStaysKinematic(); scenarioKeepsNormalMovement();
        std::cout<<"Restored swept vehicle/zombie contacts passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
