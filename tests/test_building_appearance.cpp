#include "building_appearance.hpp"
#include "building_batch.hpp"
#include "building_geometry.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void addBuilding(Model& model, const std::string& id, const std::string& type) {
    // A diagonal, ten-metre wall with the main floor above its bottom.
    auto world = glm::translate(glm::mat4(1), {20, 7, 30});
    world = glm::rotate(world, glm::radians(35.f), glm::vec3(0, 1, 0));
    world = glm::scale(world, {2, 1, 1});
    const auto face = [&](const char* suffix, float bottom, float top) {
        Primitive mesh;
        mesh.material = 0;
        mesh.vertices = {{{0,bottom,0}, {0,0,1}}, {{5,bottom,0}, {0,0,1}},
                         {{5,top,0}, {0,0,1}}, {{0,top,0}, {0,0,1}}};
        mesh.indices = {0,1,2, 0,2,3};
        model.draws.push_back({model.primitives.size(), world, id + suffix});
        model.primitives.push_back(mesh);
    };
    model.buildingUses[id].type = type;
    face("_walls", -2, 6);
    model.draws.back().lowDetail = true;
    model.draws.back().detailGroup = id;
    model.draws.back().detailDistance = 120;
    model.draws.back().buildingFloor = 7.f;
    face("_detailed_walls", -2, 6);
    model.draws.back().detailGroup = id;
    model.draws.back().detailDistance = 120;
    face("_roof", 6, 6.1f);
}

void checkFinishes() {
    Model model;
    model.materials.emplace_back();
    const std::pair<const char*, WallFinish> cases[] = {
        {"house", WallFinish::Plaster}, {"apartments", WallFinish::Panels},
        {"industrial", WallFinish::Cladding}, {"garage", WallFinish::Blocks},
        {"yes", WallFinish::Plaster}, {"warehouse", WallFinish::Cladding},
        {"garages", WallFinish::Blocks}
    };
    for (const auto& entry : cases) addBuilding(model, std::string("building_") + entry.first, entry.first);
    const auto original = model;
    prepareBuildingAppearance(model);
    require(model.textures.size() == 1 && model.images.size() == 1, "Wall finishes must share one tile");
    const auto& pattern = model.images.front();
    require(pattern.rgba.size() == std::size_t(pattern.width * pattern.height * 4) && pattern.width > 0,
            "The wall tile must have complete RGBA data");
    const auto& texture = model.textures.front();
    require(texture.wrapS == 10497 && texture.wrapT == 10497, "Wall texture must repeat in both directions");
    const auto batches = buildWallBatches(model, ModelVisibility(model));
    require(batches.meshes.size() == 1, "Different near finishes must retain shared distant batches");
    for (std::size_t i = 0; i < std::size(cases); ++i) {
        const auto& shell = model.primitives[3*i];
        const auto& detail = model.primitives[3*i + 1];
        const auto& near = model.materials.at(detail.material);
        const auto& far = model.materials.at(shell.material);
        require(near.wallFinish == cases[i].second && near.baseColorTexture == 0,
                "Building type selected the wrong finish");
        require(far.wallFinish == WallFinish::None && far.baseColorTexture < 0 &&
                shell.vertices.front().color == detail.vertices.front().color, "Near and far paint must agree");
        const auto& roof = model.primitives[3*i + 2];
        require(std::abs(roof.vertices.front().color.a + detail.vertices.front().color.a - 1.f) < .0001f,
                "The ground footprint must carry the same wear as the walls");
        require(model.draws[3*i + 1].buildingFloor == 7.f && detail.vertices[0].uv.y == 8.f,
                "Transformed walls must retain the main floor and the local roofline");
        require(std::abs(detail.vertices[1].uv.x - detail.vertices[0].uv.x - 3.f) < .001f,
                "Ten metres of diagonal facade must fit three window columns");
    }
    require(model.primitives[1].vertices[0].color.a != model.primitives[13].vertices[0].color.a,
            "Separate plaster buildings must have individual wear");
    require(model.draws.size() == original.draws.size() && model.primitives.size() == original.primitives.size(),
            "Finishes must leave draw and primitive counts unchanged");
    for (std::size_t i = 0; i < model.primitives.size(); ++i) {
        const auto& before = original.primitives[i];
        const auto& after = model.primitives[i];
        require(before.indices == after.indices && before.vertices.size() == after.vertices.size(),
                "Finishes changed wall topology");
        for (std::size_t j = 0; j < before.vertices.size(); ++j)
            require(before.vertices[j].position == after.vertices[j].position &&
                    before.vertices[j].normal == after.vertices[j].normal, "Finishes changed geometry");
    }
}

void checkResidentGeometry() {
    Model model;
    model.materials.emplace_back();
    addBuilding(model, "building_house", "house");
    prepareBuildingAppearance(model);
    auto& wall = model.primitives.at(1);
    wall.vertices[1].normal = {-.6f, 0, .8f};
    wall.vertices[2].normal = {-0.f, 0, 1};
    const auto add = [&](const char* name, unsigned last) {
        Primitive mesh;
        mesh.vertices.resize(last + 1);
        mesh.vertices[last].position = {-.03125f, 4.875f, 4096.125f};
        mesh.indices = {last, 0, 1};
        model.draws.push_back({model.primitives.size(), glm::mat4(1), name, 80});
        model.primitives.push_back(std::move(mesh));
        return model.primitives.size() - 1;
    };
    add("building_house_windows", 65535);
    const auto large = add("building_other_windows", 65536);
    const auto shared = add("building_house_doors", 2);
    model.draws.push_back({shared, glm::mat4(1), "shared"});
    add("building_house_doors", 2);
    const auto unrelated = add("vehicle_doors", 2);
    const auto before = model;
    const ModelVisibility bounds(before);
    compactBuildingGeometry(model);
    compactBuildingGeometry(model);
    const ModelVisibility after(model);
    for (std::size_t i = 0; i < before.primitives.size(); ++i) {
        const auto& original = before.primitives[i];
        const auto& mesh = model.primitives[i];
        const bool finished = original.material >= 0 && before.materials[original.material].wallFinish != WallFinish::None;
        if (i != large && i != shared && i != unrelated) {
            require(mesh.buildingGeometry && !mesh.vertices.capacity() && !mesh.indices.capacity(),
                    "Exclusive building meshes must release both upload arrays");
            require(mesh.buildingGeometry->wallNormals.empty() == !finished, "Only finished walls need normals");
        } else {
            require(!mesh.buildingGeometry && mesh.indices == original.indices,
                    "Keep large, shared and unrelated primitives intact");
        }
        const BuildingMeshView view(mesh);
        require(view.vertexCount() == original.vertices.size() && view.indexCount() == original.indices.size(),
                "Resident mesh changed vertex or triangle counts");
        for (std::size_t j = 0; j < view.indexCount(); ++j) {
            const auto index = original.indices[j];
            require(view.index(j) == index && view.indexedPosition(j) == original.vertices[index].position,
                    "Changed topology or position");
            if (finished)
                require(glm::floatBitsToUint(view.wallNormal(index)) == glm::floatBitsToUint(original.vertices[index].normal),
                        "Changed wall normal");
        }
    }
    require(model.primitives[1].buildingGeometry->wallNormals.size() == 3, "Share only bit-identical wall normals");
    for (std::size_t i = 0; i < model.draws.size(); ++i)
        require(bounds.detailBounds(i).minimum == after.detailBounds(i).minimum &&
                bounds.detailBounds(i).maximum == after.detailBounds(i).maximum, "Changed visibility bounds");
}
} // namespace

int main() {
    try {
        checkFinishes();
        checkResidentGeometry();
        std::cout << "Building finish tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
