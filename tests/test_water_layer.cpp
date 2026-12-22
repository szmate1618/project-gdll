#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "guardrail_layer.hpp"
#include "model_merge.hpp"
#include "tree_layer.hpp"
#include "water_bank_profile.hpp"
#include "water_layer.hpp"
#include "zombie_movement.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

glm::vec3 walk(glm::vec3 start, glm::vec2 destination, const viewer::CollisionWorld& world) {
    auto moved = viewer::moveZombieBody(start, {destination.x, start.y, destination.y}, world);
    require(glm::length(glm::vec2(moved.feet.x, moved.feet.z) - destination) < .02f,
            "Zombie stopped before reaching the destination");
    return moved.feet;
}

viewer::CollisionWorld publishedRoads(const viewer::Model& town) {
    viewer::Model roads;
    for (auto draw : town.draws) {
        if (draw.name.rfind("roads_", 0) != 0) continue;
        roads.primitives.push_back(town.primitives.at(draw.primitive));
        draw.primitive = roads.primitives.size() - 1;
        roads.draws.push_back(draw);
    }
    return viewer::CollisionWorld(roads, {}, nullptr, true);
}

void checkApproaches(const viewer::Model& model, const viewer::CollisionWorld& roads, const viewer::CollisionWorld& world) {
    const auto paved = publishedRoads(model);
    const auto supported = [&](glm::vec2 p, float thickness) {
        const auto skin = paved.groundAt(p.x, p.y, -1, 1);
        const auto deck = world.walkingGroundAt(p.x, p.y, -.1f, .1f);
        require(skin && deck && std::abs(skin->height - deck->height - .008f) < .001f,
                "Road or path has no backing at its published height");
        const auto underside = world.staticSurface({p.x, -1, p.y}, {p.x, .1f, p.y});
        require(underside && std::abs(deck->height - underside->point.y - thickness) < .001f,
                "Wrong concrete thickness at a crossing approach");
    };
    // The west road is 6 m wide and the east road is 8 m. Both the paving
    // and solid slab must accommodate the wider approach across the water.
    require(!roads.groundAt(-1, 3.95f, -1, 1), "Fixture west road should be narrower than the bridge");
    for (float x : {-2.f, 0.f, 2.f})
        for (float z : {-3.95f, 0.f, 3.95f}) supported({x, z}, .60f);
    // A cycleway turns onto a wider gravel footway halfway up the east bank.
    const glm::vec2 side = glm::normalize(glm::vec2(5, 3));
    for (float width : {-1.18f, 0.f, 1.18f}) supported(glm::vec2(2.5f, 25.5f) + width * side, .30f);
    supported({0, 28}, .30f);
    // Outside the two angled end caps, the exposed wedge now has the finish
    // of the wider gravel path. Physics still comes from the slab beneath it.
    const glm::vec2 seam(1.2f, 28.35f);
    require(!roads.groundAt(seam.x, seam.y, -1, 1), "Fixture must have a gap between the original way ends");
    const auto finish = paved.groundAt(seam.x, seam.y, -1, 1);
    const auto backing = world.walkingGroundAt(seam.x, seam.y, -.1f, .1f);
    require(finish && backing && std::abs(finish->height - backing->height - .008f) < .001f,
            "The path joint lacks its pavement or its concrete backing");
    std::vector<int> gravel;
    for (const auto& draw : model.draws)
        if (draw.name == "roads_gravel") gravel.push_back(model.primitives.at(draw.primitive).material);
    require(gravel.size() == 2 && gravel[0] == gravel[1], "Path joint did not reuse the original gravel material");
    const auto bend = walk({-14, 0, 28}, {1, 28}, world);
    const auto exit = walk(bend, {4, 23}, world);
    require(std::abs(bend.y) < .02f && std::abs(exit.y) < .02f, "Walking across the path dropped into the channel");
}

void checkBankEdge() {
    auto ground = [](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        viewer::Model model;
        model.primitives.push_back({{{a}, {b}, {c}}, {0, 1, 2}});
        model.draws.push_back({0, glm::mat4(1), "terrain"});
        return viewer::CollisionWorld(model);
    };
    const auto old = ground({5, 0, 5}, {5, 0, 0}, {0, 0, 5});
    const auto bank = ground({0, -2, 0}, {5, 0, 0}, {0, 0, 5});
    // At (4,1) the two triangles meet along their diagonal. Rounding the 4/5
    // barycentric weight must not extend the bank plane onto the dry side.
    const glm::vec2 edge(4, 1), dry(4, 4);
    require(viewer::waterBankProfile(edge, dry, old, bank).empty() &&
            viewer::waterBankProfile(dry, edge, old, bank).empty(), "Bank plane extended past its triangle");
}

void checkHandrails(const viewer::Model& model, const viewer::CollisionWorld& world) {
    bool green = false, open = false;
    for (const auto& draw : model.draws) {
        if (draw.name.rfind("bridge_handrails_", 0) != 0) continue;
        const auto& material = model.materials.at(model.primitives.at(draw.primitive).material);
        require(draw.fence && material.alphaMode == "MASK" && material.doubleSided && material.minifiedAlphaCutoff > 0,
                "Bridge handrail lost its two-sided fence mask");
        const auto& pixels = model.images.at(model.textures.at(material.baseColorTexture).image).rgba;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i + 3] == 0) open = true;
            else if (pixels[i + 1] > pixels[i] && pixels[i + 1] > pixels[i + 2] && pixels[i + 1] < 100) green = true;
        }
    }
    require(green && open, "Missing dark green paint or openings on the bridge railing");
    struct Span { float z, width; };
    for (float side : {-1.f, 1.f}) {
        // Check the thin strip outside the walking surface on both kinds of span.
        for (const auto& [z, width] : {Span{0, 4}, Span{-22, 1}}) {
            auto clear = [&](float y) {
                return world.lineOfSight({-2, y, z + side * width}, {-2, y, z + side * (width + .3f)});
            };
            require(!clear(.02f) && !clear(1.05f), "Deck edge missing its handrail");
            require(clear(1.15f) && clear(-1), "Handrail floats or obstructs the channel");
        }
        const auto stop = viewer::moveZombieBody({0, 0, 0}, {0, 0, side * 6}, world);
        require(side * stop.feet.z > 3.5f && side * stop.feet.z < 4.3f && std::abs(stop.feet.y) < .02f,
                "Zombie could leave the bridge through a railing or could not reach its edge");
    }
}

void checkBarriers(const viewer::Model& model, const viewer::CollisionWorld& world) {
    // Both endpoints of the long fence are on dry land. Its middle must reach
    // the streambed, including changes in slope between the original posts.
    struct Barrier { float z, height; };
    for (const auto& [z, height] : {Barrier{-36, 1.5f}, Barrier{-44, .75f}, Barrier{-22.9f, .75f}}) {
        for (float x = -11.88f; x < 12; x += .23f) {
            const auto floor = world.walkingGroundAt(x, z, -10, 1);
            require(floor.has_value(), "Missing support below barrier");
            auto blocked = [&](float offset) {
                const float y = floor->height + offset;
                return !world.lineOfSight({x, y, z - .04f}, {x, y, z + .04f});
            };
            require(blocked(.015f) && blocked(height - .015f), "Barrier does not reach from support to its full height");
            require(!blocked(height + .015f), "Barrier floats above its support");
        }
    }
    for (float x : {-5.1f, -4.f, -2.9f}) {
        const auto floor = world.walkingGroundAt(x, -40, -10, 1);
        require(floor.has_value(), "Missing bank at gate");
        const float y = floor->height + .6f;
        require(world.lineOfSight({x, y, -40.05f}, {x, y, -39.95f}) == (x == -4),
                "Fitting the fence changed the mapped gate opening");
    }
    // The fence climbs the steep bank in the last 15 cm before the path gate.
    for (float x : {1.70f, 1.76f, 1.83f, 1.87f, 3.33f, 3.37f}) {
        const auto floor = world.groundAt(x, -75, -5, 1, true);
        require(floor.has_value(), "Missing steep bank below gate");
        for (float h : {.02f, 1.48f, 1.52f}) {
            const float y = floor->height + h;
            const bool clear = world.lineOfSight({x, y, -75.02f}, {x, y, -74.98f});
            require(clear == (h > 1.5f || (x > 1.85f && x < 3.35f)), "Fence skipped the bank lip or blocked the path");
        }
    }
    // This rail runs off the side of a slab. Probe across it on each side of
    // the edge, including the air above the bed and below the slab.
    auto clear = [&](float z, float y) { return world.lineOfSight({.9f, y, z}, {1.1f, y, z}); };
    require(clear(-21, -2.6f) && !clear(-21, .4f), "Guardrail on the deck blocks the underpass");
    require(clear(-20.8f, -1.15f) && !clear(-20.8f, -2.6f), "Guardrail leaving the deck spans the air beside it");

    std::size_t fittedVertices = 0;
    for (const auto& draw : model.draws) {
        if (!draw.fence) continue;
        for (const auto& v : model.primitives.at(draw.primitive).vertices) {
            const auto p = draw.transform * glm::vec4(v.position, 1);
            if (std::abs(p.z + 36) > .001f) continue;
            require(std::abs(v.uv.x - (p.x + 16) / 2.5f) < .001f, "Fence texture or post spacing changed");
            ++fittedVertices;
        }
    }
    require(fittedVertices > 4, "Long fence panel missed the new bank profile");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected the water fixture directory");
    checkBankEdge();
    const auto town = std::filesystem::path(argv[1]) / "town.glb";
    auto model = viewer::loadModel(town);
    const auto roads = publishedRoads(model);
    const auto water = town.parent_path() / "water.glb";
    bool staleRejected = false;
    try { viewer::applyWaterLayer(model, water, water); }
    catch (const std::runtime_error&) { staleRejected = true; }
    require(staleRejected, "Accepted a companion for a different map");
    auto rails = viewer::loadGuardrailLayer(town.parent_path() / "guardrails.glb", town);
    viewer::appendStaticModel(model, std::move(rails.model));
    const auto fence = std::find_if(model.draws.begin(), model.draws.end(), [](const auto& d) { return d.fence; });
    require(fence != model.draws.end(), "Missing fixture fence");
    auto dryFence = *fence;
    // Keep even the panel at z = -75 beyond the south end of the creek.
    dryFence.transform[3].z += 142;
    const auto dryIndices = model.primitives.at(dryFence.primitive).indices;
    model.draws.push_back(dryFence);
    viewer::TreeLayer trees;
    auto& tree = trees.instances.emplace_back();
    tree.transform[3] = {0, 0, 10, 1};
    tree.boundsMax.y = 5;
    const auto ground = std::find_if(model.draws.begin(), model.draws.end(),
        [](const auto& draw) { return draw.name == "terrain"; });
    require(ground != model.draws.end(), "Missing fixture terrain");
    const auto terrain = ground->primitive;
    const auto originalVertices = model.primitives.at(terrain).vertices.size();
    const auto stride = model.primitives.at(terrain).indices.at(1);
    viewer::applyWaterLayer(model, water, town, &trees);
    require(model.terrainPatch && model.terrainPatch->primitive == terrain &&
            model.terrainPatch->originalVertices == originalVertices && model.terrainPatch->gridStride == stride &&
            originalVertices < model.primitives.at(terrain).vertices.size(),
            "Water patch lost the layout of the original terrain vertices");
    require(model.primitives.at(dryFence.primitive).indices == dryIndices,
            "Fitting a creek fence also changed its shared dry-land instance");
    require(tree.transform[3].y < -2.9f && std::abs(tree.boundsMax.y - tree.transform[3].y - 5) < .001f,
            "Tree roots or their visibility bounds floated above the creek");
    viewer::CollisionWorld world(model);
    checkApproaches(model, roads, world);
    checkHandrails(model, world);
    checkBarriers(model, world);
    struct Deck { float z, thickness, halfWidth; };
    for (const auto& [z, thickness, halfWidth] : {Deck{0, .60f, 4.30f}, Deck{-22, .30f, 1.15f}}) {
        const auto column = world.waterColumn(0,z);
        require(column && std::abs(column->depth()-.35f) < .02f && glm::length(column->surface.current) > .4f,
                "Missing mapped current or bed under a crossing");
        require(world.water().immersion({0,0,z}) == 0, "Dry bridge registered as submerged");
        const auto bed = world.walkingGroundAt(0, z, -10, -1);
        require(bed && bed->terrain && bed->height < -2.9f, "Original terrain or water blocks the creek bed");
        const auto top = world.groundAt(0, z, -1, 1, true);
        require(top && top->terrain && std::abs(top->height) < .02f, "Missing road ground for vehicles and spawns");
        const auto bottom = world.staticSurface({0, bed->height + .02f, z}, {0, 1, z});
        require(bottom && std::abs(top->height - bottom->point.y - thickness) < .005f, "Wrong slab thickness");
        require(bottom->point.y - bed->height >= 1.9f, "Standing capsule cannot pass under the slab");
        require(world.walkingGroundAt(0, z + halfWidth - .02f, -1, 1).has_value(), "Missing concrete overhang");
        require(!world.walkingGroundAt(0, z + halfWidth + .02f, -1, 1), "Slab extends beyond the specified overhang");
    }
    const auto bed = walk({-15, 0, 10}, {0, 10}, world);
    require(bed.y < -2.9f, "Zombie stood on the water surface");
    const auto farBank = walk(bed, {15, 10}, world);
    require(std::abs(farBank.y) < .02f, "Zombie failed to climb back onto dry land");
    const auto channel = walk(farBank, {0, 10}, world);
    const auto underBoth = walk(channel, {0, -32}, world);
    require(underBoth.y < -2.9f, "Zombie climbed onto an overhead crossing");
    require(std::abs(walk(underBoth, {-15, -32}, world).y) < .02f, "Zombie failed to exit on the other bank");
    require(std::abs(walk({-15, 0, 0}, {15, 0}, world).y) < .02f, "Road crossing is impassable");

    // The path overlaps the mapped wet edge by 15 cm. Hold the full path
    // on dry ground, steepen only that side, and leave the open bank usable.
    for (const auto& face : world.staticFaces({1.9f, -1, -85}, {3.3f, 1, -60}, false))
        require(!face.hardSurface, "Parallel path received a bridge slab");
    for (float z = -85; z <= -60; z += 1) {
        for (float x : {1.86f, 2.6f, 3.34f}) {
            const auto path = roads.groundAt(x, z, -1, 1);
            const auto ground = world.walkingGroundAt(x, z, -5, 1);
            require(path && ground && ground->terrain && std::abs(path->height - ground->height) < .002f,
                    "Path floats above the bank");
        }
        const auto channel = world.waterColumn(0, z);
        const auto wall = world.groundAt(1.5f, z, -5, 1);
        const auto dry = world.walkingGroundAt(4, z, -5, 1);
        require(channel && std::abs(channel->depth() - .35f) < .02f && wall && wall->height < -2.6f,
                "Parallel path dammed or displaced the creek");
        require(dry && std::abs(dry->height) < .002f, "Trench continued behind the path");
    }
    const auto creek = walk({-12, 0, -70}, {0, -70}, world);
    require(creek.y < -2.9f && std::abs(walk(creek, {-12, -70}, world).y) < .05f,
            "Zombie cannot exit on the open bank");
    require(std::abs(walk({2.6f, 0, -60}, {2.6f, -85}, world).y) < .005f,
            "Zombie cannot follow the bank path");
    viewer::FPSController walker;
    require(walker.spawn({2.6f, 2, -60}, world), "Player could not spawn on the trail");
    viewer::FPSInput along;
    along.forward = 1;
    along.yawDegrees = -90;
    for (int i = 0; i < 1200 && walker.feet().z > -85; ++i)
        walker.update(walker.config().fixedDt, along, world);
    require(walker.feet().z <= -85 && std::abs(walker.feet().y) < .005f, "Player could not follow the trail");

    viewer::FPSController player;
    require(player.spawn({23, 1, 6}, world), "Player could not enter the shallow ditch");
    viewer::FPSInput input;
    input.toggleProne = true;
    player.update(player.config().fixedDt, input, world);
    input.toggleProne = false;
    input.forward = 1;
    for (int i = 0; i < 2400 && player.feet().z > -6; ++i)
        player.update(player.config().fixedDt, input, world);
    require(player.stance() == viewer::PlayerStance::Prone && player.feet().z <= -6 && player.feet().y < -1,
            "Prone player could not crawl through the shallow road crossing");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
