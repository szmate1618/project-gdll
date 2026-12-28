#include "vehicle_interior.hpp"
#include "vehicle_config.hpp"
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace viewer {
namespace {
using V = glm::vec3;

// Measurements inside the fitted shells, excluding mirrors, bumpers and spare
// tires. Metres relative to the chassis pivot. +Z points toward the trunk.
struct Fit {
    std::string_view id;
    float halfWidth, cowlZ, cowlY;
    float dividerZ, shelfY, tailZ, tailHalfWidth, cargoY; // No tail section on the kei cab.
    float crown = 0; // Extra height at the center of a curved hood.
};
constexpr Fit fits[] = {
    //                                  Hood          Partition           Cargo
    {"toyota_corolla_1999",      .766f,  -.84f, .283f,  1.1f, .215f,   1.94f, .771f, -.242f},
    {"volkswagen_golf_v_2006",   .761f, -1.f, .342f,  1.25f, .259f,   1.98f, .733f,  -.245f},
    {"mercedes_benz_s_500_1995", .907f, -1.1f, .333f,  1.35f, .298f,  2.44f, .875f,  -.189f},
    {"volvo_v70",                .845f, -1.022f, .321f,  1.172f, .263f,   2.263f, .796f,  -.241f},
    {"suzuki_grand_vitara_2000", .854f, -1.03f, .447f,  1.06f, .416f,   1.73f, .819f,  -.153f},
    {"ford_focus_2005",          .817f, -1.29f, .259f,  1.025f, .213f,  2.1f, .781f,   -.023f},
    {"volkswagen_golf_mk1_1983", .719f,  -.85f, .241f,  1.1f, .214f,   1.76f, .69f,  -.218f},
    {"lada_2107",                .741f, -1.12f, .234f,  1.07f, .182f,   1.92f, .663f,  -.178f, .017f},
    {"opel_astra_2008",          .807f, -1.06f, .274f,  1.24f, .256f,   1.9f, .61f, -.186f, .01f},
    {"opel_corsa_b",             .695f,  -.95f, .24f,  1.16f, .206f,   1.64f, .594f,  -.192f, .02f},
    {"suzuki_swift_2024",        .74f, -1.02f, .277f,  1.15f, .284f,   1.79f, .69f,  -.198f, .034f},
    {"skoda_octavia_2001",       .784f, -1.11f, .241f,  1.12f, .246f,   2.04f, .626f,  -.202f, .029f},
    {"japanese_kei_truck_1990s", .68f, -1.56f, .49f,   -.49f, .455f,  0,     0,      0}
};

// A few donor shells have internal closing faces. Only trim those faces on
// the two near levels, before the loader joins the atlas tire indices.
void clearCabin(Model& model, const Fit& fit) {
    const bool swift = fit.id == "suzuki_swift_2024";
    if (!swift && fit.id != "mercedes_benz_s_500_1995" && fit.id != "volvo_v70") return;
    for (auto& mesh : model.primitives) {
        auto& indices = mesh.indices;
        std::size_t kept = 0;
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const V a = mesh.vertices.at(indices[i]).position;
            const V b = mesh.vertices.at(indices[i+1]).position;
            const V c = mesh.vertices.at(indices[i+2]).position;
            const V lo = glm::min(a,glm::min(b,c)), hi = glm::max(a,glm::max(b,c));
            // The Swift's undertray is a box with a lid through the cabin
            // and a back through the luggage opening. Keep the bottom.
            if (swift) {
                if (lo.x < -.735f && hi.x > .735f && lo.x > -.765f && hi.x < .765f &&
                    hi.y > 0 && hi.y < .35f && lo.z > -.90f && hi.z > 1.4f && hi.z < 1.70f) continue;
            } else if (lo.x > -.01f && hi.x < .01f && hi.x-lo.x < .001f &&
                       lo.z < fit.tailZ && hi.z > fit.cowlZ) {
                continue; // Internal seam between mirrored half bodies.
            }
            for (int j = 0; j < 3; ++j) indices[kept++] = indices[i+j];
        }
        indices.resize(kept);
    }
}

// Linear colors. A little baked shading separates the planes inside the
// unlit footwells, including when the player has disabled shadows.
constexpr V carpet{.046f,.050f,.056f}, trim{.105f,.112f,.12f};
constexpr V dash{.063f,.072f,.083f}, edge{.205f,.215f,.22f}, dark{.018f,.021f,.026f};
constexpr V cloth{.175f,.196f,.215f}, bolster{.085f,.097f,.11f};

struct Cabin {
    Primitive mesh;
    float floorY = 0;

    void quad(V a, V b, V c, V d, V color, float shade = 1.f) {
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto normal = glm::normalize(glm::cross(b-a,c-a));
        for (auto p : {a,b}) mesh.vertices.push_back({p,normal,{},glm::vec4(color*shade,1)});
        for (auto p : {c,d}) mesh.vertices.push_back({p,normal,{},glm::vec4(color,1)});
        mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
    }

    // Join two transverse edges specified by half-width, height and Z.
    void band(V a, V b, V color, float shade = 1.f) {
        quad({-a.x,a.y,a.z},a,b,{-b.x,b.y,b.z},color,shade);
    }

    enum class Pad { Front, Headrest, Bench };

    // The front edge of a cushion and the lower edge of a seat back are
    // both transverse. Vary their width and depth at the opposite end to
    // taper the shoulders or support a sloping cushion.
    void pad(V a, V b, float widthA, float widthB, V depthA, V depthB, Pad kind) {
        const V x{widthA,0,0}, u{widthB,0,0};
        const V baseA = a+depthA, baseB = b+depthB;
        V sideA = a, sideB = b;
        if (kind==Pad::Front) {
            // Bevel the edges of the fabric insert into the darker sides.
            sideA += depthA*.28f;
            sideB += depthB*.28f;
            const V i = x*.67f, j = u*.67f;
            quad(a-i,a+i,b+j,b-j,cloth,.75f);
            for (float sign : {-1.f,1.f})
                quad(sideA+sign*x,a+sign*i,b+sign*j,sideB+sign*u,bolster,.58f);
            quad(sideA-x,sideA+x,a+i,a-i,trim,.7f);
            quad(b-j,b+j,sideB+u,sideB-u,trim);
        } else if (kind==Pad::Bench) {
            // Two seating positions share a narrow central strip.
            for (float sign : {-1.f,1.f}) {
                const V l = sign*x, r = sign*u;
                quad(a+l*.09f,a+l*.88f,b+r*.88f,b+r*.09f,cloth,.71f);
                quad(a+l*.88f,a+l,b+r,b+r*.88f,bolster,.65f);
            }
            quad(a-x*.09f,a+x*.09f,b+u*.09f,b-u*.09f,bolster,.65f);
        } else {
            quad(a-x,a+x,b+u,b-u,trim,.65f);
        }
        for (float sign : {-1.f,1.f}) {
            const V l = sign*x, r = sign*u;
            quad(sideA+l,baseA+l,baseB+r,sideB+r,bolster,.54f);
        }
        quad(baseA-x,baseA+x,baseB+u,baseB-u,bolster,.50f);
        quad(baseA-x,baseA+x,sideA+x,sideA-x,trim,.48f);
        quad(sideB-u,sideB+u,baseB+u,baseB-u,trim);
    }

    void frontSeat(const Fit& f, V eye) {
        const bool truck = f.tailZ==0;
        const float x = eye.x, w = truck ? .184f : std::min(.248f,f.halfWidth-std::abs(x)-.055f);
        // Keep the seat under the seated hips, with a shallow wedge
        // supporting the thighs. The headrest sits behind the skull.
        const float y = eye.y-.85f, backZ = eye.z+.18f;
        const float front = backZ-(truck ? .39f : .45f);
        const float thickness = std::min(.105f,y-floorY-.01f);
        const float l = x-w+.05f, r = x+w-.05f;
        const V base[] = {{l,floorY,front+.055f},{r,floorY,front+.055f},
                          {r,floorY,backZ},{l,floorY,backZ}};
        const V rise{0,y-floorY-thickness+.035f,0};
        for (int i=0; i<4; ++i) {
            const V a = base[i], b = base[(i+1)%4];
            quad(a,b,b+rise,a+rise,carpet,.42f);
        }
        pad({x,y+.065f,front},{x,y,backZ+.065f},w*.94f,w,
            {0,-thickness-.065f,0},{0,-thickness,0},Pad::Front);
        const V top{x,eye.y-.195f,backZ+.048f};
        const V depth{0,0,.079f};
        pad({x,y,backZ},top,w,w*.81f,depth,depth,Pad::Front);
        const V rest = top-V(0,.01f,.04f);
        pad(rest,rest+V(0,.19f,-.01f),.128f,.106f,depth,depth,Pad::Headrest);
    }

    void rearBench(const Fit& f, float inner, V eye) {
        const float w = inner-.006f, z = f.dividerZ;
        // The rear occupants use the same torso and hips as the front row.
        // The luggage floor can be considerably higher than the cushion.
        const float y = eye.y-.85f;
        pad({0,y+.022f,z-.55f},{0,y,z-.09f},w,w,{0,floorY-y-.022f,0},{0,floorY-y,0},Pad::Bench);
        const float shoulder = std::min(eye.y-.17f,f.shelfY+.16f);
        const V depth{0,0,.065f};
        pad({0,y,z-.13f},{0,shoulder,z-.02f},w,w*.9f,depth,depth,Pad::Bench);
    }

    void steeringWheel(const PlayerSeatFit& fit) {
        // The two grip points sit at vertices of the faceted outer rim.
        constexpr V across{1,0,0}, up{0,1,0}, axis{0,0,1};
        const float outer = fit.wheelRadius+fit.gripRadius, inner = fit.wheelRadius-fit.gripRadius;
        constexpr int sides = 12;
        auto radial = [&](int i) {
            const float angle = (i%sides)*glm::two_pi<float>()/sides;
            return across*std::cos(angle)+up*std::sin(angle);
        };
        for (int i=0; i<sides; ++i) {
            const V a = radial(i), b = radial(i+1);
            const V u = outer*a, v = outer*b, thickness = fit.gripRadius*axis;
            const V p = inner*a, q = inner*b;
            quad(u+thickness,v+thickness,q,p,dash,.75f);
            quad(p,q,v-thickness,u-thickness,dark);
            quad(u-thickness,v-thickness,v+thickness,u+thickness,dark,.72f);
        }
        for (int i : {0,6,9}) {
            const V a = radial(i), side = radial(i+3);
            const V tip = fit.wheelRadius*a;
            quad(-.04f*side,.04f*side,tip+.019f*side,tip-.019f*side,edge,.49f);
        }
        const V hub = .021f*axis;
        const V corners[] = {hub-.064f*across-.044f*up,hub+.064f*across-.044f*up,
                             hub+.074f*across+.044f*up,hub-.074f*across+.044f*up};
        quad(corners[0],corners[1],corners[2],corners[3],bolster,.56f);
        const V badge = hub+.002f*axis;
        quad(badge-.021f*across-.008f*up,badge+.021f*across-.008f*up,
             badge+.021f*across+.008f*up,badge-.021f*across+.008f*up,edge);
        for (int i=0; i<4; ++i) {
            const V a = corners[i], b = corners[(i+1)%4];
            quad(a-.052f*axis,b-.052f*axis,b,a,dash,.50f);
        }
        quad(corners[3]-.052f*axis,corners[2]-.052f*axis,corners[1]-.052f*axis,corners[0]-.052f*axis,dash);
    }

    void steeringColumn(V eye, const PlayerSeatFit& seat) {
        const auto frame = seat.wheelTransform(eye,0);
        const V base = V(frame[3])-.025f*V(frame[2]);
        const V run = -.26f*V(frame[2]);
        const V x = .036f*V(frame[0]), y = .036f*V(frame[1]);
        const V corners[] = {base-x-y,base+x-y,base+x+y,base-x+y};
        for (int i=0; i<4; ++i) {
            const V a = corners[i], b = corners[(i+1)%4];
            quad(a+run,b+run,b,a,dash,.50f);
        }
    }

    // The top runs forward to meet the underside of the hood. Return the
    // lower edge of the inclined firewall so the floor starts at the seam.
    float frontRow(const Fit& f, float footZ, const VehicleConfig& car) {
        const float w = f.halfWidth, y = f.cowlY-.061f;
        const float z = std::max(f.cowlZ+.285f,footZ+.095f);
        const V foot{w,floorY,footZ+.015f}, wall{w,y-.195f,footZ};
        const V lip{w,y-.155f,z-.025f}, seam{w,y-.062f,z};
        const V ridge{w,y-.047f,z}, top{w-.055f,y,z-.045f};
        const V cowl{w-.23f,f.cowlY,f.cowlZ};
        band(foot,wall,carpet,.44f);
        band(wall,lip,dark);
        band(lip,seam,trim,.62f);
        band(seam,ridge,edge);
        band(ridge,top,dash,1.3f);
        for (float sign : {-1.f,1.f}) {
            const V side{sign,1,1};
            const V corner{w,y-.065f,f.cowlZ};
            quad({0,y,top.z},side*top,side*cowl,{0,f.cowlY+f.crown,f.cowlZ},dash,1.2f);
            quad(side*foot,side*wall,side*lip,{sign*w,floorY,z+.02f},carpet,.55f);
            quad(side*wall,side*lip,side*ridge,side*corner,dash);
            quad(side*corner,side*ridge,side*top,side*cowl,dash);
            // Rectangular vents below the bright trim.
            const float l = sign*(w-.18f), r = sign*(w-.055f);
            quad({l,y-.13f,z-.015f},{r,y-.13f,z-.015f},
                 {r,y-.08f,z-.002f},{l,y-.08f,z-.002f},dark);
        }

        // Low instrument hood with a sloping top, clear of the windshield.
        const auto eye = car.seats.front().eyePosition;
        const float x = eye.x;
        const V a{x-.17f,y-.016f,z-.04f}, b{x+.17f,y-.016f,z-.04f};
        const V c{x+.137f,y+.051f,z-.062f}, d{x-.137f,y+.051f,z-.062f};
        const V e{x-.137f,y+.03f,.4f*top.z+.6f*cowl.z}, g{x+.137f,e.y,e.z};
        quad(a,b,c,d,dark,.55f);
        quad(d,c,g,e,dash,1.35f);
        quad(e,d,a,{a.x,a.y,e.z},dash);
        quad(g,{b.x,b.y,g.z},b,c,dash);
        for (std::size_t i=0; i<car.seats.size() && i<2; ++i)
            frontSeat(f,car.seats[i].eyePosition);
        return foot.z;
    }

    void car(const Fit& f, const VehicleConfig& car) {
        const float w = f.halfWidth, floor = floorY;
        // Put the firewall behind the entire swept front tire, including
        // its outer shoulder at full steering lock.
        const float front = std::max(car.wheels[0].z,car.wheels[1].z)
                          + std::hypot(car.tireRadius,car.tireWidth*.5f)+.025f;
        const float foot = frontRow(f,std::max(front,f.cowlZ),car);
        // The Corsa has deep molded arches inboard of the tire shoulders.
        const float clearance = car.id=="opel_corsa_b" ? .11f : .035f;
        const float shoulder = std::min(-car.wheels[2].x,car.wheels[3].x)-car.tireWidth*.5f;
        const float inner = std::min(shoulder-clearance,f.tailHalfWidth-.025f);
        const float axle = std::min(car.wheels[2].z,car.wheels[3].z);
        const float wheelTop = std::max(car.wheels[2].y,car.wheels[3].y) + car.tireRadius
                             + car.suspension.compressionTravel+.025f;
        const float partition = f.dividerZ;
        const float start = std::min(axle-car.tireRadius-.055f,partition-.12f);
        const float rise = start-.13f;
        const float end = f.tailZ, cargo = f.cargoY;
        const float sill = std::min(cargo,-.235f); // Cover the step down to the rear bumper.
        band({w,floor,foot},{w,floor,rise},carpet,.56f);
        const float step = partition-.085f;
        band({inner,floor,rise},{inner,floor,step},carpet);
        band({inner,cargo,step},{inner,cargo,end},carpet,.78f);
        // Flat-sided wheel tubs run into the narrowing tail. Extend the
        // inner lining below the sloped floor to close the front corners.
        for (float sign : {-1.f,1.f}) {
            const float x = inner*sign, side = w*sign, tail = f.tailHalfWidth*sign;
            quad({x,floor,rise},{side,floor,rise},{side,wheelTop,start},{x,wheelTop,start},trim,.48f);
            quad({x,wheelTop,start},{side,wheelTop,start},{tail,wheelTop,end},
                 {x,wheelTop,end},trim,.75f);
            quad({x,floor,rise},{x,floor,step},{x,wheelTop,step},{x,wheelTop,start},carpet,.65f);
            quad({x,cargo,step},{x,cargo,end},{x,wheelTop,end},{x,wheelTop,step},carpet,.65f);
            quad({x,sill,end},{tail,sill,end},{tail,wheelTop,end},{x,wheelTop,end},trim,.46f);
            // Scuff plates with a short return at the open door.
            quad({side,floor,foot},{side,floor,rise},
                 {side-sign*.045f,floor+.024f,rise},{side-sign*.045f,floor+.024f,foot},trim);
            quad({side-sign*.03f,floor-.022f,foot},{side-sign*.03f,floor-.022f,rise},
                 {side,floor,rise},{side,floor,foot},carpet,.45f);
        }
        // The rear divider follows the step between the tubs. Only extend
        // the shelf a short distance aft so an open hatch exposes the well.
        band({inner,floor,step},{inner,wheelTop,partition},trim,.46f);
        const V shelf{w-.05f,f.shelfY,partition+.06f};
        band({w,wheelTop,partition},shelf,trim,.80f);
        band(shelf,{w-.07f,f.shelfY,partition+.21f},dash);
        band({inner,sill,end},{inner,cargo+.035f,end},carpet,.45f);
        if (car.seats.size()>2) rearBench(f,inner,car.seats[2].eyePosition);
    }

    void truck(const Fit& f, const VehicleConfig& car) {
        // A low central footwell with a raised cover on each side of
        // the cab clears the front tires even at full suspension bump.
        const float w = f.halfWidth, back = f.dividerZ;
        const float foot = frontRow(f,f.cowlZ+.045f,car);
        const float top = car.wheels[0].y+car.tireRadius+car.suspension.compressionTravel+.025f;
        band({w,floorY,foot},{w,floorY,back},carpet,.57f);
        band({w,floorY,back},{w,f.shelfY,back},trim,.55f);
        for (float sign : {-1.f,1.f}) {
            const float x = sign*w, inner = sign*.47f;
            quad({inner,floorY,-1.29f},{inner,floorY,back},{inner,top,back},{inner,top,-1.29f},carpet,.55f);
            quad({inner,top,-1.29f},{x,top,-1.29f},{x,top,back},{inner,top,back},trim);
            quad({inner,floorY,-1.29f},{x,floorY,-1.29f},{x,top,-1.29f},{inner,top,-1.29f},trim);
            quad({x,floorY,foot},{x,floorY,back},{x,top,back},{x,top,foot},trim,.48f);
            quad({x,-.29f,foot},{x,-.29f,-1.23f},{x,floorY,-1.10f},{x,floorY,foot},carpet);
            quad({x,-.29f,-.66f},{x,-.29f,back},{x,floorY,back},{x,floorY,-.79f},carpet);
        }
    }
};
}

std::optional<VehicleInterior> prepareVehicleInterior(const VehicleConfig& config, std::vector<Model>& levels,
                                                      const PlayerSeatFit& seat) {
    const auto fit = std::find_if(std::begin(fits),std::end(fits),
        [&](const Fit& f){return f.id==config.id;});
    if (fit==std::end(fits) || levels.empty() || config.seats.empty()) return std::nullopt;
    for (std::size_t i=0; i<levels.size() && i<2; ++i) clearCabin(levels[i],*fit);
    Cabin cabin;
    cabin.floorY = config.seats.front().eyePosition.y-seat.floorDepth;
    if (fit->tailZ==0) cabin.truck(*fit,config);
    else cabin.car(*fit,config);
    cabin.steeringColumn(config.seats.front().eyePosition,seat);
    Cabin wheel;
    wheel.steeringWheel(seat);
    return VehicleInterior{std::move(cabin.mesh),std::move(wheel.mesh)};
}
}
