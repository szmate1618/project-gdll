#include "procedural_race.hpp"
#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Function> void rejects(Function function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void simpleCircuit(const viewer::RaceScenarioConfig& race) {
    std::vector<glm::dvec2> centers{(glm::dvec2(race.startFinish.a)+glm::dvec2(race.startFinish.b))*.5};
    for (const auto& gate : race.checkpoints) centers.push_back((glm::dvec2(gate.a)+glm::dvec2(gate.b))*.5);
    const auto side = [](glm::dvec2 a, glm::dvec2 b, glm::dvec2 p) {
        const auto edge=b-a, offset=p-a; return edge.x*offset.y-edge.y*offset.x;
    };
    for (std::size_t i=0;i<centers.size();++i) for (std::size_t j=i+2;j<centers.size();++j) {
        if (i==0 && j+1==centers.size()) continue;
        const auto a=centers[i],b=centers[(i+1)%centers.size()],c=centers[j],d=centers[(j+1)%centers.size()];
        require(!(side(a,b,c)*side(a,b,d)<0 && side(c,d,a)*side(c,d,b)<0),
                "Seeded route order must form a simple closed circuit without crossing itself");
    }
}
void geometry(const viewer::ProceduralRace& generated, const viewer::VehicleConfig& vehicle) {
    const auto& model = generated.model; const auto& race = generated.race;
    simpleCircuit(race);
    require(model.boundsMax.x-model.boundsMin.x == 1000 && model.boundsMax.z-model.boundsMin.z == 1000,
            "Procedural landscape must cover its full kilometer-square level");
    require(model.boundsMax.y-model.boundsMin.y > 3, "A fresh landscape needs actual elevation variation");
    require(model.draws.size() >= 2 && model.draws[0].name == "terrain" && model.draws[1].name.rfind("roads_",0) == 0 && model.draws[1].terrainOverlay,
            "Terrain and fitted road draws must preserve collision/minimap classification");
    require(model.images.size()==1 && model.images[0].width>=2 && model.images[0].height>=2 &&
            model.images[0].rgba.size()==std::size_t(model.images[0].width*model.images[0].height*4) &&
            model.materials.at(std::size_t(model.primitives[0].material)).baseColorTexture>=0,
            "The generated terrain needs embedded whole-map imagery");
    double roadArea = 0;
    for (std::size_t primitive = 0; primitive < model.primitives.size(); ++primitive) {
        const auto& mesh = model.primitives[primitive];
        require(mesh.indices.size()%3==0,"Generated surfaces must contain triangles");
        for (const auto& vertex : mesh.vertices) {
            for (int axis = 0; axis < 3; ++axis)
                require(std::isfinite(vertex.position[axis]) && vertex.position[axis]*1024 == std::round(vertex.position[axis]*1024) &&
                        vertex.position[axis]>=model.boundsMin[axis] && vertex.position[axis]<=model.boundsMax[axis],
                        "Generated positions must be finite binary-quantized coordinates within actual model bounds");
            require(std::isfinite(vertex.normal.x) && std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
                    std::abs(glm::length(vertex.normal)-1)<.0001f,"Generated lighting normals are invalid");
            require(vertex.uv.x>=0 && vertex.uv.x<=1 && vertex.uv.y>=0 && vertex.uv.y<=1,
                    "Whole-map texture coordinates must stay inside the image");
        }
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto a = mesh.vertices.at(mesh.indices[i]).position, b = mesh.vertices.at(mesh.indices[i+1]).position,
                       c = mesh.vertices.at(mesh.indices[i+2]).position;
            const auto face = glm::cross(b-a,c-a);
            require(face.y>0,"Generated ground triangles must have consistent upward winding");
            if (primitive) roadArea += double(face.y)*.5;
        }
    }
    require(roadArea>10000 && roadArea<60000,"The closed track needs a finite, usable road width");
    const viewer::CollisionWorld collision(model);
    auto roadModel = model; roadModel.draws.erase(roadModel.draws.begin());
    const viewer::CollisionWorld roadCollision(roadModel,{},nullptr,true);
    const auto ground = [&](float x, float z) {
        const auto value = collision.groundAt(x,z,model.boundsMin.y-1,model.boundsMax.y+1,true);
        require(value.has_value(),"Generated road/grid positions lost terrain support"); return *value;
    };
    for (const auto& vertex : model.primitives[1].vertices) {
        const auto hit = ground(vertex.position.x,vertex.position.z);
        require(std::abs(vertex.position.y-hit.height-4.f/1024)<.0007f,
                "Road clipping must follow the exact rendered terrain triangles plus its documented rendering lift");
        require(hit.normal.y>.97f,"Graded road corridor contains a steep or banked discontinuity");
    }
    require(race.starts.size()==8 && race.checkpoints.size()>=3,"Procedural races need the full starting grid and ordered gates");
    const auto finishEdge = race.startFinish.b-race.startFinish.a;
    float initialHeight = 0;
    for (std::size_t i = 0; i < race.starts.size(); ++i) {
        const auto& start = race.starts[i]; const auto hit = ground(start.position.x,start.position.y);
        if (!i) initialHeight=hit.height;
        require(std::abs(hit.height-initialHeight)<.002f,"All starting cars must share the deliberately level grid");
        const auto offset = start.position-race.startFinish.a;
        require(finishEdge.x*offset.y-finishEdge.y*offset.x<0,"Starting cars must approach the finish from behind");
        const auto rotation = glm::angleAxis(glm::radians(-90.f-start.yawDegrees),glm::vec3(0,1,0));
        for (const float x : {-vehicle.dimensions.x*.5f,0.f,vehicle.dimensions.x*.5f})
            for (const float z : {-vehicle.dimensions.z*.5f,0.f,vehicle.dimensions.z*.5f}) {
                const auto point = glm::vec3(start.position.x,0,start.position.y)+rotation*glm::vec3(x,0,z);
                const auto supported = ground(point.x,point.z);
                const auto road = roadCollision.groundAt(point.x,point.z,model.boundsMin.y-1,model.boundsMax.y+1,true);
                require(road && std::abs(supported.height-hit.height)<.01f && std::abs(road->height-supported.height-4.f/1024)<.0007f,
                        "The complete selected-car footprint must fit on the level road surface at every grid slot");
            }
    }
}
}

int main(int argc, char** argv) {
    try {
        require(viewer::dataSha256("")=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                "Canonical content hashing disagrees with SHA256");
        require(viewer::dataSha256("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                "Canonical content hashing disagrees with SHA256");
        viewer::ProceduralRaceOptions options;
        std::string firstIdentity;
        for (const auto seed : {0u,42u,UINT32_MAX}) {
            options.seed=seed;
            const auto generated=viewer::generateProceduralRace(options);
            geometry(generated,options.vehicle);
            require(generated.geometryFingerprint.size()==64 && generated.geometryFingerprint!=firstIdentity,
                    "Different seeds must create different canonical landscapes and circuits");
            if (!seed) firstIdentity=generated.geometryFingerprint;
            require(viewer::generateProceduralRace(options).geometryFingerprint==generated.geometryFingerprint,
                    "A seed must recreate the complete native geometry and race exactly");
            if (seed==42) require(generated.geometryFingerprint=="b2e23400bf74f5866c8c1155955d681f3a13e83d2d63beaa23d4b1f4da5dca32",
                    "Version-1 canonical content changed or differs across platforms");
            std::cout << "seed " << seed << ": " << generated.geometryFingerprint << '\n';
        }
        if (argc>1) for (const auto* name : {"toyota_corolla_1999.toml","mercedes_benz_s_500_1995.toml","japanese_kei_truck_1990s.toml"}) {
            options.vehicle=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/name);
            options.seed=42;
            const auto generated=viewer::generateProceduralRace(options);
            geometry(generated,options.vehicle);
        }
        if (argc>1) {
            const auto defaultCar=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/"toyota_corolla_1999.toml");
            const auto longCar=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/"mercedes_benz_s_500_1995.toml");
            for (std::uint32_t sample=0;sample<24;++sample) {
                options.seed=sample*0x9e3779b9u;
                options.vehicle=sample%2?longCar:defaultCar;
                geometry(viewer::generateProceduralRace(options),options.vehicle);
            }
        }
        options.laps=0; rejects([&]{viewer::generateProceduralRace(options);},"Zero-lap procedural races were accepted");
        options.laps=3; options.playerCount=9; rejects([&]{viewer::generateProceduralRace(options);},"Unbounded procedural starting grids were accepted");
        std::cout << "Seeded terrain, closed clipped track, collision support, canonical identity and full car grids passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
