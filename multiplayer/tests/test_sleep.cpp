#include "starting_items.hpp"
#include "server/world.hpp"
#include "client/snapshots.hpp"
#include "sleep_plan.hpp"
#include "simulation_clock.hpp"
#include "inventory_state.hpp"
#include "zombie_navigation.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) {
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "Invalid sleep message accepted");
}
void calendar() {
    using namespace viewer;
    require(sleepDurationLabel(30) == "00:30" && sleepDurationLabel(720) == "12:00", "Duration formatting");
    for (const int minutes : {0, 1, 29, 31, 719, 721, 1440})
        require(!validSleepDuration(minutes), "Invalid sleep duration allowed");
    const DayNightCycle cycle{23.5, 1200};
    const auto start = gameCalendarTime(cycle, 0), midnight = gameCalendarTime(cycle, 25), next = gameCalendarTime(cycle, 0, 60);
    require(start.day == 1 && start.clock == "23:30", "Calendar start does not match world time");
    require(midnight.day == 2 && midnight.clock == "00:00", "Calendar midnight rollover");
    require(next.day == 2 && next.clock == "00:30", "Wake preview rollover");
    const auto later = gameCalendarTime(cycle, 2425);
    require(later.day == 4 && later.clock == "00:00", "Calendar lost complete days");
    require(gameCalendarTime({17, 0}, 36000).clock == "17:00", "Frozen clock advanced");
}
void planning() {
    using namespace viewer;
    SleepPlan plan; plan.join(1); plan.join(2); plan.join(2);
    require(plan.state().participants.size() == 2, "Duplicate participant");
    require(!plan.apply(3, {SleepActionKind::Suggest, 0, 30}), "Unknown player proposed sleep");
    require(!plan.apply(1, {SleepActionKind::Suggest, 0, 45}), "Non-half-hour suggestion");
    require(plan.apply(1, {SleepActionKind::Suggest, 0, 480}), "Cannot suggest sleep");
    require(!plan.state().ready() && plan.state().response(1) == SleepResponse::Accept, "Proposer must accept their suggestion");
    require(plan.apply(2, {SleepActionKind::Guard, 1, 30}) && plan.state().ready(), "Guard did not count as an answer");
    require(plan.apply(2, {SleepActionKind::Suggest, 1, 720}), "Cannot counterpropose");
    require(plan.state().response(1) == SleepResponse::Pending && !plan.state().ready(), "Counterproposal retained consent");
    require(!plan.apply(1, {SleepActionKind::Accept, 1, 480}), "Stale accept approved a new duration");
    require(!plan.apply(1, {SleepActionKind::Suggest, 1, 30}), "Stale suggestion overwrote latest plan");
    plan.apply(1, {SleepActionKind::Accept, 2, 30});
    plan.join(3); require(!plan.state().ready(), "Joining player silently accepted");
    plan.leave(3); require(plan.state().ready(), "Departed player blocked agreement");
    plan.apply(2, {SleepActionKind::Guard, 2, 30});
    plan.apply(1, {SleepActionKind::Guard, 2, 30});
    require(!plan.state().ready(), "All guards produced a sleep agreement");
    plan.leave(2); require(!plan.state().proposer && plan.state().revision == 3, "Departing proposer left an orphan proposal");
}
void changingPlans() {
    using namespace viewer;
    using Action = SleepActionKind;
    SleepPlan plan;
    plan.join(1); plan.join(2);
    require(plan.apply(1, {Action::Suggest, 0, 60}), "Initial sleep proposal failed");
    const auto revision = plan.state().revision;
    require(!plan.apply(2, {static_cast<Action>(255), revision}) && !plan.state().ready(),
            "An unknown response counted as agreement");
    require(plan.apply(2, {Action::Accept, revision}) && plan.apply(2, {Action::Cancel, revision}) &&
            plan.state().proposer == 1 && !plan.state().ready() &&
            plan.state().response(2) == SleepResponse::Pending, "Withdrawing a vote cancelled the whole proposal");
    require(plan.apply(1, {Action::Cancel, revision}) && !plan.state().proposer &&
            !plan.apply(2, {Action::Accept, revision}), "Proposer cancellation left a valid vote");

    require(plan.apply(1, {Action::Suggest, plan.state().revision, 120}), "Could not propose a new duration");
    const auto active = plan.state().revision;
    require(plan.apply(2, {Action::Accept, active}) && plan.begin(10, {12, 1200}), "Could not start sleep");
    require(!plan.apply(1, {Action::Suggest, active, 30}, 11) &&
            plan.apply(1, {Action::Guard, active}, 12) && plan.state().guarding(1) &&
            plan.state().asleep(2) && plan.state().endsAt == 110, "Changing watch altered the sleep deadline");
    require(plan.apply(2, {Action::Guard, active}, 14) && !plan.state().sleeping &&
            plan.state().wakeReason == SleepWakeReason::Cancelled && plan.state().endedAt == 14 &&
            plan.state().rate() == 1 && !plan.state().proposer, "All guards left sleep running");
    require(plan.apply(1, {Action::Suggest, plan.state().revision, 30}), "Could not propose sleep again");
    const auto retry = plan.state().revision;
    require(plan.apply(2, {Action::Guard, retry}) && plan.begin(20, {12, 1200}) &&
            !plan.apply(2, {Action::Cancel, active}, 21) && plan.state().sleeping &&
            plan.apply(2, {Action::Cancel, retry}, 22) && !plan.state().sleeping && plan.state().endedAt == 22,
            "A guard must be able to cancel only the current sleep session");
}
void lifecycle() {
    using namespace viewer;
    SleepPlan plan; plan.join(1); plan.join(2);
    plan.apply(1, {SleepActionKind::Suggest, 0, 480});
    require(!plan.begin(10, {12,1200}), "Sleep began before the group answered");
    plan.apply(2, {SleepActionKind::Guard, 1, 30});
    require(plan.begin(10, {12,1200}) && plan.state().asleep(1) && plan.state().guarding(2) &&
        plan.state().inSleepSession(2) && plan.state().rate() == 30,
        "Automatic watch must suspend guard controls while allowing accelerated sleep");
    require(plan.state().endsAt == 410, "Eight game hours must equal 400 simulation seconds on the default clock");
    plan.apply(2, {SleepActionKind::Accept,1,30},20);
    require(plan.state().rate() == 30, "The last guard joining sleep must permit acceleration");
    require(plan.update(409.9).empty() && plan.state().sleeping, "Sleep ended before the deadline");
    const auto completed = plan.update(410);
    require(completed.size() == 2 && completed[0].player == 1 && completed[1].player == 2 &&
            completed[0].replenish && !completed[0].treatInjuries && plan.update(411).empty(),
        "Each opted-in sleeper, including a former guard, should replenish exactly once");
    require(!plan.state().sleeping && plan.state().rate() == 1 && plan.state().wakeReason == SleepWakeReason::Rested,
        "Completed sleep did not restore normal time");
    require(!plan.begin(411,{12,1200}), "Completed sleep automatically restarted");
    plan.apply(1,{SleepActionKind::Suggest,plan.state().revision,30});
    plan.apply(2,{SleepActionKind::Accept,plan.state().revision,30});
    require(!plan.begin(500,{12,0}), "Frozen calendar entered an endless sleep");
    plan.begin(500,{12,1200}); plan.join(3,501);
    require(plan.update(530).empty(), "Interrupted sleep triggered replenishment");
    require(!plan.state().sleeping && plan.state().rate() == 1 && plan.state().wakeReason == SleepWakeReason::PlayerJoined,
        "Joining a session did not end acceleration with an arrival reason");
    plan.apply(1,{SleepActionKind::Suggest,plan.state().revision,30});
    plan.apply(2,{SleepActionKind::Accept,plan.state().revision,30});
    plan.apply(3,{SleepActionKind::Accept,plan.state().revision,30});
    require(plan.begin(502,{12,1200}), "Cannot restart sleep after arrival");
    plan.leave(3,503);
    require(!plan.state().sleeping && plan.state().rate() == 1 && plan.state().wakeReason == SleepWakeReason::PlayerLeft,
        "Leaving a session did not end acceleration with a departure reason");
    FPSController player; auto movement = player.movementState();
    movement.feet = {4,0,8}; movement.exertion.strain = 1; movement.exertion.stamina = .1f;
    player.restoreMovement(movement);
    player.restSleeping(400);
    require(player.feet() == movement.feet && std::abs(player.exertion().strain - .5f) < .0001f &&
        std::abs(player.exertion().stamina - .9f) < .0001f,
        "Eight hours of sleep must recover 50 percentage points of strain without moving the player");
    player.restoreMovement(movement); player.standGuard(400);
    require(player.feet() == movement.feet && std::abs(player.exertion().strain - .75f) < .0001f,
        "Automatic watch must recover strain at the ordinary awake rate without moving the guard");
    plan.apply(1,{SleepActionKind::Suggest,plan.state().revision,30});
    plan.apply(2,{SleepActionKind::Guard,plan.state().revision,30});
    require(plan.begin(504,{12,1200}), "Cannot start another guarded sleep");
    plan.guardSpotted({1,"Sleeper",1,{0,1.7f,-75}},505);
    require(plan.state().sleeping, "A sleeping player spoofed a guard sighting");
    plan.guardSpotted({2,"Bandi",1,{0,1.7f,-75}},505);
    require(!plan.state().sleeping && plan.state().rate() == 1 &&
        plan.state().wakeReason == SleepWakeReason::GuardSpotted && plan.state().guardAlert.name == "Bandi",
        "Guard sighting must wake the entire group and preserve the named alert");
}
void wire() {
    using namespace multiplayer;
    const Hello hello{std::string(64,'a'), "Bandi"};
    auto handshake = encode(hello);
    require(std::get<Hello>(decode(handshake.data(),handshake.size())).characterName == "Bandi", "Character name missing from handshake");
    rejects([&] { encode(Hello{hello.fingerprint,std::string(33,'a')}); });
    rejects([&] { encode(Hello{hello.fingerprint,"Bandi\nspoof"}); });
    Command command; command.sequence = 1;
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest, 42, 720, false, true};
    auto bytes = encode(Commands{{command}});
    const auto copy = std::get<Commands>(decode(bytes.data(), bytes.size())).commands.front().sleepAction;
    require(copy && !copy->replenish && copy->treatInjuries && copy->revision == 42 &&
            copy->minutes == 720 && copy->kind == viewer::SleepActionKind::Suggest,
        "Sleep action roundtrip");
    command.sleepAction->minutes = 15; rejects([&] { encode(Commands{{command}}); });
    command.sleepAction->minutes = 30; command.sleepAction->kind = static_cast<viewer::SleepActionKind>(9);
    rejects([&] { encode(Commands{{command}}); });
    Snapshot snapshot; snapshot.tick = 100;
    snapshot.sleepPlan = {43, 1, 480, {{1, viewer::SleepResponse::Accept, false, true}, {2, viewer::SleepResponse::Guard}}};
    bytes = encode(snapshot);
    const auto restored = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    require(restored.sleepPlan.ready() && restored.sleepPlan.response(2) == viewer::SleepResponse::Guard &&
            restored.sleepPlan.participants[0].treatInjuries && !restored.sleepPlan.participants[0].replenish &&
            !restored.sleepPlan.participants[1].treatInjuries,
        "Sleep snapshot roundtrip");
    for (const auto reason : {viewer::SleepWakeReason::PlayerJoined, viewer::SleepWakeReason::PlayerLeft}) {
        snapshot.sleepPlan.wakeReason = reason;
        bytes = encode(snapshot);
        require(std::get<Snapshot>(decode(bytes.data(), bytes.size())).sleepPlan.wakeReason == reason,
            "Arrival/departure wake reason lost in transit");
    }
    snapshot.sleepPlan.wakeReason = viewer::SleepWakeReason::GuardSpotted;
    snapshot.sleepPlan.guardAlert = {2,"Bandi",1,{28,1.7f,-70}};
    bytes = encode(snapshot);
    const auto alert = std::get<Snapshot>(decode(bytes.data(),bytes.size())).sleepPlan.guardAlert;
    require(alert.guard == 2 && alert.name == "Bandi" && alert.bearing == 1 && alert.target == glm::vec3(28,1.7f,-70),
        "Named directional guard alert lost in transit");
    snapshot.sleepPlan.guardAlert.bearing = 16; rejects([&] { encode(snapshot); });
    snapshot.sleepPlan.guardAlert.bearing = 1; snapshot.sleepPlan.guardAlert.guard = 0;
    rejects([&] { encode(snapshot); });
    snapshot.sleepPlan.wakeReason = viewer::SleepWakeReason::Noise;
    bytes = encode(snapshot);
    require(std::get<Snapshot>(decode(bytes.data(),bytes.size())).sleepPlan.wakeReason == viewer::SleepWakeReason::Noise,
        "Noise wake reason lost in transit");
    snapshot.sleepPlan.wakeReason = static_cast<viewer::SleepWakeReason>(9);
    rejects([&] { encode(snapshot); });
    Snapshots snapshots; snapshots.push(restored, 0);
    snapshot.tick = 101; snapshot.sleepPlan = {44, 2, 30, {{1, viewer::SleepResponse::Pending}, {2, viewer::SleepResponse::Accept}}};
    snapshots.push(snapshot, 1);
    require(!snapshots.push(restored, 2) && snapshots.latest().sleepPlan.minutes == 30, "Reordered packet restored superseded sleep plan");
    snapshot.sleepPlan.participants.push_back({2, viewer::SleepResponse::Accept}); rejects([&] { encode(snapshot); });
    snapshot.sleepPlan.participants.pop_back(); snapshot.sleepPlan.proposer = 3; rejects([&] { encode(snapshot); });
}
void sleepSupplies(const char* map) {
    using namespace multiplayer;
    using Kind = viewer::SleepActionKind;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); scene.dayNight = {12, 120};
    World world(scene);
    const auto sleeper = world.join(), optedOut = world.join(), guard = world.join();
    std::map<std::uint32_t, viewer::ItemId> vestStacks;
    for (auto id : {sleeper, optedOut, guard}) {
        auto& player = const_cast<ServerPlayer&>(world.players().at(id));
        auto& inventory = player.inventory;
        const auto ids = test::startingItems(scene.initialInventory, inventory);
        vestStacks.emplace(id, ids.at("pistol_rounds_1"));
        require(inventory.consumeGrenade(ids.at("molotovs_1")) && player.weapons.discardItem(ids.at("molotovs_1")) &&
                inventory.consume(vestStacks.at(id), 60),
                "Could not set up a depleted vest");
        auto placements = inventory.placements();
        placements.at(ids.at("pistol_rounds_2")) = {"backpack/tactical_backpack/front_utility", 1, 0};
        require(inventory.synchronizePlacements(placements), "Could not move reserve ammo to the backpack");
        player.weapons.syncAmmo(inventory);
    }
    const auto submit = [&](std::uint32_t id, Kind kind, std::uint64_t revision, bool replenish) {
        Command command; command.sequence = 1;
        command.sleepAction = viewer::SleepAction{kind, revision, 30, replenish};
        const auto packet = encode(Commands{{command}});
        world.submit(id, std::get<Commands>(decode(packet.data(), packet.size())));
    };
    submit(sleeper, Kind::Suggest, 0, true);
    for (int i = 0; i < 10; ++i) world.step();
    const auto revision = world.snapshot(sleeper).sleepPlan.revision;
    submit(optedOut, Kind::Accept, revision, false);
    submit(guard, Kind::Guard, revision, true);
    for (int i = 0; i < 10; ++i) world.step();
    require(world.snapshot(sleeper).sleepPlan.sleeping && world.players().at(sleeper).inventory.quantity(vestStacks.at(sleeper)) == 0,
            "A pending or incomplete sleep should not move supplies");
    for (int i = 0; i < 200 && world.simulationRate() > 1; ++i) world.step();
    require(world.snapshot(sleeper).sleepPlan.wakeReason == viewer::SleepWakeReason::Rested, "Sleep did not complete");
    for (auto id : {sleeper, optedOut, guard}) {
        const auto snapshot = world.snapshot(id);
        const auto owner = std::find_if(snapshot.players.begin(), snapshot.players.end(), [id](const auto& p) { return p.id == id; });
        auto replica = scene.initialInventory;
        require(owner != snapshot.players.end() && owner->inventoryState &&
                applyInventory(replica, scene.initialInventory, *owner->inventoryState) &&
                replica.quantity(vestStacks.at(id)) == (id == sleeper ? 60 : 0) && replica.ammoCount("pistol_rounds") == 60,
                "Only the opted-in sleeper should receive existing backpack supplies in the vest");
    }
}
void sleepTreatment(const char* map) {
    using namespace multiplayer;
    using Kind = viewer::SleepActionKind;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); scene.dayNight = {12, 120};
    World world(scene);
    const auto first = world.join(), second = world.join(), third = world.join();
    auto& sleeper = const_cast<ServerPlayer&>(world.players().at(first));
    auto& guard = const_cast<ServerPlayer&>(world.players().at(second));
    auto& optedOut = const_cast<ServerPlayer&>(world.players().at(third));
    const auto sleeperIds = test::startingItems(scene.initialInventory, sleeper.inventory);
    const auto guardIds = test::startingItems(scene.initialInventory, guard.inventory);
    const auto optedOutIds = test::startingItems(scene.initialInventory, optedOut.inventory);
    sleeper.vitals.applyDamage(.2f, viewer::InjuryBodyPart::LeftHand);
    sleeper.vitals.applyDamage(.2f, viewer::InjuryBodyPart::RightKnee);
    guard.vitals.applyDamage(.3f, viewer::InjuryBodyPart::RightHand);
    guard.inventory.setQuantity(guardIds.at("painkillers"), 1);
    optedOut.vitals.applyDamage(.04f, viewer::InjuryBodyPart::LeftFoot);
    const auto send = [&](std::uint32_t id, unsigned seq, Kind kind, bool treat = true) {
        Command command; command.sequence = seq;
        command.sleepAction = viewer::SleepAction{kind, world.snapshot(id).sleepPlan.revision, 30, false, treat};
        world.submit(id, Commands{{command}});
        for (int i = 0; i < 10; ++i) world.step();
    };
    send(first, 1, Kind::Suggest);
    send(third, 1, Kind::Accept, false);
    require(sleeper.inventory.quantity(sleeperIds.at("bandages")) == 4 && sleeper.inventory.quantity(sleeperIds.at("painkillers")) == 3,
            "Proposing and waiting for another player consumed supplies");
    send(second, 1, Kind::Accept);
    require(world.simulationRate() == 1 && sleeper.inventory.quantity(sleeperIds.at("bandages")) == 4 &&
            guard.inventory.quantity(guardIds.at("bandages")) == 4 && sleeper.inventory.quantity(sleeperIds.at("painkillers")) == 3,
            "One blocked player should prevent all spending and sleep");
    send(second, 2, Kind::Guard);
    require(world.snapshot(first).sleepPlan.asleep(first) && sleeper.inventory.quantity(sleeperIds.at("bandages")) == 2 &&
            sleeper.inventory.quantity(sleeperIds.at("painkillers")) == 2 && sleeper.inventory.quantity(sleeperIds.at("splints")) == 2 &&
            !sleeper.vitals.bleeding() && guard.vitals.bleeding() && optedOut.vitals.bleeding(),
            "Only the opted-in sleeper should receive dressings and one dose at sleep onset");
    send(second, 3, Kind::Accept);
    require(world.snapshot(first).sleepPlan.guarding(second) && guard.inventory.quantity(guardIds.at("bandages")) == 4 &&
            guard.inventory.quantity(guardIds.at("painkillers")) == 1 && !guard.vitals.healthState().painRelief(),
            "A guard with too few doses must remain awake without spending any supplies");
    guard.inventory.setQuantity(guardIds.at("painkillers"), 2);
    send(second, 4, Kind::Accept);
    require(world.snapshot(first).sleepPlan.asleep(second) && guard.inventory.quantity(guardIds.at("painkillers")) == 0 &&
            !guard.vitals.bleeding() && guard.inventory.quantity(guardIds.at("splints")) == 2 &&
            guard.vitals.healthState().painkillerDoses().size() == 2,
            "A guard joining late should use only the necessary early supplies");
    send(first, 2, Kind::Cancel);
    require(world.simulationRate() == 1 && sleeper.inventory.quantity(sleeperIds.at("splints")) == 2 &&
            guard.inventory.quantity(guardIds.at("splints")) == 2 && sleeper.inventory.quantity(sleeperIds.at("painkillers")) == 2,
            "An interrupted sleep must keep initial care and skip wake-up care");

    send(first, 3, Kind::Suggest);
    send(second, 5, Kind::Guard);
    send(third, 2, Kind::Accept, false);
    require(world.simulationRate() > 1, "A still-active dose must allow sleep without a second dose");
    for (int i = 0; i < 200 && world.simulationRate() > 1; ++i) world.step();
    require(world.snapshot(first).sleepPlan.wakeReason == viewer::SleepWakeReason::Rested &&
            sleeper.inventory.quantity(sleeperIds.at("splints")) == 0 && sleeper.inventory.quantity(sleeperIds.at("painkillers")) == 1 &&
            sleeper.vitals.healthState().painkillerDoses().size() == 2 &&
            guard.inventory.quantity(guardIds.at("splints")) == 2 && optedOut.inventory.quantity(optedOutIds.at("splints")) == 2 &&
            optedOut.inventory.quantity(optedOutIds.at("painkillers")) == 3,
            "Only opted-in sleepers should receive splints and a single additional dose on waking");
}
void server(const char* map) {
    using namespace multiplayer;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); World world(scene);
    const auto first = world.join(), second = world.join();
    Command command; command.sequence = 1; command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest, 0, 240};
    const auto& inventory = world.players().at(first).inventory;
    const auto grenade = test::startingItems(scene.initialInventory, inventory).at("he_grenade");
    const auto original = inventory.placements().at(grenade);
    command.inventoryActions.push_back({viewer::InventoryDragActionKind::PickUp, grenade, ""});
    for (int retry = 0; retry < 3; ++retry) world.submit(first, Commands{{command}});
    for (int i = 0; i < 10; ++i) world.step();
    const auto proposal = world.snapshot(second).sleepPlan;
    require(inventory.held() && inventory.held()->item == grenade, "Sleep fixture did not start a reversible inventory drag");
    require(proposal.proposer == first && proposal.minutes == 240 && proposal.revision == 1, "Suggestion missing from other player's snapshot");
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Guard, proposal.revision, 30};
    command.inventoryActions.clear();
    world.submit(second, Commands{{command}});
    for (int i = 0; i < 10; ++i) world.step();
    require(world.snapshot(first).sleepPlan.ready(), "Remote guard response did not reach proposer");
    require(world.snapshot(first).sleepPlan.sleeping && world.simulationRate() == 30, "Guarded sleep must permit acceleration");
    require(!inventory.held(), "Sleep left an unfinished inventory transaction attached to the player");
    const auto& restored = inventory.placements().at(grenade);
    require(restored.storage == original.storage && restored.x == original.x && restored.y == original.y &&
            restored.rotation == original.rotation, "Sleep failed to restore the dragged grenade to its original cell");
    auto& sleeper = const_cast<ServerPlayer&>(world.players().at(first));
    auto& guard = const_cast<ServerPlayer&>(world.players().at(second));
    sleeper.vitals.healthState().addInjury({viewer::InjuryBodyPart::Head, viewer::InjuryType::Bruise, .2f});
    guard.vitals.healthState().addInjury({viewer::InjuryBodyPart::Head, viewer::InjuryType::Bruise, .2f});
    const float sleepingHealth = sleeper.vitals.health(), guardingHealth = guard.vitals.health();
    for (int tick = 0; tick < 60; ++tick) world.step();
    require(sleeper.vitals.health() > sleepingHealth && guard.vitals.health() > guardingHealth &&
        std::abs((sleeper.vitals.health() - sleepingHealth) - 2 * (guard.vitals.health() - guardingHealth)) < 1e-6f,
        "Actual sleepers must heal twice as fast as guards on the same accelerated world clock");
    command.sequence = 2; command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Accept, proposal.revision, 30};
    world.submit(second,Commands{{command}});
    for (int i=0;i<10;++i) world.step();
    require(world.simulationRate() == 30, "Unanimous sleep did not enable acceleration");
    const auto feet = world.players().at(first).controller.feet();
    command.sequence = 2; command.sleepAction.reset(); command.movement.forward = 1;
    world.submit(first,Commands{{command}});
    for (int i=0;i<60;++i) world.step();
    require(world.players().at(first).controller.feet() == feet, "Sleeping player moved on queued or held commands");
    auto sleeping = world.snapshot(first); sleeping.tick = 6000;
    Snapshots buffer; buffer.push(sleeping,0); buffer.apply(scene,0);
    auto guarded = sleeping; guarded.tick = 6003; guarded.sleepPlan.participants.front().response = viewer::SleepResponse::Guard;
    buffer.push(guarded,.05); buffer.apply(scene,.05);
    require(std::abs(buffer.animationSeconds() - 6003./60) < .001, "Returning to guard duty retained an accelerated presentation clock");
    auto awake = guarded; awake.tick = 6006; awake.sleepPlan.sleeping = false;
    buffer.push(awake,.1); buffer.apply(scene,.1);
    require(std::abs(buffer.animationSeconds() - 6006./60) < .001, "Waking retained a stale presentation clock");
    require(buffer.worldSeconds()==buffer.animationSeconds(),"A scenario unexpectedly offset the calendar");
    Snapshots campaign;
    Snapshot frame;
    frame.tick=6000; frame.campaignTick=12000;
    campaign.push(frame,0); campaign.apply(scene,0);
    require(campaign.worldSeconds()==200,"A late join missed the campaign clock");
    frame.tick+=12; *frame.campaignTick+=12;
    campaign.push(frame,.2); campaign.apply(scene,.2);
    require(std::abs(campaign.worldSeconds()-200.1)<1e-8 && std::abs(campaign.animationSeconds()-100.1)<1e-8,
            "Calendar and animation did not use the same presentation delay");
    frame.tick+=12;
    campaign.push(frame,.4); campaign.apply(scene,.4);
    require(campaign.worldSeconds()==200.2 && campaign.animationSeconds()==100.3,
            "The calendar drifted while field time was paused");
    frame.tick+=12; frame.campaignTick=3000;
    campaign.push(frame,.6); campaign.apply(scene,.6);
    require(campaign.worldSeconds()==50 && campaign.animationSeconds()==100.5,
            "Rolling back the calendar also rewound the session or interpolated backwards");
    campaign.resetConnection(scene);
    require(campaign.worldSeconds()==0,"A replacement connection inherited another campaign's time");
    world.leave(first);
    require(!world.snapshot(second).sleepPlan.proposer, "Disconnected proposer notification persisted");
    command.sequence = 3; command.movement = {}; command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest,world.snapshot(second).sleepPlan.revision,30};
    world.submit(second,Commands{{command}});
    for(int i=0;i<10;++i) world.step();
    require(world.simulationRate() == 30, "A sole survivor could not start sleep");
    viewer::ZombieInstance threat; threat.restRoot = threat.transform = threat.restTransform =
        glm::translate(glm::mat4(1),world.players().at(second).controller.feet()+glm::vec3(59,0,0));
    if (scene.zombies.assets.empty()) scene.zombies.assets.emplace_back();
    scene.zombies.instances.push_back(threat); scene.zombies.rebuildSpatialIndex();
    world.step();
    require(world.snapshot(second).sleepPlan.sleeping,
        "An ordinary zombie inside sixty metres incorrectly triggered a horde-noise wake-up");
    scene.zombies.setPerceptionEnabled(false);
    const auto sleeperFeet = world.players().at(second).controller.feet();
    using namespace viewer::navmesh_path;
    Mesh mesh({{sleeperFeet.x-150,sleeperFeet.z-150},{sleeperFeet.x+150,sleeperFeet.z-150},
        {sleeperFeet.x+150,sleeperFeet.z+150},{sleeperFeet.x-150,sleeperFeet.z+150}},
        {{0,4}},{{0,noPolygon},{1,noPolygon},{2,noPolygon},{3,noPolygon}});
    scene.zombies.enableNavigation(std::make_unique<viewer::ZombieNavigation>(std::move(mesh),scene.zombies.instances.size()));
    std::vector<std::optional<glm::vec3>> routes(scene.zombies.instances.size());
    routes.back() = glm::vec3(scene.zombies.instances.back().restRoot[3]);
    scene.zombies.setScenarioRoutes(routes);
    world.step();
    require(!world.snapshot(second).sleepPlan.sleeping && world.snapshot(second).sleepPlan.wakeReason == viewer::SleepWakeReason::Threat,
        "A configured travel-horde member inside sixty metres did not wake the sleeper");
}
void briefingDisconnect(const char* map) {
    using namespace multiplayer;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); scene.dayNight = {12, 1200};
    World world(scene, {true, "Fixture mission", "Wait for the team", {}, {}});
    const auto sleeper = world.join();
    const auto revision = world.missionStatus(sleeper).revision;
    world.missionControl(sleeper, {MissionAction::Ready, revision, true});
    world.missionControl(sleeper, {MissionAction::Start, revision, false});
    Command command; command.sequence = 1;
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest, 0, 60};
    world.submit(sleeper, Commands{{command},0,{},world.snapshot(sleeper).missionAttempt});
    for (int i = 0; i < 10; ++i) world.step();
    const auto guest = world.join();
    const auto before = world.snapshot(sleeper).sleepPlan;
    require(world.missionStatus(guest).briefing && before.asleep(sleeper) && before.participants.size() == 1,
            "Late arrival joined the sleep plan before deploying");
    world.leave(guest);
    const auto after = world.snapshot(sleeper).sleepPlan;
    require(after.asleep(sleeper) && after.revision == before.revision && after.endsAt == before.endsAt &&
            world.simulationRate() == viewer::sleepAcceleration, "A briefing disconnect woke the sleeping group");
}
void bleedingDoesNotWake(const char* map) {
    using namespace multiplayer;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); scene.dayNight = {12,1200}; World world(scene);
    const auto id = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    player.vitals.applyDamage(.02f, viewer::InjuryBodyPart::LeftHand);
    Command command; command.sequence = 1;
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest,0,240};
    world.submit(id, Commands{{command}});
    for (int i = 0; i < 10; ++i) world.step();
    require(world.simulationRate() == 30, "An existing bleeding injury prevented sleep");
    const auto before = player.vitals.health();
    for (int i = 0; i < 120; ++i) world.step();
    require(player.vitals.health() < before && world.snapshot(id).sleepPlan.sleeping,
            "Accumulating blood loss must not wake a sleeper");
    player.vitals.applyDamage(.01f, viewer::InjuryBodyPart::RightHand); world.step();
    require(!world.snapshot(id).sleepPlan.sleeping &&
        world.snapshot(id).sleepPlan.wakeReason == viewer::SleepWakeReason::Damage,
        "A fresh attack during bleeding must wake the sleeper");
}
void guardedWake(const char* map) {
    using namespace multiplayer;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); scene.dayNight = {12,1200}; scene.zombies.setPerceptionEnabled(false);
    World world(scene);
    const auto sleeper = world.join("Almos"), guard = world.join("Bandi"), otherGuard = world.join("Juli");
    Command command; command.sequence = 1;
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest,0,240};
    world.submit(sleeper,Commands{{command}});
    for (int i = 0; i < 10 && !world.snapshot(sleeper).sleepPlan.proposer; ++i) world.step();
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Guard,world.snapshot(sleeper).sleepPlan.revision,30};
    world.submit(guard,Commands{{command}}); world.submit(otherGuard,Commands{{command}}); world.step();
    require(world.simulationRate() == 30, "Guards prevented shared fast-forward");
    const auto feet = world.players().at(guard).controller.feet();
    const auto eyes = world.players().at(guard).controller.eyePosition();
    glm::vec3 target{}; bool clear = false;
    for (int sector = 1; sector <= 16 && !clear; ++sector) {
        const float angle = glm::radians(float(sector) * 22.5f);
        target = eyes + 75.f * glm::vec3(std::sin(angle),0,-std::cos(angle));
        clear = scene.collision->lineOfSight(eyes,target);
    }
    require(clear,"Guard fixture needs a clear 75-metre sight line");
    viewer::AnimatedModel asset; viewer::SkeletonBone head; head.name = "head";
    head.referenceWorld = glm::translate(glm::mat4(1),glm::vec3(0,eyes.y-feet.y,0));
    asset.skeleton.push_back(head); asset.ragdollBones[std::size_t(viewer::RagdollPart::head)] = 0;
    viewer::ZombieInstance threat; threat.asset = scene.zombies.assets.size();
    scene.zombies.assets.push_back(std::move(asset));
    const auto zombieFeet = target - glm::vec3(0,eyes.y-feet.y,0);
    threat.restRoot = threat.restTransform = threat.transform = glm::translate(glm::mat4(1),zombieFeet);
    threat.locomotionVelocity = glm::normalize(feet-zombieFeet);
    scene.zombies.instances.push_back(threat); scene.zombies.rebuildSpatialIndex();
    command.sequence = 2; command.sleepAction.reset(); command.movement.forward = 1; command.movement.jump = true; command.left = true;
    world.submit(guard,Commands{{command}});
    for (int i = 0; i < 290; ++i) world.step();
    require(world.snapshot(sleeper).sleepPlan.sleeping && world.players().at(guard).controller.feet() == feet,
        "Guard moved during automatic watch or scanned before the five-second deadline");
    for (int i = 0; i < 15 && world.snapshot(sleeper).sleepPlan.sleeping; ++i) world.step();
    const auto plan = world.snapshot(sleeper).sleepPlan;
    require(!plan.sleeping && world.simulationRate() == 1 && plan.wakeReason == viewer::SleepWakeReason::GuardSpotted &&
        plan.guardAlert.guard == guard && plan.guardAlert.name == "Bandi" &&
        plan.guardAlert.bearing == viewer::sleepGuardBearing(target-eyes),
        "A guard's visible incoming threat did not wake the whole group with a named directional alert");
    require(world.snapshot(otherGuard).sleepPlan.guardAlert.name == "Bandi", "Other guards missed the shared wake alert");
    const auto angles = viewer::sleepGuardLookAngles(eyes,target);
    const auto state = world.snapshot(guard);
    const auto player = std::find_if(state.players.begin(),state.players.end(),[&](const auto& p) { return p.id == guard; });
    require(player != state.players.end() && std::abs(player->yaw-angles.x) < .001f && std::abs(player->pitch-angles.y) < .001f,
        "Spotting guard did not face the detected head on waking");
}
void noiseThreshold() {
    using namespace viewer;
    SleepPlan plan; plan.join(1); plan.join(2);
    plan.apply(1,{SleepActionKind::Suggest,0,240});
    plan.apply(2,{SleepActionKind::Guard,plan.state().revision,30});
    require(plan.begin(0,{12,1200}),"Noise fixture did not enter guarded sleep");
    const NoiseEvent quiet{{0,0,0},sleepNoiseWakeThresholdDecibels,NoiseEvent::Kind::doorBreak,NoiseAudience::playersOnly};
    require(!plan.hearNoise(quiet,{},1) && plan.state().sleeping,"The exact received-noise threshold must not wake players");
    const NoiseEvent slam{{0,0,0},60,NoiseEvent::Kind::doorSlam};
    require(!plan.hearNoise(slam,{100,0,0},2) && plan.state().sleeping,"A distant sound woke someone below the received threshold");
    require(plan.hearNoise(slam,{10,0,0},2) && !plan.state().inSleepSession(1) && !plan.state().inSleepSession(2) &&
        plan.state().wakeReason == SleepWakeReason::Noise && plan.state().rate() == 1,
        "One player's audible slam must end sleep and automatic watch for everyone");
    plan.apply(1,{SleepActionKind::Suggest,plan.state().revision,240});
    plan.apply(2,{SleepActionKind::Guard,plan.state().revision,30}); plan.begin(3,{12,1200});
    const auto impact = zombieImpactNoise({},2);
    require(!zombieImpactNoise({},.79f) && impact && impact->audience == NoiseAudience::playersOnly &&
        plan.hearNoise(*impact,{0,0,5},4),"A player-only zombie impact must still wake sleepers who hear it");
}
void brokenDoorWakesGroup(const char* map) {
    using namespace multiplayer;
    Options options; options.map = map; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); World world(scene);
    const auto sleeper = world.join("Almos"), guard = world.join("Bandi");
    Command command; command.sequence = 1; command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Suggest,0,240};
    world.submit(sleeper,Commands{{command}});
    for (int i = 0; i < 10 && !world.snapshot(sleeper).sleepPlan.proposer; ++i) world.step();
    command.sleepAction = viewer::SleepAction{viewer::SleepActionKind::Guard,world.snapshot(sleeper).sleepPlan.revision,30};
    world.submit(guard,Commands{{command}}); world.step();
    require(world.simulationRate() == 30,"Break-noise fixture did not start guarded sleep");
    viewer::DoorPanel panel;
    panel.center = world.players().at(guard).controller.feet() + glm::vec3(20,1.1f,0);
    panel.hinge = panel.center - glm::vec3(.5f,0,0); panel.halfExtents = {.5f,1,.02f}; panel.outward = {0,0,1};
    const auto id = scene.doors->reserveRuntimeDoors(1); scene.doors->installRuntimeDoor(id,panel);
    for (int tick = 0; tick < 60 * 60 && world.snapshot(sleeper).sleepPlan.sleeping; ++tick) {
        const auto point = scene.doors->pointState(id,{.45f,0,0}).point;
        scene.doors->applyForce(id,{0,0,-360},point);
        world.step();
    }
    const auto plan = world.snapshot(sleeper).sleepPlan;
    require(scene.doors->restraint(id).broken && !plan.sleeping && world.simulationRate() == 1 &&
        plan.wakeReason == viewer::SleepWakeReason::Noise && world.snapshot(guard).sleepPlan.wakeReason == viewer::SleepWakeReason::Noise,
        "A real door break must wake the whole group on the headless authority");
}
}
int main(int argc, char** argv) {
    try {
        calendar(); planning(); changingPlans(); lifecycle(); wire(); noiseThreshold();
        require(argc == 2, "Expected test map");
        sleepSupplies(argv[1]); sleepTreatment(argv[1]); server(argv[1]); briefingDisconnect(argv[1]);
        bleedingDoesNotWake(argv[1]); guardedWake(argv[1]); brokenDoorWakesGroup(argv[1]);
        std::cout << "Sleep planning, calendar, protocol and server checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
