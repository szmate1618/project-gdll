#include "collision_world.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void triangle(viewer::Primitive& p, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    const auto start = static_cast<std::uint32_t>(p.vertices.size());
    for (const auto point : {a, b, c}) { viewer::Vertex v; v.position = point; p.vertices.push_back(v); }
    p.indices.insert(p.indices.end(), {start, start + 1, start + 2});
}

void floor(viewer::Primitive& p, float x0, float z0, float x1, float z1, float y, bool upward = true) {
    const glm::vec3 a(x0, y, z0), b(x0, y, z1), c(x1, y, z1), d(x1, y, z0);
    if (upward) { triangle(p, a, b, c); triangle(p, a, c, d); }
    else { triangle(p, a, c, b); triangle(p, a, d, c); }
}

void draw(viewer::Model& model, viewer::Primitive p, const std::string& name = "",
          glm::mat4 transform = glm::mat4(1)) {
    model.draws.push_back({model.primitives.size(), transform, name});
    model.primitives.push_back(std::move(p));
}

void addGround(viewer::Model& model, float size = 20) {
    viewer::Primitive p; floor(p, -size, -size, size, size, 0);
    draw(model, std::move(p), "terrain");
}

void addBox(viewer::Model& model, const std::string& name = "") {
    viewer::Primitive p;
    floor(p, -2, -2, 2, 2, -0.1f, false);
    floor(p, -2, -2, 2, 2, 4);
    const glm::vec3 a(-2, -0.1f, -2), b(-2, -0.1f, 2), c(2, -0.1f, 2), d(2, -0.1f, -2);
    const glm::vec3 up(0, 4.1f, 0);
    for (const auto& edge : {std::make_pair(a, b), std::make_pair(b, c), std::make_pair(c, d), std::make_pair(d, a)}) {
        triangle(p, edge.first, edge.first + up, edge.second + up);
        triangle(p, edge.first, edge.second + up, edge.second);
    }
    draw(model, std::move(p), name);
}

void stableFaceIds() {
    viewer::Model model;
    viewer::Primitive mesh;
    // Alternate distant locations in the input so adjacent leaf slots do
    // not have consecutive source IDs. Each square also has a shared seam.
    for (int i = 0; i < 32; ++i) {
        const float x = float((i * 13) % 32) * 4;
        floor(mesh, x, 0, x + 1, 1, float(i));
    }
    draw(model, std::move(mesh), "terrain");
    const viewer::CollisionWorld world(model);
    const auto faces = world.staticFaces({-1,-1,-1}, {130,32,2});
    require(faces.size() == 64 && world.stats().bvhNodes > 1, "Missing spatially sorted faces");
    const auto& original = model.primitives.front();
    for (const auto& face : faces) {
        require(face.index < faces.size(), "Invalid source face index");
        for (std::size_t i = 0; i < 3; ++i)
            require(face.vertices[i] == original.vertices.at(original.indices.at(3 * face.index + i)).position,
                    "BVH leaf order changed a physics face ID or winding");
        const auto p = face.vertices[0];
        const auto hit = world.groundAt(p.x, p.z, p.y, p.y);
        require(hit && hit->height == p.y, "Exact triangle boundary was lost");
    }
}

void flatGroundAndContacts() {
    viewer::Model model; addGround(model);
    const viewer::CollisionWorld world(model);
    const auto hit = world.groundAt(0, 0, -1, 1);
    require(hit && std::abs(hit->height) < 1e-6f && hit->normal.y > 0.999f, "Ground height and normal");
    require(!world.groundAt(0, 0, 0.2f, 1), "Respect bounded vertical query");
    require(!world.groundAt(30, 0, -1, 1), "Respect finite terrain extent");
    require(world.contacts({0, 0.02f, 0}, 0.3f, 1.8f).empty(), "Clear capsule should not collide");
    auto contacts = world.contacts({0, -0.08f, 0}, 0.3f, 1.8f);
    require(!contacts.empty(), "Capsule penetrates floor");
    require(contacts[0].normal.y > 0.999f && std::abs(contacts[0].depth - 0.08f) < 1e-4f, "Floor penetration depth and normal");
    require(!world.contacts({0, 0.02f, 0}, 0.3f, 1.8f, 0.03f).empty(), "Contact skin adds query reach");
    const auto spawn = world.findSpawn({0, 8, 0}, 1.7f, 0.3f, 1.8f, 45);
    require(spawn && spawn->y >= 0 && spawn->y < 0.02f, "Spawn lands on ground below camera");
    require(world.stats().triangles == 2 && world.stats().terrainTriangles == 2 && world.stats().bvhNodes == 1, "Collision counts");
    require(world.debugLines({0, 0, 0}).size() == 12, "Triangle debug lines");
    viewer::Primitive overlay;
    floor(overlay, -1, -1, 1, 1, .1f);
    draw(model, std::move(overlay), "building_test_windows");
    model.draws.back().detailDistance = 120;
    const viewer::CollisionWorld decorated(model);
    require(decorated.stats().triangles == 2 && decorated.stats().buildings == 0,
            "Facade overlays must not add collision triangles or building groups");
    const auto decoratedGround = decorated.groundAt(0, 0, -1, 1);
    require(decoratedGround && std::abs(decoratedGround->height) < 1e-6f,
            "Facade overlays must not affect ground queries");
    model.draws.back().lowDetail = true;
    const viewer::CollisionWorld withLowDetail(model);
    require(withLowDetail.stats().triangles == 4,
            "Original low-detail walls must stay in physics even when hidden by rendering");
}

void wallsCornersAndSolidSpawn() {
    viewer::Model model; addGround(model); addBox(model);
    const viewer::CollisionWorld world(model);
    const auto contacts = world.contacts({2.2f, 0.1f, 0}, 0.3f, 1.8f);
    require(!contacts.empty() && contacts[0].normal.x > 0.999f && std::abs(contacts[0].depth - 0.1f) < 1e-4f,
            "Capsule side against vertical wall");
    const auto corner = world.contacts({2.15f, 0.1f, 2.15f}, 0.3f, 1.8f);
    require(!corner.empty() && corner[0].normal.x > 0.6f && corner[0].normal.z > 0.6f,
            "Rounded capsule produces diagonal corner response");
    require(world.insideBuilding({0, 0, 0}, 0.3f, 1.8f), "Detect enclosed interior without touching walls");
    require(!world.insideBuilding({0, 4.01f, 0}, 0.3f, 1.8f), "Standing on roof is outside volume");
    require(!world.insideBuilding({3, 0, 0}, 0.3f, 1.8f), "Outside volume");
    const auto spawn = world.findSpawn({0, 10, 0}, 1.7f, 0.3f, 1.8f, 45);
    require(spawn && !world.insideBuilding(*spawn, 0.3f, 1.8f) && spawn->y < 0.1f &&
            (std::abs(spawn->x) > 2.3f || std::abs(spawn->z) > 2.3f), "Move spawn from building onto nearby terrain");
    viewer::Model onlyBox; addBox(onlyBox);
    const viewer::CollisionWorld generic(onlyBox);
    const auto roofSpawn = generic.findSpawn({0, 10, 0}, 1.7f, 0.3f, 1.8f, 45);
    require(roofSpawn && roofSpawn->y > 4 && roofSpawn->y < 4.02f, "Unnamed cube is usable generic support");
    onlyBox.draws[0].transform = glm::scale(glm::mat4(1), glm::vec3(-1, 1, 1));
    const viewer::CollisionWorld mirrored(onlyBox);
    const auto mirroredGround = mirrored.groundAt(0, 0, -1, 10);
    require(mirroredGround && std::abs(mirroredGround->height - 4) < 1e-5f, "Mirrored nodes preserve rendered support orientation");
}

void wallClearanceIsOptIn() {
    viewer::Model model;
    addGround(model);
    addBox(model, "building_test_walls");
    const viewer::CollisionWorld world(model);
    require(world.contacts({2.33f, .1f, 0}, .3f, 1.8f).empty(),
            "Ordinary/player contacts must retain the original wall distance");
    const auto padded = world.contacts({2.33f, .1f, 0}, .3f, 1.8f, 0, .05f);
    require(!padded.empty() && std::abs(padded[0].depth - .02f) < .0001f && padded[0].normal.x > .999f,
            "Wall clearance must find faces outside the ordinary capsule's BVH query and add exactly 5 cm");
    require(world.contacts({2.351f, .1f, 0}, .3f, 1.8f, 0, .05f).empty(),
            "Wall clearance must stop at the requested margin");
    require(world.contacts({0, 4.02f, 0}, .3f, 1.8f, 0, .05f).empty() &&
            world.contacts({4, .02f, 0}, .3f, 1.8f, 0, .05f).empty(),
            "Horizontal building caps and terrain must not receive wall clearance");
    const viewer::CollisionWorld trunkWorld(viewer::Model{}, {{{0, 0, 0}, .15f, 4}});
    require(trunkWorld.contacts({.47f, .1f, 0}, .3f, 1.8f, 0, .05f).empty(),
            "Wall clearance must not inflate trunk contacts");
}

void courtyardRemainsOpen() {
    viewer::Model model; addGround(model);
    viewer::Primitive roof, base;
    // Four strips form a concave ring with a real courtyard hole [-1, 1]^2.
    for (const auto bounds : {glm::vec4(-3, -3, -1, 3), glm::vec4(1, -3, 3, 3),
                              glm::vec4(-1, -3, 1, -1), glm::vec4(-1, 1, 1, 3)}) {
        floor(roof, bounds.x, bounds.y, bounds.z, bounds.w, 4);
        floor(base, bounds.x, bounds.y, bounds.z, bounds.w, -0.1f, false);
    }
    draw(model, std::move(roof), "building_courtyard_roof");
    draw(model, std::move(base), "building_courtyard_walls");
    const viewer::CollisionWorld world(model);
    require(world.stats().buildings == 1 && world.stats().buildingTriangles == 16, "Group roof and walls by building name");
    require(!world.insideBuilding({0, 0, 0}, 0.3f, 1.8f), "Courtyard must not be filled by a building AABB");
    require(world.insideBuilding({2, 0, 0}, 0.3f, 1.8f), "Ring footprint is solid below roof");
    const auto spawn = world.findSpawn({0, 8, 0}, 1.7f, 0.3f, 1.8f, 45);
    require(spawn && std::abs(spawn->x) < 1e-6f && std::abs(spawn->z) < 1e-6f, "Valid courtyard spawn should remain local");
}

void transformedSlopeAndCeiling() {
    viewer::Model model;
    viewer::Primitive p;
    triangle(p, {-5, -5, 0}, {5, -5, 0}, {5, 5, 0});
    triangle(p, {-5, -5, 0}, {5, 5, 0}, {-5, 5, 0});
    auto transform = glm::translate(glm::mat4(1), glm::vec3(7, 2, -3));
    transform = glm::rotate(transform, glm::radians(-70.0f), glm::vec3(1, 0, 0));
    draw(model, std::move(p), "terrain", transform);
    viewer::Primitive ceiling; floor(ceiling, 0, -10, 15, 10, 6, false);
    draw(model, std::move(ceiling));
    const viewer::CollisionWorld world(model);
    const auto ground = world.groundAt(7, -3, -10, 10);
    require(ground && std::abs(ground->height - 2) < 1e-4f && ground->normal.y > 0.93f && ground->normal.y < 0.95f,
            "Ground uses transformed coordinates and geometric slope; ceiling is not support");
    const auto spawn = world.findSpawn({7, 9, -3}, 1.7f, 0.3f, 1.8f, 45);
    require(spawn && world.contacts(*spawn, 0.3f, 1.8f).empty(), "Slope spawn accounts for capsule tangency");
    require(!world.findSpawn({7, 9, -3}, 1.7f, 0.3f, 1.8f, 10), "Spawn respects maximum slope");
    const auto contacts = world.contacts({7, 4.3f, -3}, 0.3f, 1.8f);
    require(!contacts.empty() && contacts[0].normal.y < -0.999f, "Ceiling collision prevents rising capsule");
}

void cachedWalkingGround() {
    viewer::Model model; addGround(model);
    viewer::Primitive slope;
    triangle(slope, {-4,-1,-4}, {-4,-1,4}, {4,1,4});
    triangle(slope, {-4,-1,-4}, {4,1,4}, {4,1,-4});
    draw(model, std::move(slope), "terrain");
    viewer::Primitive platform; floor(platform, .1f, -.4f, 3, .4f, .25f);
    draw(model, std::move(platform));
    viewer::Primitive cap; floor(cap, -.2f, -.2f, .2f, .2f, .4f, false);
    draw(model, std::move(cap), "building_cache_walls");
    viewer::Primitive ceiling; floor(ceiling, -2, -2, 2, 2, .5f, false);
    draw(model, std::move(ceiling));
    viewer::CollisionWorld world(model);
    viewer::WalkingGroundCache cache;
    const auto compare = [&](const viewer::CollisionWorld& scene, float x, float z, float lo, float hi) {
        const auto expected=scene.walkingGroundAt(x,z,lo,hi);
        const auto actual=scene.walkingGroundAt(x,z,lo,hi,&cache);
        require(bool(expected)==bool(actual),"Cached ground changed support availability");
        if (expected) require(expected->height==actual->height && expected->normal==actual->normal &&
                              expected->terrain==actual->terrain,"Cached ground changed the highest surface or seam normal");
    };
    for (const float x : {-.3f,-.1f,0.f,.1f,.2f,.4f,.6f,1.f,3.9f,4.1f,30.f,0.f})
        for (const float z : {-.3f,0.f,.3f,x})
            for (const float hi : {-.1f,0.f,.2f,.3f,.45f,1.f}) {
                compare(world,x,z,-10,hi);
                compare(world,x,z,.15f,hi);
            }
    compare(world,0,0,-10,1);
    const auto capHit=world.walkingGroundAt(0,0,-10,1,&cache);
    require(capHit && capHit->height==.4f,"Cached walking must support downward foundation caps but exclude ceilings");
    // Cache reuse must follow the immutable geometry through moves, then
    // invalidate on replacement even if the CollisionWorld address is unchanged.
    viewer::CollisionWorld moved(std::move(world));
    compare(moved,0,0,-10,1);
    world=viewer::CollisionWorld(viewer::Model{});
    compare(world,0,0,-10,1);
    world=viewer::CollisionWorld(model);
    compare(world,0,0,-10,1);
    viewer::Model dense;
    viewer::Primitive layers;
    for(int i=0;i<25;++i) floor(layers,-1,-1,1,1,i*.01f);
    draw(dense,std::move(layers));
    const viewer::CollisionWorld overflow(dense);
    for (const float hi : {.1f,.15f,1.f}) compare(overflow,0,0,-10,hi);
    require(!world.walkingGroundAt(std::numeric_limits<float>::quiet_NaN(),0,-1,1,&cache),
            "Cached ground accepted nonfinite coordinates");
}

void largeCoordinateNearEdgeContact() {
    viewer::Model model;viewer::Primitive surface;
    triangle(surface,{-4,1.6f,-4},{-4,1.6f,4},{4,-1.6f,4});
    triangle(surface,{-4,1.6f,-4},{4,-1.6f,4},{4,-1.6f,-4});
    draw(model,std::move(surface),"terrain",glm::translate(glm::mat4(1),{3000,0,-3000}));
    const viewer::CollisionWorld world(model);
    const auto contacts=world.contacts({0x1.7682e6p+11f,0x1.85423cp+0f,-0x1.774488p+11f},.3f,1.8f,.002f,.05f);
    require(contacts.size()==1 && contacts[0].point.x==2996.f && contacts[0].normal.x>.375f,
            "A near-edge face shortcut changed the kilometer-scale contact minimum");
}

void degenerateAndEmptyGeometry() {
    viewer::Model model; viewer::Primitive p;
    triangle(p, {0, 0, 0}, {1, 0, 0}, {2, 0, 0});
    draw(model, std::move(p));
    const viewer::CollisionWorld world(model);
    require(world.stats().triangles == 0 && world.stats().skippedDegenerateTriangles == 1, "Skip degenerate triangles");
    require(!world.findSpawn({0, 0, 0}, 1.7f, 0.3f, 1.8f, 45), "Empty worlds have no spawn");
    require(world.contacts({0, 0, 0}, 0.3f, 1.8f).empty(), "Empty collision query");
}

void visibilitySegments() {
    viewer::Model model;
    addGround(model);
    viewer::Primitive wall;
    triangle(wall, {-2, 0, 0}, {2, 0, 0}, {2, 3, 0});
    triangle(wall, {-2, 0, 0}, {2, 3, 0}, {-2, 3, 0});
    // Exercise the same scene-node transforms used by rendering/collision.
    draw(model, std::move(wall), "wall", glm::translate(glm::mat4(1), {7, 0, 5}));
    const viewer::CollisionWorld world(model, {{{12, 0, 5}, 0.5f, 4}});
    require(!world.lineOfSight({7, 1, 0}, {7, 1, 10}) &&
            !world.lineOfSight({7, 1, 10}, {7, 1, 0}), "Transformed wall blocks sight from both sides");
    require(world.lineOfSight({7, 1, 0}, {7, 1, 4}), "A wall beyond the target is not a blocker");
    require(world.lineOfSight({7, 4, 0}, {7, 4, 10}), "Sight passes above a low wall");
    require(world.lineOfSight({4, 1, 0}, {4, 1, 10}), "Sight passes beside a wall");
    require(world.lineOfSight({0, 1.65f, 0}, {0, 0, 10}), "Target ground contact does not hide the feet");
    require(!world.lineOfSight({0, 1, 0}, {0, -1, 10}), "Terrain between endpoints blocks sight");
    require(!world.lineOfSight({12, 1, 0}, {12, 1, 10}), "Trunk capsules block sight through their body");
    require(!world.lineOfSight({12, 3.8f, 0}, {12, 3.8f, 10}), "Rounded trunk cap blocks sight");
    require(world.lineOfSight({12, 4.1f, 0}, {12, 4.1f, 10}), "Sight clears the trunk cap");
    require(!world.lineOfSight({12, 1, 5}, {12, 1, 10}), "Origin inside a trunk is occluded");
    require(world.lineOfSight({12.6f, 1, 0}, {12.6f, 1, 10}), "Trunk bounds do not cause false occlusion");
    require(!world.lineOfSight({6, 1, 5}, {8, 1, 5}), "Coplanar sight through a wall is blocked");
    require(world.lineOfSight({0, 1, 0}, {0, 1, 0}), "Coincident points have clear sight");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    require(!world.lineOfSight({nan, 0, 0}, {0, 0, 0}), "Invalid sight endpoints fail closed");
    const viewer::CollisionWorld empty(viewer::Model{});
    require(empty.lineOfSight({0, 0, 0}, {0, 0, 100}), "Empty world has unobstructed sight");
}

void disabledFencesRemoveBarriers() {
    viewer::Model model;
    addGround(model);
    viewer::Primitive panel;
    triangle(panel, {-2, 0, 0}, {2, 0, 0}, {2, 2, 0});
    triangle(panel, {-2, 0, 0}, {2, 2, 0}, {-2, 2, 0});
    draw(model, std::move(panel), "fences_chain_link");
    model.draws.back().fence = true;
    const viewer::CollisionWorld enabled(model);
    require(!enabled.contacts({0, .05f, .1f}, .3f, 1.8f).empty(), "Enabled fence must block walking");
    require(!enabled.lineOfSight({0, 1, -1}, {0, 1, 1}), "Enabled fence must block perception");
    require(viewer::removeFenceDraws(model) == 1, "Fence draw removal failed");
    const viewer::CollisionWorld disabled(model);
    require(disabled.contacts({0, .05f, .1f}, .3f, 1.8f).empty(), "Disabled fence left an invisible barrier");
    require(disabled.lineOfSight({0, 1, -1}, {0, 1, 1}), "Disabled fence still blocks perception");
    require(disabled.stats().terrainTriangles == 2, "Disabling fences removed the terrain");
}

}  // namespace

int main() {
    try {
        stableFaceIds(); flatGroundAndContacts(); wallsCornersAndSolidSpawn(); wallClearanceIsOptIn(); courtyardRemainsOpen();
        transformedSlopeAndCeiling(); cachedWalkingGround(); largeCoordinateNearEdgeContact(); degenerateAndEmptyGeometry(); visibilitySegments();
        disabledFencesRemoveBarriers();
        std::cout << "Collision world tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Collision world test failed: " << error.what() << '\n';
        return 1;
    }
}
