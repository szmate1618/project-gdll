#include "vehicle_lod.hpp"
#include "vehicle_wheel_detail.hpp"
#include "vehicle_rolling_wheels.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <json.hpp>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
using nlohmann::json;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void rollingWheelPoses() {
    using V = glm::vec3;
    viewer::VehicleConfig config;
    const auto chassis = glm::rotate(glm::translate(glm::mat4(1),V(8,3,-7)),.72f,glm::normalize(V(1,3,2)));
    std::array<glm::mat4,4> physics;
    const auto axle = glm::rotate(glm::mat4(1),-glm::half_pi<float>(),V(0,0,1));
    for (int i=0; i<4; ++i) physics[i] = glm::translate(chassis,config.wheels[i])*axle;
    require(viewer::wheelsAtRestPose(chassis,physics,config),"Parked car must retain one draw even on a slope");
    viewer::RollingWheels profile;
    profile.mounts = {{{.04f,.02f,0}},{{-.04f,.02f,0}},{{0,0,-.7f}},{{0,0,-.7f}},{{0,0,.7f}},{{0,0,.7f}}};
    const auto steer = glm::rotate(glm::mat4(1),.43f,V(0,1,0));
    const auto roll = glm::rotate(glm::mat4(1),glm::half_pi<float>(),V(1,0,0));
    physics[2] = glm::translate(chassis,config.wheels[2])*roll*axle;
    require(!viewer::wheelsAtRestPose(chassis,physics,config),"Spin alone did not activate wheel rendering");
    physics[0] = glm::translate(chassis,config.wheels[0]+V(0,.08f,0))*steer*roll*axle;
    std::vector<glm::mat4> instances;
    viewer::appendRollingWheels(profile,chassis,physics,instances);
    require(instances.size()==6,"Both rear axles must be drawn");
    for (int i=0; i<6; ++i) {
        const auto local = glm::inverse(chassis)*instances[i];
        const V center = config.wheels[i%2+(i<2 ? 0 : 2)] + profile.mounts[i].offset + V(0,i==0 ? .08f : 0,0);
        require(glm::distance(V(local[3]),center)<.00001f,"Steering or spin moved the hub off its suspension anchor");
        require(glm::determinant(glm::mat3(local))>.999f,"A left wheel reversed winding");
        const V out(i%2 ? 1.f : -1.f,0,0);
        const V up = i%2 ? V(0,1,0) : V(0,0,1);
        const auto turn = i==0 ? glm::mat3(steer) : glm::mat3(1);
        require(glm::distance(V(local[0]),turn*out)<.00001f && glm::distance(V(local[1]),turn*up)<.00001f,
                "Wheel basis lost steering, roll or side orientation");
    }
    const auto tire = viewer::rollingWheelMesh(profile);
    require(tire.indices.size()<=250*3,"Truck tire exceeded the close tread budget");
    std::map<std::pair<std::array<float,3>,std::array<float,3>>,int> edges;
    float radius=0;
    for (std::size_t i=0; i<tire.indices.size(); i+=3) {
        const auto* triangle = tire.indices.data()+i;
        const auto& a = tire.vertices.at(triangle[0]);
        const auto& b = tire.vertices.at(triangle[1]);
        const auto& c = tire.vertices.at(triangle[2]);
        require(glm::dot(glm::cross(b.position-a.position,c.position-a.position),a.normal+b.normal+c.normal)>0,
                "Truck tire has an inverted or degenerate face");
        for (int k=0; k<3; ++k) {
            const auto v = tire.vertices.at(triangle[k]).position;
            const auto w = tire.vertices.at(triangle[(k+1)%3]).position;
            std::array<float,3> from{v.x,v.y,v.z},to{w.x,w.y,w.z};
            if (from>to) std::swap(from,to);
            ++edges[{from,to}];
            radius = std::max(radius,std::hypot(v.y,v.z));
        }
    }
    require(std::abs(radius-.63f)<.00001f,"Truck tire changed diameter");
    for (const auto& edge : edges) require(edge.second==2,"Hole in rolling tire across a UV seam");
}
void wheelDetail() {
    viewer::Model model;
    model.materials.emplace_back().baseColorTexture = 0;
    auto& shell = model.primitives.emplace_back();
    shell.material = 0;
    shell.vertices.push_back({{2,2,2}}); // Unreferenced body vertex in a shared accessor.
    for (float x : {-.7f,.7f}) for (float z : {-1.f,1.f}) {
        const float side = x < 0 ? -1.f : 1.f;
        const auto start = static_cast<unsigned>(shell.vertices.size());
        for (auto v : {glm::vec2(1,0),glm::vec2(0,1),glm::vec2(-1,0),glm::vec2(0,-1)}) {
            shell.vertices.push_back({{x+.10f*side,-.38f+.3f*v.x,z+.3f*v.y},
                                      {side,0,0},{.4f-.1f*v.y,.5f+.2f*v.x}});
        }
        shell.vertices.push_back({{x-.10f*side,-.38f,z}});
        shell.indices.insert(shell.indices.end(),{start,start+1,start+2,start,start+2,start+3,start,start+4,start+1});
    }
    model.draws.emplace_back();
    require(!viewer::vehicleWheelProfile(model),"Untagged original must stay intact");
    model.draws[0].name = "vehicle-wheel-photo";
    const auto fit = viewer::vehicleWheelProfile(model);
    require(fit && fit->faceMaterial==0,"Missing wheel fit");
    for (const auto& wheel : fit->tires) {
        require(std::abs(wheel.radius-.3f)<1e-5f && std::abs(wheel.halfWidth-.1f)<1e-5f,
                "Wheel fit included body or changed scale");
        require(glm::distance(wheel.uvCenter,glm::vec2(.4f,.5f))<1e-5f &&
                glm::distance(wheel.uvUp,glm::vec2(0,.2f))<1e-5f &&
                glm::distance(wheel.uvBack,glm::vec2(-.1f,0))<1e-5f,"Rotated UV patch lost orientation");
    }
    for (const int material : {-1,0}) {
        auto profile = *fit;
        profile.faceMaterial = material;
        for (auto& wheel : profile.tires) wheel.rimFraction = .68f;
        const auto meshes = viewer::roundedVehicleWheel(profile);
        require(meshes.size()==(material<0 ? 1u : 2u),"Wheels must batch by material");
        std::size_t triangles = 0;
        using Point = std::array<float,3>;
        std::map<std::pair<Point,Point>,unsigned> edges;
        const auto edge = [&](glm::vec3 a, glm::vec3 b) {
            Point from{a.x,a.y,a.z}, to{b.x,b.y,b.z};
            if (from>to) std::swap(from,to);
            ++edges[{from,to}];
        };
        for (const auto& mesh : meshes) {
            float bottom = 0;
            for (const auto& v : mesh.vertices) {
                bottom = std::min(bottom,v.position.y);
                require(std::abs(v.position.x)<=.10001f && std::abs(glm::length(v.normal)-1)<1e-5f,
                        "Rounded tire changed the track width or produced an invalid normal");
            }
            if (mesh.material<0) require(std::abs(bottom+.3f)<1e-5f,"Tire lost ground contact");
            for (std::size_t i=0;i<mesh.indices.size();i+=3) {
                const auto& a = mesh.vertices.at(mesh.indices.at(i));
                const auto& b = mesh.vertices.at(mesh.indices.at(i+1));
                const auto& c = mesh.vertices.at(mesh.indices.at(i+2));
                const auto cross = glm::cross(b.position-a.position,c.position-a.position);
                require(glm::dot(cross,a.normal+b.normal+c.normal)>0,"Inverted or degenerate wheel triangle");
                edge(a.position,b.position);
                edge(b.position,c.position);
                edge(c.position,a.position);
                ++triangles;
            }
        }
        require(triangles>0 && triangles<=500,"Unexpected close wheel budget");
        for (const auto& item : edges)
            require(item.second==2,"Hole or overlapping faces at a tire seam");
    }
    model.draws[0].name = "vehicle-wheel-rubber";
    require(!viewer::vehicleWheelProfile(model),"Legacy tires cannot leave static rims behind");
    model.draws[0].name = "vehicle-wheel-photo";
    shell.indices.resize(27);
    require(!viewer::vehicleWheelProfile(model),"An incomplete set must keep the original wheels");
}
void fixture(const std::filesystem::path& path) {
    const float vertices[]{-1,-.68f,-2, 1,-.68f,2, 0,.32f,0};
    json d = {{"asset",{{"version","2.0"}}}, {"buffers", {{{"byteLength",36}}}},
        {"bufferViews", {{{"buffer",0},{"byteLength",36}}}},
        {"accessors", {{{"bufferView",0},{"componentType",5126},{"count",3},{"type","VEC3"},{"min",{-1,-.68,-2}},{"max",{1,.32,2}}}}},
        {"meshes", {{{"primitives", {{{"attributes",{{"POSITION",0}}}}}}}}},
        {"nodes", {{{"mesh",0}}}}, {"scenes", {{{"nodes",{0}}}}}, {"scene",0}};
    auto text = d.dump(); while (text.size()%4) text += ' ';
    const std::uint32_t header[]{0x46546c67,2,static_cast<std::uint32_t>(28+text.size()+sizeof(vertices)),
                               static_cast<std::uint32_t>(text.size()),0x4e4f534a};
    const std::uint32_t chunk[]{sizeof(vertices),0x004e4942};
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(header),sizeof(header)); out << text;
    out.write(reinterpret_cast<const char*>(chunk),sizeof(chunk));
    out.write(reinterpret_cast<const char*>(vertices),sizeof(vertices));
}
int main(int argc, char** argv) {
    try {
        require(argc == 2,"Expected scratch path");
        wheelDetail();
        rollingWheelPoses();
        const std::filesystem::path root(argv[1]); std::filesystem::create_directories(root);
        require(viewer::loadVehicleLods(root/"missing","car").empty(),"Missing cache must fall back");
        constexpr float p=1.7320508f;
        require(viewer::vehicleCameraDetail(21,p).level==0,"Hysteresis must keep near level");
        require(viewer::vehicleCameraDetail(23,p).level==1,"Medium car needs LOD1");
        require(viewer::vehicleCameraDetail(19,p,1).level==1,"Hysteresis must hold previous level");
        require(viewer::vehicleCameraDetail(17,p,1).level==0,"Approaching car must regain detail");
        require(viewer::vehicleCameraDetail(60,p).level==2,"Distant car needs LOD2");
        require(viewer::vehicleCameraDetail(120,p).level==3,"Far car needs LOD3");
        require(!viewer::vehicleCameraDetail(301,p).visible,"Distance cutoff failed");
        require(viewer::vehicleCameraDetail(1000,p,3,false).level==0 && viewer::vehicleCameraDetail(1000,p,3,false).visible,"Disabled policy must retain near models");
        require(viewer::vehicleCameraDetail(300,114.59f,3).level==0,"Scope must retain apparent detail");
        require(viewer::vehicleCameraDetail(20,0).visible && viewer::vehicleCameraDetail(std::numeric_limits<float>::quiet_NaN(),p).level==0,"Invalid view must keep geometry");
        fixture(root/"source.glb"); fixture(root/"level.glb");
        json entry={{"source","source.glb"},{"source_sha256",viewer::fileSha256(root/"source.glb")},{"levels",json::array()}};
        entry["frame"]={{"dimensions",{2,1,4}},{"bottom_m",-.68}};
        for(int i=0;i<4;++i) entry["levels"].push_back({{"path","level.glb"},{"sha256",viewer::fileSha256(root/"level.glb")},{"triangles",1}});
        const auto publish=[&](const json& value) { std::ofstream(root/"lods.json") << json{{"version",2},{"models",{{"car",value}}}}; };
        publish(entry); require(viewer::loadVehicleLods(root,"car").size()==4,"Valid cache must load all levels");
        require(viewer::loadVehicleLods(root,"other").empty(),"Missing type must use prototype");
        viewer::VehicleConfig config; config.dimensions={2,1,4};
        require(viewer::loadVehicleLods(root,"car",&config).size()==4,"Matching per-type dimensions failed to load");
        auto stale=entry;
        stale["frame"]["body_fit"]={{"upper_scale",.9},{"split_y",-.08}};
        publish(stale);
        require(viewer::loadVehicleLods(root,"car",&config).empty(),"Accepted an obsolete upper body fit");
        publish(entry);
        config.dimensions.z=3.6f;
        require(viewer::loadVehicleLods(root,"car",&config).empty(),"Stale prototype fit ignored changed vehicle dimensions");
        auto wrongFrame=entry;wrongFrame["frame"]["dimensions"]={2,1,3.6};publish(wrongFrame);
        require(viewer::loadVehicleLods(root,"car").empty(),"Model bounds disagreed with published dimensions");
        auto bad=entry; bad["source_sha256"]="old"; publish(bad);
        require(viewer::loadVehicleLods(root,"car").empty(),"Stale source must fall back atomically");
        bad=entry; bad["levels"][2]["sha256"]="bad"; publish(bad);
        require(viewer::loadVehicleLods(root,"car").empty(),"Corrupt LoD must reject whole set");
        bad=entry; bad["levels"][2]["triangles"]=2; publish(bad);
        require(viewer::loadVehicleLods(root,"car").empty(),"Manifest triangle count must match geometry");
        for(const auto* path:{"../outside.glb","/tmp/outside.glb","C:\\outside.glb"}) {
            bad=entry; bad["levels"][0]["path"]=path; publish(bad);
            require(viewer::loadVehicleLods(root,"car").empty(),"Unsafe path accepted");
        }
        bad=entry; bad["levels"].erase(3); publish(bad);
        require(viewer::loadVehicleLods(root,"car").empty(),"Partial cache accepted");
        std::cout << "Vehicle LoD policy and cache validation passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
