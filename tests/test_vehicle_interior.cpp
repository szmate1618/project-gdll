#include "vehicle_interior.hpp"
#include "vehicle_config.hpp"
#include "player_seated.hpp"
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/intersect.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using V = glm::vec3;

float firstHit(const viewer::Primitive& mesh, V from, V to) {
    float hit = 1.f;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto point = [&](int j) { return mesh.vertices.at(mesh.indices[i+j]).position; };
        glm::vec2 uv;
        float t = 0;
        if (glm::intersectRayTriangle(from,to-from,point(0),point(1),point(2),uv,t) && t>0 && t<hit)
            hit = t;
    }
    return hit;
}

bool covered(const viewer::Primitive& mesh, V from, V to) {
    return firstHit(mesh,from,to)<1.f;
}

void check(const viewer::VehicleConfig& car, const viewer::VehicleInterior& interior,
           const viewer::PlayerSeatFit& fit) {
    const auto require = [&](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(car.id+" "+message);
    };
    const auto& wheel = interior.wheel;
    const auto& mesh = interior.cabin;
    const auto center = car.seats.front().eyePosition;
    const auto hit = [&](float x, float y) {
        return covered(wheel,{x,y,.1f},{x,y,-.1f});
    };
    require(hit(0,0) && hit(0,fit.wheelRadius) && hit(0,-.09f) && !hit(0,.09f),
            "missing steering hub, rim, spoke or opening");
    for (float angle : {-.52f, 0.f, .52f}) {
        const auto frame = fit.wheelTransform(center,angle);
        const auto skin = viewer::seatedPlayerSkinMatrices({},fit,true,angle);
        require(glm::length(V(skin[viewer::playerRig::head]*glm::vec4(0,1.7f,.075f,1)))<.01f,
                "driver's eyes displaced from camera");
        require(angle==0 ? frame[0].y==0 : frame[0].y*angle>.25f,"steering direction");
        for (int i=0; i<2; ++i) {
            const viewer::playerRig::Side side(i);
            const auto pad = side.palm - V(side.s*.025f,0,0);
            const V contact = center + V(skin[side.hand]*glm::vec4(pad,1));
            // The hand must touch the actual outer edge, half way between
            // the front and back vertices of the turning rim.
            for (float z : {-fit.gripRadius,fit.gripRadius}) {
                const auto edge = contact + V(frame[2])*z;
                require(std::any_of(wheel.vertices.begin(),wheel.vertices.end(),[&](const auto& v) {
                    return glm::distance(edge,V(frame*glm::vec4(v.position,1)))<.001f;
                }),"palm missed steering wheel");
            }
        }
    }

    require(mesh.indices.size()+wheel.indices.size()<=6*(car.cabin ? 145u : 170u),"interior exceeds quad budget");
    for (const auto* part : {&mesh,&wheel}) {
        const auto& vertices = part->vertices;
        const auto& indices = part->indices;
        require(indices.size()%6==0 && vertices.size()==4*(indices.size()/6),"expected flat quads");
        for (const auto& v : vertices) {
            require(std::abs(glm::length(v.normal)-1)<.001f && v.uv==glm::vec2(0) && v.color.a==1.f &&
                    glm::all(glm::greaterThanEqual(v.color,glm::vec4(0))) && glm::all(glm::lessThanEqual(v.color,glm::vec4(1))),
                    "invalid normal or vertex color");
            const auto p = part==&mesh ? v.position : V(fit.wheelTransform(center,0)*glm::vec4(v.position,1));
            require(std::abs(p.x)<car.dimensions.x*.5f && std::abs(p.z)<car.dimensions.z*.5f &&
                    p.y>-viewer::vehiclePivotHeight && p.y<car.dimensions.y-viewer::vehiclePivotHeight,
                    "trim beyond body bounds");
        }
        for (std::size_t i=0; i<indices.size(); i+=3) {
            const auto& a = vertices.at(indices[i]);
            const auto& b = vertices.at(indices[i+1]);
            const auto& c = vertices.at(indices[i+2]);
            require(glm::dot(glm::cross(b.position-a.position,c.position-a.position),a.normal)>1.e-7f,
                    "folded or degenerate quad");
        }
    }

    // Test lines of sight through the new mesh alone, so even an opaque
    // underbody or a painted-on tire cannot hide a missing interior panel.
    for (std::size_t i=0; i<car.seats.size(); ++i) {
        const V eye = car.seats[i].eyePosition;
        const float z = eye.z-(i<2 ? .105f : .16f);
        const V above{eye.x,eye.y-.5f,z};
        const float depth = .5f + firstHit(mesh,above,above-V(0,.5f,0))*.5f;
        require(depth>.78f && depth<.86f,"seat cushion must support the seated hips");
        require(!covered(mesh,eye,eye-V(0,0,i<2 ? 1.f : .46f)),"obstructed forward view");
        if (i<2) {
            const float behind = eye.z+.33f;
            for (float h : {eye.y-.34f,eye.y-.13f})
                require(covered(mesh,{eye.x,h,z},{eye.x,h,behind}),"missing front backrest or headrest");
            const V ankle{eye.x,eye.y-fit.floorDepth+.095f,eye.z-fit.ankleReach};
            require(!covered(mesh,ankle,ankle-V(0,0,.21f)), "toes through firewall");
            require(covered(mesh,ankle,ankle-V(0,.10f,0)), "feet below or above footwell");
        } else {
            const float h = std::min(.30f,eye.y-.245f);
            require(covered(mesh,{eye.x*.9f,h,z},{eye.x*.9f,h,eye.z+.22f}),"missing rear backrest");
        }
    }
    const V cabin = car.cabin ? V(0,.29f,-.95f) : V(0,.11f,0);
    require(covered(mesh,cabin,cabin-V(0,.8f,0)),"missing floor");
    for (float x : {-.42f,0.f,.42f}) {
        require(covered(mesh,cabin+V(x,0,0),{x,cabin.y,-car.dimensions.z*.5f}),"open engine bay");
        require(covered(mesh,cabin+V(x,0,0),{x,cabin.y,car.dimensions.z*.5f}),"open luggage area");
    }
    for (std::size_t i=0; i<car.wheels.size(); ++i) {
        const auto wheel = car.wheels[i];
        const auto top = wheel+V(0,car.tireRadius+car.suspension.compressionTravel,0);
        require(covered(mesh,cabin,wheel),"wheel hub visible from cabin");
        require(covered(mesh,cabin,top),"compressed tire visible from cabin");
        if (i>=2 && !car.cabin) {
            const V boot{0,.10f,car.dimensions.z*.5f-.36f};
            require(covered(mesh,boot,wheel) && covered(mesh,boot,top),"open rear wheel tub");
            require(covered(mesh,boot,boot-V(0,.8f,0)),"open trunk floor");
        }
    }
    if (car.cabin)
        for (const auto& v : mesh.vertices)
            require(v.position.z<-.46f,"cab extends into the open bed");
}
}

int main(int argc, char** argv) try {
    if (argc!=2) return 1;
    const auto types = viewer::loadVehicleConfigs(argv[1]);
    const auto fits = viewer::loadPlayerSeatFits(std::filesystem::path(argv[1]).parent_path()/"assets/player/seats.json");
    std::vector<viewer::Model> levels(1);
    std::size_t count = 0;
    for (const auto& car : types) {
        const bool authored = car.id.find("fiat_126p_")==0 ||
            car.id=="volkswagen_passat_b8" || car.id=="ural_4320";
        auto mesh = viewer::prepareVehicleInterior(car,levels,fits.at(car.id));
        if (authored==mesh.has_value()) throw std::runtime_error(car.id+" wrong interior selection");
        if (mesh) {
            check(car,*mesh,fits.at(car.id));
            ++count;
        }
    }
    if (count!=13 || viewer::prepareVehicleInterior(viewer::VehicleConfig{},levels,{1.05f}))
        throw std::runtime_error("Unexpected stock cabin coverage");
    levels.clear();
    for (const auto& car : types)
        if (viewer::prepareVehicleInterior(car,levels,fits.at(car.id))) throw std::runtime_error("Modified fallback geometry");
    std::cout << count << " stock cabin fits checked\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
