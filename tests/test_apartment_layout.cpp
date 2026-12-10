#include "apartment_fixture.hpp"
#include "house_polygon.hpp"
#include "floorplan_layer.hpp"
#include "door_layer.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "physics_world.hpp"
#include "house_navigation_geometry.hpp"
#include "apartment_rooms.hpp"

#include <iostream>
#include <map>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

namespace {
std::set<std::size_t> bedroomTemplates;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
bool sharesEdge(const std::vector<glm::vec2>& a, const std::vector<glm::vec2>& b) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto edge = a[(i + 1) % a.size()] - a[i];
        const float length = glm::length(edge);
        if (length < .01f) continue;
        const auto direction = edge / length;
        for (std::size_t j = 0; j < b.size(); ++j) {
            const auto first = b[j] - a[i], second = b[(j + 1) % b.size()] - a[i];
            const auto distance = [&](glm::vec2 p) { return std::abs(p.x * direction.y - p.y * direction.x); };
            if (distance(first) > .002f || distance(second) > .002f) continue;
            const float start = glm::dot(first, direction), end = glm::dot(second, direction);
            if (std::min(length, std::max(start, end)) - std::max(0.f, std::min(start, end)) > .01f) return true;
        }
    }
    return false;
}
void circulation(const viewer::HouseFloorplan& plan) {
    using Kind = viewer::HouseRoom::Kind;
    using Purpose = viewer::HouseRoom::Purpose;
    require(!plan.apartments.empty(), "A prefab floorplan must expose individual flat identities");
    std::set<std::string> identities;
    require(!plan.passages.empty(),"Generated apartment circulation must expose its open common seams");
    for (const auto& seam : plan.passages)
        require(!plan.rooms.at(seam.firstRoom).apartment && !plan.rooms.at(seam.secondRoom).apartment,
                "Open common seams cannot bypass apartment doors");
    std::vector<bool> owned(plan.rooms.size());
    for (std::size_t apartment=0;apartment<plan.apartments.size();++apartment) {
        const auto& unit=plan.apartments[apartment];
        require(identities.insert(unit.id).second && unit.id==plan.name+"/floor-"+std::to_string(unit.storey)+"/flat-"+std::to_string(unit.stack),
            "Every flat needs a repeatable identity tied to its floor and vertical stack");
        require(unit.rooms.size()>=2 && viewer::house_polygon::area(unit.polygon)>=24.99f,
            "Every flat must retain its full footprint and multiple owned rooms");
        std::set<Purpose> purposes;
        float area=0;
        for (const auto index : unit.rooms) {
            require(index<plan.rooms.size() && !owned[index], "Apartment room ownership must be exclusive");
            const auto& room=plan.rooms[index]; owned[index]=true;
            require(room.apartment==apartment && room.storey==unit.storey && room.purpose!=Purpose::Unspecified,
                "Flat subrooms must retain owner, floor and semantic purpose");
            purposes.insert(room.purpose); area+=viewer::house_polygon::area(room.polygon);
            for (const auto point : room.polygon)
                require(viewer::house_polygon::contains(unit.polygon,point,.002f),"Subrooms must remain inside their flat's boundary");
        }
        require(std::abs(area-viewer::house_polygon::area(unit.polygon))<.05f &&
                purposes.count(Purpose::Bathroom) && purposes.count(Purpose::Living),
            "A flat's rooms must tile it and retain both bathroom and living/sleeping space");
        const auto bedrooms=static_cast<std::size_t>(std::count_if(unit.rooms.begin(),unit.rooms.end(),[&](auto index) {
            return plan.rooms[index].purpose==Purpose::Bedroom;
        }));
        require(bedrooms<=2,"Apartment templates must remain studios, one-bedroom or two-bedroom layouts");
        bedroomTemplates.insert(bedrooms);
    }
    for (std::size_t i=0;i<plan.rooms.size();++i)
        require(owned[i]==plan.rooms[i].apartment.has_value(),"Common circulation cannot inherit an apartment owner");
    for (std::size_t level = 0; level <= plan.upperFloors.size(); ++level) {
        std::set<std::size_t> reached;
        for (std::size_t i = 0; i < plan.rooms.size(); ++i)
            if (plan.rooms[i].storey == level && plan.rooms[i].kind == Kind::StairArea) reached.insert(i);
        require(reached.size() == 1, "Every floor must have one shared stair core");
        bool changed = true;
        while (changed) {
            changed = false;
            for (std::size_t i = 0; i < plan.rooms.size(); ++i) {
                const auto& room = plan.rooms[i];
                if (room.storey != level || room.apartment || reached.count(i)) continue;
                for (const auto j : reached) if (sharesEdge(room.polygon, plan.rooms[j].polygon)) {
                    reached.insert(i); changed = true; break;
                }
            }
        }
        std::map<std::size_t,int> entrances;
        std::vector<std::set<std::size_t>> adjacency(plan.rooms.size());
        std::vector<std::vector<glm::vec2>> approaches(plan.rooms.size());
        for (const auto& door : plan.doors) if (door.storey == level) {
            const auto inside = door.panel.center - door.panel.outward * .35f;
            const auto outside = door.panel.center + door.panel.outward * .35f;
            std::optional<std::size_t> first,second;
            for (std::size_t i = 0; i < plan.rooms.size(); ++i) {
                const auto& room = plan.rooms[i];
                if (room.storey != level) continue;
                if (viewer::house_polygon::contains(room.polygon,{inside.x,inside.z})) first=i;
                if (viewer::house_polygon::contains(room.polygon,{outside.x,outside.z})) second=i;
            }
            require(first && second && *first!=*second,"Every flat door must connect two real room regions");
            const auto& a=plan.rooms[*first]; const auto& b=plan.rooms[*second];
            for (const auto& side : {std::make_pair(*first,-1.f),std::make_pair(*second,1.f)}) {
                if (!plan.rooms[side.first].apartment) continue;
                const auto anchor=door.panel.center+door.panel.outward*(.45f*side.second);
                viewer::HouseNavigationRoom geometry; geometry.polygon=plan.rooms[side.first].polygon;
                require(geometry.walkable({anchor.x,anchor.z}),
                    "Apartment door anchors must retain real body clearance beside concave facade cuts");
                approaches[side.first].push_back({anchor.x,anchor.z});
            }
            if (a.apartment && !b.apartment) {
                const auto apartment=*a.apartment;
                require(reached.count(*second) && plan.apartments[apartment].entryDoor==door.id && door.panel.inward,
                    "Every flat entrance must reach stair-connected common space through its one reserved public door");
                ++entrances[apartment];
            } else {
                require(a.apartment && a.apartment==b.apartment,"An internal door cannot connect unrelated apartments");
                adjacency[*first].insert(*second); adjacency[*second].insert(*first);
            }
        }
        for (std::size_t room=0;room<plan.rooms.size();++room) {
            if (plan.rooms[room].storey!=level || !plan.rooms[room].apartment) continue;
            require(!approaches[room].empty(),"Every flat room needs a usable physical doorway approach");
            viewer::HouseNavigationRoom geometry; geometry.polygon=plan.rooms[room].polygon;
            for (const auto anchor : approaches[room])
                require(!geometry.path(approaches[room].front(),anchor).empty(),
                    "A concave apartment room must connect all of its door approaches with standing clearance");
        }
        for (std::size_t apartment=0;apartment<plan.apartments.size();++apartment) {
            const auto& unit=plan.apartments[apartment]; if (unit.storey!=level) continue;
            require(entrances[apartment]==1,"Each individual apartment must have exactly one common-space entrance");
            const auto door=std::find_if(plan.doors.begin(),plan.doors.end(),[&](const auto& entry) { return entry.id==unit.entryDoor; });
            require(door!=plan.doors.end(),"Apartment entrance IDs must identify generated physical doors");
            const auto point=door->panel.center-door->panel.outward*.35f;
            std::vector<std::size_t> pending;
            std::set<std::size_t> rooms;
            for (const auto index : unit.rooms) if (viewer::house_polygon::contains(plan.rooms[index].polygon,{point.x,point.z})) {
                pending.push_back(index); rooms.insert(index); break;
            }
            while (!pending.empty()) {
                const auto room=pending.back(); pending.pop_back();
                for (const auto next : adjacency[room]) if (rooms.insert(next).second) pending.push_back(next);
            }
            require(rooms.size()==unit.rooms.size(),"Every room of a flat must be reachable from its own entrance");
        }
        for (std::size_t i=0;i<plan.rooms.size();++i)
            if (plan.rooms[i].storey==level && !plan.rooms[i].apartment)
                require(reached.count(i),"Every common polygon must connect to the stairs through an open shared edge");
    }
}
void windowClearance(const viewer::HouseFloorplan& plan, const viewer::Model& model,
                     const viewer::HouseSource& source, const viewer::building_shell::Shell& shell) {
    std::vector<std::pair<glm::vec2, glm::vec2>> panes;
    for (const auto& face : viewer::building_shell::faces(model, source.windows)) {
        glm::vec2 low(std::numeric_limits<float>::max()), high(-low);
        for (const auto p : face) {
            const auto q = shell.local({p.x, p.z}); low = glm::min(low, q); high = glm::max(high, q);
        }
        panes.emplace_back(low, high);
    }
    for (const auto& mesh : plan.structure.primitives) if (mesh.material == 0)
        for (std::size_t i = 0; i + 3 < mesh.vertices.size(); i += 4) {
            const auto a = mesh.vertices[i].position, b = mesh.vertices[i + 1].position;
            const auto first = shell.local({a.x, a.z}), second = shell.local({b.x, b.z});
            const auto low = glm::min(first, second), high = glm::max(first, second);
            for (const auto& pane : panes) {
                const auto separation = glm::max(glm::max(pane.first - high, low - pane.second), glm::vec2(0));
                require(glm::length(separation) >= .198f, "Every physical apartment partition must remain 20 cm from all storeys' windows");
            }
        }
}
void basement() {
    auto model = apartment_fixture::block();
    for (auto& draw : model.draws) if (draw.name == "building_prefab_walls" && draw.lowDetail) {
        for (auto& vertex : model.primitives.at(draw.primitive).vertices)
            if (vertex.position.y < 0) vertex.position.y = -2.68f;
        draw.buildingFloor = 0;
    }
    interior_fixture::quad(model, {-.5f, -2.6f, -12}, {.5f, -2.6f, -12},
        {.5f, -.5f, -12}, {-.5f, -.5f, -12}, "building_prefab_doors");
    const auto doors = viewer::prepareDoorPanels(model);
    const auto source = apartment_fixture::source(model, doors);
    const auto block = viewer::classifyPrefabBlock(model, source);
    require(block && block->storeys == 5 && std::abs(block->shell.floor) < .001f,
            "The recorded main-floor datum must preserve shell classification when foundations extend into a basement");
    const auto plan = viewer::generatePrefabFloorplan(model, source, doors, *block);
    require(plan && plan->basementFloor && plan->stairs.size() == block->storeys,
            "Prefab balcony buildings must also extend the first stair flight into a basement");
    require(plan->stairs.back().ramp == plan->stairs.front().ramp &&
            plan->rooms.back().storey == viewer::HouseFloorplan::basementStorey,
            "Prefab basement stairs must share the footprint of the ground-to-upper flight");
}
void classifier() {
    auto model = apartment_fixture::block();
    const auto doors = viewer::prepareDoorPanels(model);
    auto source = apartment_fixture::source(model, doors);
    const auto original = viewer::classifyPrefabBlock(model, source);
    require(original && original->storeys == 5 && !original->slab, "Compact block must classify from its shell");
    source.windows = {std::numeric_limits<std::size_t>::max()}; source.doors = source.windows;
    const auto independent = viewer::classifyPrefabBlock(model, source);
    require(independent && independent->storeys == original->storeys && independent->shell.floor == original->shell.floor,
            "Classifier must never inspect window or door descriptors");
    source.windows.clear(); source.doors.clear();
    require(bool(viewer::classifyPrefabBlock(model, source)), "Missing windows/doors must not alter shell classification");
    source = apartment_fixture::source(model, doors); source.windows.clear();
    const auto withoutPanes = viewer::generatePrefabFloorplan(model, source, doors, *original);
    require(withoutPanes && withoutPanes->upperFloors.size() == 4 && std::abs(withoutPanes->upperFloors.front() - 3.1f) < .001f,
            "Shell-only storeys must also generate with no window descriptors");
    for (const auto size : {glm::vec3(10,12,2), {20,24,3}, {20,24,17}, {50,50,5}}) {
        auto invalid = apartment_fixture::block(size.x, size.y, int(size.z));
        const auto panels = viewer::prepareDoorPanels(invalid);
        require(!viewer::classifyPrefabBlock(invalid, apartment_fixture::source(invalid, panels)), "Small, short, tall or oversized shells must remain unclassified");
    }
    auto pitched = apartment_fixture::block();
    for (const auto draw : apartment_fixture::source(pitched, {}).roofs)
        pitched.primitives[pitched.draws[draw].primitive].vertices.front().position.y += 1;
    require(!viewer::classifyPrefabBlock(pitched, apartment_fixture::source(pitched, {})), "Roof relief above half a metre must reject pitched shells");
    auto slope = apartment_fixture::block();
    for (const auto draw : apartment_fixture::source(slope, {}).walls)
        for (auto& vertex : slope.primitives[slope.draws[draw].primitive].vertices)
            if (vertex.position.y < 0 && vertex.position.x < 0) vertex.position.y -= 2;
    const auto uneven = viewer::classifyPrefabBlock(slope, apartment_fixture::source(slope, {}));
    require(uneven && std::abs(uneven->shell.floor) < .001f && uneven->storeys == 5,
            "Buried downhill wall bases must not add a floor to the shell height");
    auto courtyard = apartment_fixture::block();
    const std::vector<glm::vec2> hole{{-2,-2},{2,-2},{2,2},{-2,2}};
    for (std::size_t i = 0; i < hole.size(); ++i) {
        const auto a = hole[i], b = hole[(i + 1) % hole.size()];
        interior_fixture::quad(courtyard, {a.x,-.08f,a.y}, {b.x,-.08f,b.y}, {b.x,15.5f,b.y}, {a.x,15.5f,a.y},
                               "building_prefab_walls", glm::mat4(1), true);
    }
    require(!viewer::classifyPrefabBlock(courtyard, apartment_fixture::source(courtyard, {})), "Courtyard boundaries must remain outside the block heuristic");
}
void narrowFringeEntry() {
    using namespace viewer::house_layout;
    // A shallow facade fringe can contain a doorway's point samples while
    // leaving its runtime standing anchor too close to the opposite wall.
    const std::vector<glm::vec2> flat{{0,0},{-10.712f,.0118084f},{-10.7119f,.779755f},
        {8.03287f,.779755f},{8.03271f,-2.3636f},{.00454077f,-2.35238f}};
    const glm::vec2 door(-1.33954f,.779755f),outward(0,1);
    viewer::HouseNavigationRoom navigation; navigation.polygon=flat;
    require(viewer::house_polygon::contains(flat,door-outward*.35f) &&
            !navigation.walkable(door-outward*.45f),
        "The narrow-fringe fixture must distinguish point inclusion from standing clearance");
    Layout layout;
    layout.rooms.push_back({viewer::HouseRoom::Kind::Corridor,{{-10.712f,.779755f},{8.03287f,2.8f}},{},0,
        {{-10.712f,.779755f},{-10.712f,2.8f},{8.03287f,2.8f},{8.03287f,.779755f}}});
    layout.rooms.push_back({viewer::HouseRoom::Kind::Apartment,{{-10.712f,-2.3636f},{8.03287f,.779755f}},{},0,flat});
    layout.partitions.push_back({1,door.y,-10.7119f,8.03287f,
        {{door.x-.45f,door.x+.45f,outward,std::nullopt,true}}});
    require(!viewer::apartment_layout::subdivideRooms(layout,{}),
        "A flat with an unusable original entrance must not publish apparently connected subrooms");
    require(layout.apartments.empty() && layout.rooms.size()==2 && layout.rooms[1].polygon==flat,
        "Rejected subdivision must preserve the original layout for its caller's safe fallback");
}
void generated(float width, float depth, int levels, const glm::mat4& transform,
               const std::vector<glm::vec2>& outline = {}) {
    std::cout << "Block " << width << 'x' << depth << ", floors=" << levels << ", x=" << transform[3].x << std::endl;
    auto model = apartment_fixture::block(width, depth, levels, transform, outline);
    auto panels = viewer::prepareDoorPanels(model);
    const auto source = apartment_fixture::source(model, panels);
    const auto classification = viewer::classifyPrefabBlock(model, source);
    require(bool(classification), "Block fixture must pass shell classification");
    const auto plan = viewer::generatePrefabFloorplan(model, source, panels, *classification);
    require(bool(plan), "A classified slab/tower fixture must generate connected apartment regions");
    require(plan->kind == viewer::HouseFloorplan::Kind::PrefabApartmentBlock && plan->upperFloors.size() == std::size_t(levels - 1),
            "Prefab plan must expose its kind and all storeys");
    circulation(*plan);
    windowClearance(*plan, model, source, classification->shell);
    std::vector<int> apartments(std::size_t(levels), 0);
    float total = 0;
    for (const auto& room : plan->rooms) {
        require(viewer::house_polygon::simple(room.polygon), "Each apartment/common area must have a simple connected boundary");
        total += viewer::house_polygon::area(room.polygon);
    }
    for (const auto& apartment : plan->apartments) ++apartments[apartment.storey];
    require(std::abs(total - viewer::house_polygon::area(plan->footprint) * levels) < .2f,
            "Rooms must tile the entire footprint on every floor without duplicate common areas");
    for (const auto count : apartments) require(count >= 2, "Each floor must retain at least two apartments");
    require(plan->stairs.size() == std::size_t(levels - 1) && plan->doors.size() <= viewer::prefabDoorCapacity(*classification, source.doors.size()),
            "Every upper floor needs an incoming flight and door IDs must fit the cold reservation");
    // One physical inward-opening public entrance per flat, distinct from its
    // internal bathroom/kitchen/bedroom doors.
    for (const auto& apartment : plan->apartments) {
        const auto found=std::find_if(plan->doors.begin(),plan->doors.end(),[&](const auto& door) { return door.id==apartment.entryDoor; });
        require(found!=plan->doors.end() && found->panel.inward,"Apartment entrances must open into the apartment");
        const auto& door=*found;
        const auto p = door.panel.center - door.panel.outward * .3f;
        require(std::any_of(plan->rooms.begin(), plan->rooms.end(), [&](const auto& r) {
            return r.storey == door.storey && r.apartment && *r.apartment==std::size_t(&apartment-plan->apartments.data()) && viewer::house_polygon::contains(r.polygon, {p.x,p.z});
        }), "The inward side of every entrance must actually be an apartment");
    }
    require(plan->apartments.size()==std::size_t(std::accumulate(apartments.begin(),apartments.end(),0)),
        "Every floor's public entrances must retain distinct flat ownership");
    for (std::size_t level = 2; level < std::size_t(levels); ++level) {
        std::vector<const viewer::HouseRoom*> previous, current;
        for (const auto& room : plan->rooms) {
            if (room.storey == level - 1) previous.push_back(&room);
            if (room.storey == level) current.push_back(&room);
        }
        require(previous.size() == current.size(), "Upper floors must repeat one template");
        for (std::size_t i = 0; i < previous.size(); ++i)
            require(previous[i]->polygon == current[i]->polygon && previous[i]->kind == current[i]->kind && previous[i]->purpose==current[i]->purpose,
                "Upper apartment rooms, purposes and landing boundaries must stack exactly");
    }
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(std::move(panels), physics);
    viewer::CollisionWorld collision(model, {}, &doors);
    viewer::FloorplanLayer floors(model, doors, collision);
    doors.setAngle(0, .7f); floors.update({doors.panel(0).center});
    require(floors.residentCount() == 1 && floors.resident().begin()->second.kind == viewer::HouseFloorplan::Kind::PrefabApartmentBlock,
            "Runtime streaming must select the apartment generator and install its reserved doors");
    for (const auto& stair : plan->stairs) {
        const auto middle = (stair.bottom + stair.top) * .5f;
        const auto hit = collision.walkingGroundAt(middle.x, middle.z, middle.y - .05f, middle.y + .05f);
        require(hit && hit->normal.y > .7f, "Every repeated flight must provide walkable sloped support");
    }
    // Walk the whole stack, including lateral turns on each landing. This
    // catches opposing ramps whose openings overlap or whose exits are sealed.
    viewer::FPSController player;
    auto direction = plan->stairs.front().top - plan->stairs.front().bottom; direction.y = 0; direction = glm::normalize(direction);
    player.teleport(plan->stairs.front().bottom - direction * .5f + glm::vec3(0,.03f,0));
    for (std::size_t level = 0; level < plan->stairs.size(); ++level) {
        const auto& stair = plan->stairs[level];
        direction = stair.top - stair.bottom; direction.y = 0; direction = glm::normalize(direction);
        viewer::FPSInput input; input.forward = 1; input.yawDegrees = glm::degrees(std::atan2(direction.z,direction.x));
        bool arrived = false;
        for (int frame = 0; frame < 300; ++frame) {
            player.update(1.f/60,input,collision);
            if (glm::dot(player.feet()-stair.top,direction)>.35f && player.feet().y>=stair.top.y-.1f) { arrived=true; break; }
        }
        require(arrived, "A standing player must ascend every flight through its floor opening");
        if (level + 1 < plan->stairs.size()) {
            const auto target = plan->stairs[level+1].bottom + direction * .4f;
            bool turned = false;
            for (int frame = 0; frame < 180; ++frame) {
                auto delta = target - player.feet(); delta.y = 0;
                if (glm::length(delta)<.08f) {turned=true;break;}
                input.yawDegrees=glm::degrees(std::atan2(delta.z,delta.x));
                input.forward=std::min(1.f,glm::length(delta)*10);
                player.update(1.f/60,input,collision);
            }
            require(turned && player.feet().y>=stair.top.y-.1f, "A standing player must turn between alternating bays without falling into the incoming opening");
        }
    }
    const auto& physical = floors.resident().begin()->second.doors.front();
    const auto normal = physical.panel.outward;
    require(!collision.lineOfSight(physical.panel.center-normal*.6f,physical.panel.center+normal*.6f), "Closed apartment panels must block the common-space doorway");
    doors.setAngle(physical.id,-1.5f);
    require(collision.lineOfSight(physical.panel.center-normal*.6f,physical.panel.center+normal*.6f), "Opened apartment panels must uncover their doorway");
    const auto first = floors.resident().begin()->second;
    floors.update({}); doors.setAngle(1, .7f); floors.update({doors.panel(1).center});
    const auto& repeated = floors.resident().begin()->second;
    require(first.rooms.size() == repeated.rooms.size() && first.doors.size() == repeated.doors.size(), "Reentry must retain apartment topology and IDs");
    for (std::size_t i = 0; i < first.rooms.size(); ++i) require(first.rooms[i].polygon == repeated.rooms[i].polygon, "Apartment generation must be independent of entrance and activation order");
}
}
int main() {
    try {
        classifier(); basement(); narrowFringeEntry();
        for (const auto size : {glm::vec3(14,48,5), {48,14,5}, {20,24,5}, {24,20,5}, {20,24,11}, {20,24,16}, {8,24,4}})
            generated(size.x,size.y,int(size.z),glm::mat4(1));
        generated(20,24,5,glm::translate(glm::mat4(1),{-1108,5,-250}) * glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0)) * glm::scale(glm::mat4(1),{-1,1,1}));
        glm::mat4 skew(1); skew[2].x = .018f;
        generated(20,24,5,skew);
        generated(48,14,5,glm::translate(glm::mat4(1),{512,0,139}) * skew);
        generated(20,24,5,skew,{{-10,-12},{-10,12},{10,12},{10,1},{9.4f,1},{9.4f,-2},{10,-2},{10,-12}});
        require(bedroomTemplates.count(0) && bedroomTemplates.count(1) && bedroomTemplates.count(2),
            "Representative prefab shells must fit studios, one-bedroom and two-bedroom flats");
        std::cout << "Prefab classification, apartments, repeated storeys, circulation and streaming tests passed\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
