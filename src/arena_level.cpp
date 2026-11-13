#include "arena_level.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/constants.hpp>
#include <array>
#include <cmath>
#include <cstring>

namespace viewer {
namespace {
class Stadium {
public:
    Model model;
    int material(const char* name, glm::vec4 color, bool unlit = false) {
        Material material; material.baseColor = color; material.unlit = unlit;
        model.materials.push_back(material);
        Primitive primitive; primitive.material = int(model.materials.size()-1);
        model.primitives.push_back(primitive);
        DrawInstance draw; draw.primitive = model.primitives.size()-1; draw.name = name;
        model.draws.push_back(draw);
        return int(draw.primitive);
    }
    void quad(int mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
        auto& primitive = model.primitives[std::size_t(mesh)];
        const auto index = std::uint32_t(primitive.vertices.size());
        const auto normal = glm::normalize(glm::cross(b-a,c-a));
        for (const auto point : {a,b,c,d}) primitive.vertices.push_back({point, normal, {}, glm::vec4(1)});
        for (auto i : {0u,1u,2u,0u,2u,3u}) primitive.indices.push_back(index+i);
    }
    void box(int mesh, glm::vec3 low, glm::vec3 high) {
        const auto a=low, b=high;
        quad(mesh,{a.x,a.y,a.z},{a.x,b.y,a.z},{b.x,b.y,a.z},{b.x,a.y,a.z});
        quad(mesh,{a.x,a.y,b.z},{b.x,a.y,b.z},{b.x,b.y,b.z},{a.x,b.y,b.z});
        quad(mesh,{a.x,a.y,a.z},{a.x,a.y,b.z},{a.x,b.y,b.z},{a.x,b.y,a.z});
        quad(mesh,{b.x,a.y,a.z},{b.x,b.y,a.z},{b.x,b.y,b.z},{b.x,a.y,b.z});
        quad(mesh,{a.x,b.y,a.z},{a.x,b.y,b.z},{b.x,b.y,b.z},{b.x,b.y,a.z});
        quad(mesh,{a.x,a.y,a.z},{b.x,a.y,a.z},{b.x,a.y,b.z},{a.x,a.y,b.z});
    }
    void line(int mesh, glm::vec2 a, glm::vec2 b) {
        const auto delta=glm::normalize(b-a)*.04f;
        const glm::vec2 side(-delta.y,delta.x);
        quad(mesh,{a.x-side.x,.006f,a.y-side.y},{a.x+side.x,.006f,a.y+side.y},
             {b.x+side.x,.006f,b.y+side.y},{b.x-side.x,.006f,b.y-side.y});
    }
    void arc(int mesh, glm::vec2 center, float radius, float from, float to) {
        for (int i=0;i<96;++i) {
            const float a=glm::mix(from,to,float(i)/96), b=glm::mix(from,to,float(i+1)/96);
            line(mesh,center+radius*glm::vec2(std::cos(a),std::sin(a)),center+radius*glm::vec2(std::cos(b),std::sin(b)));
        }
    }
};
}
Model buildArenaLevel() {
    Stadium s;
    const auto floor=s.material("terrain_arena_floor",{.24f,.36f,.40f,1});
    const auto court=s.material("terrain_arena_court",{.67f,.44f,.24f,1});
    const auto paint=s.material("arena_floor_markings",{.96f,.94f,.84f,1});
    s.model.draws.back().terrainOverlay=true;
    const auto wall=s.material("arena_walls",{.60f,.64f,.66f,1});
    const auto steel=s.material("arena_roof_beams",{.17f,.22f,.25f,1});
    const auto ceiling=s.material("arena_ceiling",{.77f,.79f,.78f,1});
    const auto concrete=s.material("arena_floor_terraces",{.42f,.46f,.48f,1});
    const auto chairs=s.material("arena_chairs",{.18f,.40f,.53f,1});
    const auto goals=s.material("arena_goalposts",{.96f,.96f,.94f,1});
    const auto glass=s.material("arena_wall_windows",{.56f,.76f,.86f,1},true);
    const auto lights=s.material("arena_ceiling_lights",{.96f,.96f,.86f,1},true);
    s.box(floor,{-24.5f,-.3f,-24},{24.5f,-.02f,24});
    s.box(court,{-10,-.02f,-20},{10,0,20});
    // A true closed shell. End walls have no openings; side glazing is solid.
    for (float z : {-24.f,24.f}) s.box(wall,{-24.7f,0,z-.2f},{24.7f,10.5f,z+.2f});
    for (float x : {-24.5f,24.5f}) {
        s.box(wall,{x-.2f,0,-24},{x+.2f,4.8f,24});
        s.box(wall,{x-.2f,9.5f,-24},{x+.2f,10.5f,24});
        for (int bay=0;bay<8;++bay) {
            const float z=-24+6.f*float(bay);
            s.box(wall,{x-.22f,4.8f,z},{x+.22f,9.5f,z+.25f});
            s.box(glass,{x-.06f,4.8f,z+.25f},{x+.06f,9.5f,z+6});
            s.box(steel,{x-.15f,7,z+.25f},{x+.15f,7.08f,z+6});
        }
    }
    s.box(ceiling,{-24.7f,10.5f,-24.2f},{24.7f,10.8f,24.2f});
    for (float z : {-18.f,-9.f,0.f,9.f,18.f}) {
        s.box(steel,{-24.5f,10.1f,z-.13f},{24.5f,10.5f,z+.13f});
        for (float x : {-7.f,7.f}) s.box(lights,{x-.25f,10.03f,z-1.5f},{x+.25f,10.1f,z+1.5f});
    }
    // Ten 1 m treads rise 35 cm per row; central 2.8 m aisles are continuous ramps.
    for (float side : {-1.f,1.f}) {
        for (int row=0;row<10;++row) {
            const float near=12+float(row), far=near+1, y=.35f*float(row+1);
            const float low=side>0?near:-far, high=side>0?far:-near;
            for (auto range : {glm::vec2(-21,-1.4f),glm::vec2(1.4f,21)})
                s.box(concrete,{low,0,range.x},{high,y,range.y});
            for (int seat=0;seat<60;++seat) {
                const float z=-20.65f+float(seat)*.7f;
                if (std::abs(z)<1.75f) continue;
                const float x=side*(near+.55f);
                s.box(steel,{x-.13f,y,z-.13f},{x+.13f,y+.38f,z+.13f});
                s.box(chairs,{x-.24f,y+.38f,z-.27f},{x+.24f,y+.46f,z+.27f});
                const float back=x+side*.23f;
                s.box(chairs,{back-.04f,y+.46f,z-.27f},{back+.04f,y+.88f,z+.27f});
            }
        }
        const float a=side*12, b=side*22;
        if (side>0) s.quad(concrete,{a,0,-1.4f},{a,0,1.4f},{b,3.5f,1.4f},{b,3.5f,-1.4f});
        else s.quad(concrete,{b,3.5f,-1.4f},{b,3.5f,1.4f},{a,0,1.4f},{a,0,-1.4f});
        s.box(concrete,{side>0?22.f:-24.3f,0,-21},{side>0?24.3f:-22.f,3.5f,21});
    }
    // 3 m clear inside width, 2 m clear height, 8 cm square box posts; no net.
    for (float z : {-20.f,20.f}) {
        for (float x : {-1.54f,1.54f}) s.box(goals,{x-.04f,0,z-.04f},{x+.04f,2,z+.04f});
        s.box(goals,{-1.58f,2,z-.04f},{1.58f,2.08f,z+.04f});
    }
    for (float x : {-9.96f,9.96f}) s.line(paint,{x,-20},{x,20});
    for (float z : {-19.96f,19.96f,0.f}) s.line(paint,{-10,z},{10,z});
    s.arc(paint,{0,0},3,0,glm::two_pi<float>());
    s.arc(paint,{0,0},.08f,0,glm::two_pi<float>());
    for (float side : {-1.f,1.f}) {
        const float z=side*20;
        if (side<0) {
            s.arc(paint,{-1.58f,z},6,glm::half_pi<float>(),glm::pi<float>());
            s.arc(paint,{1.58f,z},6,0,glm::half_pi<float>());
        } else {
            s.arc(paint,{-1.58f,z},6,glm::pi<float>(),1.5f*glm::pi<float>());
            s.arc(paint,{1.58f,z},6,1.5f*glm::pi<float>(),glm::two_pi<float>());
        }
        s.line(paint,{-1.58f,z-side*6},{1.58f,z-side*6});
        for (float distance : {6.f,10.f}) s.arc(paint,{0,z-side*distance},.08f,0,glm::two_pi<float>());
    }
    s.model.boundsMin={-24.7f,-.3f,-24.2f}; s.model.boundsMax={24.7f,10.8f,24.2f};
    return std::move(s.model);
}
std::string arenaLevelFingerprint(const Model& model) {
    std::string bytes;
    const auto integer=[&](std::uint32_t value) {
        for (int byte=0;byte<4;++byte) bytes.push_back(char((value>>(byte*8))&255));
    };
    const auto number=[&](float value) {
        std::uint32_t bits; if (value==0) value=0;
        std::memcpy(&bits,&value,sizeof(bits)); integer(bits);
    };
    integer(arenaLevelVersion);
    for (const auto& material : model.materials) {
        for (int i=0;i<4;++i) number(material.baseColor[i]);
        integer(material.unlit);
    }
    for (const auto& primitive : model.primitives) {
        integer(std::uint32_t(primitive.material)); integer(std::uint32_t(primitive.vertices.size()));
        for (const auto& vertex : primitive.vertices)
            for (int i=0;i<3;++i) { number(vertex.position[i]); number(vertex.normal[i]); }
        integer(std::uint32_t(primitive.indices.size()));
        for (auto index : primitive.indices) integer(index);
    }
    for (const auto& draw : model.draws) {
        integer(std::uint32_t(draw.primitive)); integer(std::uint32_t(draw.name.size())); bytes+=draw.name;
        integer(draw.terrainOverlay);
    }
    return dataSha256(bytes);
}
} // namespace viewer
