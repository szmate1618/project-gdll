#include "vehicle_collision.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace viewer {
namespace {
using V = glm::vec3;
V vector(b3Vec3 v) { return {v.x,v.y,v.z}; }
b3Vec3 vector(V v) { return {v.x,v.y,v.z}; }
b3Quat quaternion(glm::quat q) { return {{q.x,q.y,q.z},q.w}; }

VehicleCollision::Hull own(b3HullData* hull) {
    if (!hull) throw std::runtime_error("Cannot build vehicle collision hull");
    return {hull,b3DestroyHull};
}

std::optional<VehicleCollision::Cabin> keiCabin(const VehicleConfig& car) {
    const auto lo=car.cabin->center-car.cabin->halfExtents;
    const auto hi=car.cabin->center+car.cabin->halfExtents;
    // Fit the footwell below the solid upper cab. Leave clearance for the
    // seated hip and spine capsules, whose centres lie on the visual rig.
    const float floor=-.131f, cushion=-.064f;
    const V innerLo{lo.x+.035f,floor,lo.z+.030f}, innerHi=hi-V(.035f,.029f,.035f);
    if (car.seats.size()!=2 || innerHi.y<.85f || innerLo.z> -1.4f || innerHi.z<-.53f) return {};
    for (const auto& seat:car.seats)
        if (seat.eyePosition.x-.25f<innerLo.x || seat.eyePosition.x+.25f>innerHi.x) return {};
    VehicleCollision::Cabin result{innerLo,innerHi,{0,.649f-vehiclePivotHeight,.55f},.20f-vehiclePivotHeight,{}};
    const auto surface=[&](V a,V b) {
        const auto h=(b-a)*.5f;
        const auto hull=b3MakeOffsetBoxHull(h.x,h.y,h.z,vector(a+h));
        result.surfaces.push_back(own(b3CloneHull(&hull.base)));
    };
    const float width=car.bodyWidth.value_or(car.dimensions.x)*.5f;
    surface({-width,result.underside,-car.dimensions.z*.5f},{width,floor,-.465f});
    surface({lo.x,innerHi.y,lo.z},hi);
    surface({lo.x,floor,lo.z},{hi.x,innerHi.y,innerLo.z});
    surface({lo.x,floor,innerHi.z},{hi.x,innerHi.y,hi.z});
    surface({lo.x,floor,lo.z},{innerLo.x,innerHi.y,hi.z});
    surface({innerHi.x,floor,lo.z},{hi.x,innerHi.y,hi.z});
    for (const auto& seat:car.seats) {
        const float x=seat.eyePosition.x;
        surface({x-.25f,floor,-.966f},{x+.25f,cushion,-.53f});
        surface({x-.245f,cushion,-.587f},{x+.245f,.633f,-.515f});
    }
    return result;
}

VehicleCollision::Hull tireHull(const VehicleConfig& c) {
    const float r = c.tireRadius, w = c.tireWidth;
    if (w <= r) return own(b3CreateCylinder(w,r,-w*.5f,24));

    // On extra-wide models such as the Corolla, a flat tread spanning the
    // full mesh width resists steering. Bevel both shoulders while retaining
    // the sidewalls for curb and object contacts. Four rings of 16 points
    // keep the single convex hull within Box3D's edge limit.
    const float tread = r*.60f;
    constexpr int sides = 16;
    std::array<b3Vec3, 4*sides> points;
    for (int i=0; i<sides; ++i) {
        const float angle = 2*B3_PI*i/sides;
        const float x = r*std::cos(angle), z = r*std::sin(angle);
        points[4*i]   = {x*.93f, -w*.5f, z*.93f};
        points[4*i+1] = {x, -tread*.5f, z};
        points[4*i+2] = {x,  tread*.5f, z};
        points[4*i+3] = {x*.93f,  w*.5f, z*.93f};
    }
    return own(b3CreateHull(points.data(),points.size(),points.size()));
}

// LOD0 body landmarks in metres. The two widths exclude mirrors. Vertical
// heights are above the neutral road, longitudinal coordinates increase aft.
// A flat bonnet and roof support small props. Sloping glass joins the two.
struct CarFit {
    std::string_view id;
    float halfWidth, clearance, belt, roofHalfWidth, roofHeight;
    float glassFront, roofFront, roofBack, glassBack;
};
constexpr CarFit fits[]{
    {"volkswagen_golf_mk1_1983", .799f,.206f,.853f,.58f,1.397f, -.8f,-.27f,1.28f,1.82f},
    {"toyota_corolla_1999",      .833f,.209f,.905f,.63f,1.381f, -.86f,-.21f,1.46f,1.98f},
    {"volkswagen_golf_v_2006",   .847f,.148f,.973f,.59f,1.46f, -1.02f,-.1f,1.56f,2.01f},
    {"mercedes_benz_s_500_1995", .95f,.194f,.983f,.713f,1.484f, -1.08f,-.25f,1.02f,1.95f},
    {"volvo_v70",                .865f,.205f,.962f,.726f,1.428f, -1.001f,-.26f,2.053f,2.323f},
    {"suzuki_grand_vitara_2000", .889f,.258f,1.096f,.715f,1.74f, -1.04f,-.31f,1.52f,1.93f},
    {"ford_focus_2005",          .841f,.215f,.893f,.697f,1.416f, -1.38f,-.15f,1.71f,2.16f},
    {"lada_2107",                .75f,.231f,.913f,.549f,1.434f, -1.1f,-.6f,.84f,1.3f},
    {"opel_astra_2008",          .847f,.195f,.925f,.595f,1.46f, -1.04f,-.13f,1.21f,1.98f},
    {"opel_corsa_b",             .785f,.209f,.876f,.574f,1.405f, -.87f,-.22f,1.12f,1.71f},
    {"fiat_126p_maluch_basic",   .634f,.185f,.825f,.48f,1.326f, -.81f,-.36f,.81f,1.4f},
    {"fiat_126p_maluch_flat",    .631f,.187f,.824f,.485f,1.33f, -.81f,-.36f,.8f,1.4f},
    {"fiat_126p_maluch_tuned",   .622f,.174f,.784f,.464f,1.256f, -.81f,-.33f,.83f,1.4f},
    {"volkswagen_passat_b8",     .888f,.204f,.972f,.644f,1.44f, -1.28f,-.39f,.84f,2.03f},
    {"suzuki_swift_2024",        .848f,.207f,.945f,.631f,1.476f, -1.06f,-.39f,1.33f,1.83f},
    {"skoda_octavia_2001",       .854f,.179f,.896f,.616f,1.424f, -1.13f,-.33f,1.04f,2.05f},
};

struct Frame {
    V center;
    glm::quat rotation;
    V local(V p) const { return glm::conjugate(rotation)*(p-center); }
    b3Capsule capsule(V feet, float radius, float height, float skin) const {
        return {vector(local(feet+V(0,radius,0))),vector(local(feet+V(0,height-radius,0))),radius+skin};
    }
};
Frame frameOf(b3ShapeId shape) {
    const auto body = b3Shape_GetBody(shape);
    const auto p = b3Body_GetPosition(body);
    const auto q = b3Body_GetRotation(body);
    return {{p.x,p.y,p.z},{q.s,q.v.x,q.v.y,q.v.z}};
}

template<class Collide>
std::optional<Contact> deepest(const Frame& frame, Collide collide, V* center = nullptr) {
    std::array<b3LocalManifoldPoint,8> points{};
    b3LocalManifold manifold{};
    manifold.points = points.data();
    collide(&manifold,static_cast<int>(points.size()));
    const b3LocalManifoldPoint* hit = nullptr;
    for (int i=0; i<manifold.pointCount; ++i)
        if (points[i].separation < (hit ? hit->separation : 0.f)) hit = &points[i];
    if (!hit) return {};
    if (center) {
        // The end chosen by the deepest point can flip between knee and
        // waist on a flat bumper. Average the equally loaded contact patch.
        V sum(0);
        int count = 0;
        for (int i = 0; i < manifold.pointCount; ++i) {
            if (points[i].separation > hit->separation + .01f) continue;
            sum += vector(points[i].point);
            ++count;
        }
        *center = frame.center + frame.rotation * (sum / float(count));
    }
    return Contact{frame.rotation*vector(manifold.normal), frame.center+frame.rotation*vector(hit->point), -hit->separation};
}
std::optional<Contact> capsuleContact(const Frame& frame, const b3HullData* hull, const b3Capsule& capsule, V* center = nullptr) {
    return deepest(frame,[&](b3LocalManifold* manifold,int capacity) {
        b3SimplexCache cache{};
        b3CollideHullAndCapsule(manifold,capacity,hull,&capsule,b3Transform_identity,&cache);
    }, center);
}
} // namespace

VehicleCollision::VehicleCollision(const VehicleConfig& c) : panels(c), tire(tireHull(c)) {
    const auto add = [&](Hull hull) {
        const auto bounds = b3ComputeHullAABB(hull.get(),b3Transform_identity);
        const auto extent = glm::max(glm::abs(vector(bounds.lowerBound)),glm::abs(vector(bounds.upperBound)));
        radius = std::max(radius,glm::length(extent));
        body.push_back({std::move(hull),bounds});
    };
    const auto box = [&](float halfWidth,float bottom,float top,float front,float back,float x=0.f) {
        const auto shape = b3MakeOffsetBoxHull(halfWidth,(top-bottom)*.5f,(back-front)*.5f,
                                                {x,(top+bottom)*.5f-vehiclePivotHeight,(front+back)*.5f});
        add(own(b3CloneHull(&shape.base)));
    };
    const auto cab = [&] {
        const auto& cabin = *c.cabin;
        const auto h = cabin.halfExtents;
        const auto shape = b3MakeOffsetBoxHull(h.x,h.y,h.z,vector(cabin.center));
        add(own(b3CloneHull(&shape.base)));
    };
    const float width = c.bodyWidth.value_or(c.dimensions.x)*.5f, end = c.dimensions.z*.5f;
    const auto fit = std::find_if(std::begin(fits),std::end(fits),[&](const CarFit& f){return f.id==c.id;});
    // Keep a valid generic profile for resized custom definitions which no
    // longer contain the measured loading platform.
    const bool ural = c.cabin && c.id=="ural_4320" && end>3.60f && width>=1.25f && c.dimensions.y>2.95f;
    if (c.cabin && c.id=="japanese_kei_truck_1990s" && end>1.56f) {
        box(width,.20f,.71f,-end,-.465f);
        cab();
        cabin=keiCabin(c);
        for (auto& part:body) part.enclosesCabin=cabin.has_value();
        box(width,.307f,.649f,-.465f,end);
        for (float side : {-1.f,1.f}) box(.03f,.649f,.882f,-.465f,1.54f,side*(width-.03f));
        box(width,.649f,.882f,1.54f,end);
    } else if (ural) {
        // Narrow frame between the axles, bumper, bonnet and cab steps.
        box(.56f,.40f,1.314f,-3.56f,3.55f);
        box(1.17f,.815f,1.28f,-end,-3.40f);
        box(.73f,1.26f,2.00f,-3.45f,-2.02f);
        box(.94f,.79f,1.31f,-2.06f,-.86f);
        cab();
        // The narrow space behind the cab contains a toolbox on the left
        // and a fixed spare mounted across the truck on the right.
        box(.438f,1.155f,1.591f,-.844f,-.395f,-.486f);
        const auto spare = own(b3CreateCylinder(.39f,.63f,-.195f,16));
        const auto turn = glm::angleAxis(glm::half_pi<float>(),V(1,0,0));
        add(own(b3CloneAndTransformHull(spare.get(),{{.61f,1.819f-vehiclePivotHeight,-.596f},
                                                     quaternion(turn)},{1,1,1})));
        // Keep the 3.90 x 2.378 m cargo space hollow under the canvas.
        box(width,1.314f,1.420f,-.370f,end);
        for (float side : {-1.f,1.f}) box(.0305f,1.42f,2.925f,-.37f,end,side*1.2195f);
        box(1.189f,1.420f,2.925f,-.370f,-.3157f);
        box(1.189f,1.420f,2.305f,3.5843f,end);
        coveredTailgate = body.back().bounds;
        // The rear canvas hangs lower than the ceiling. Its central opening
        // is about 50 cm high above the tailgate, narrowing towards the sides.
        box(1.189f,2.795f,2.925f,3.55f,3.60f);
        for (float side : {-1.f,1.f}) box(.17f,2.305f,2.795f,3.55f,3.60f,side*1.019f);
        box(width,2.925f,c.dimensions.y,-.37f,end);
    } else if (fit!=std::end(fits) && !c.cabin) {
        const auto& f = *fit;
        const float side = std::min(width,f.halfWidth);
        box(side,f.clearance,f.belt,-end,end);
        std::array<b3Vec3,8> points;
        for (int i=0;i<8;++i) {
            const bool roof = i&4, rear = i&2;
            points[i] = {(i&1 ? 1.f : -1.f)*(roof ? f.roofHalfWidth : side),
                         (roof ? f.roofHeight : f.belt)-vehiclePivotHeight,
                         roof ? (rear ? f.roofBack : f.roofFront) : (rear ? f.glassBack : f.glassFront)};
        }
        add(own(b3CreateHull(points.data(),8,8)));
    } else {
        const float scale = c.dimensions.y/1.56f;
        box(width,.18f*scale,scale,-end,end);
        if (c.cabin) cab();
        else box(width*.85f,scale,c.dimensions.y,-end*.528f,end*.639f);
    }

    // Static cars need tire contacts, but no wheel bodies, joints or per-frame
    // rebuild. Bake each neutral tire into the chassis frame once per type.
    const auto axle = glm::angleAxis(-glm::half_pi<float>(),V(0,0,1));
    for (std::size_t i=0; i<(ural ? 6u : 4u); ++i) {
        const auto station = i < 4 ? i : i-2;
        const float dz = ural && i>=2 ? (i<4 ? -.7f : .7f) : 0.f;
        const auto center = c.wheels[station]+V(0,0,dz);
        tires.push_back({station,dz,own(b3CloneAndTransformHull(tire.get(),
                                      {vector(center),quaternion(axle)},{1,1,1}))});
    }
}

std::optional<Contact> vehicleContact(b3ShapeId shape, V feet, float radius, float height, float skin) {
    const auto frame = frameOf(shape);
    return capsuleContact(frame,b3Shape_GetHull(shape),frame.capsule(feet,radius,height,skin));
}
std::optional<Contact> vehicleContact(b3ShapeId shape, const CollisionBox& box, float skin) {
    const auto frame = frameOf(shape);
    const auto h = box.halfExtents+V(skin);
    const auto query = b3MakeBoxHull(h.x,h.y,h.z);
    const b3Transform relative{vector(frame.local(box.center)),quaternion(glm::conjugate(frame.rotation)*box.rotation)};
    return deepest(frame,[&](b3LocalManifold* manifold,int capacity) {
        b3SATCache cache{};
        b3CollideHulls(manifold,capacity,b3Shape_GetHull(shape),&query.base,relative,&cache);
    });
}

std::optional<Contact> VehicleCollision::impact(const BoxPose& pose, V feet, float r, float height, float skin, V* impactCenter) const {
    return capsuleImpact(pose, feet + V(0,r,0), feet + V(0,height-r,0), r + skin, impactCenter);
}

std::optional<Contact> VehicleCollision::capsuleImpact(const BoxPose& pose, V start, V end, float radius,
                                                       V* impactCenter) const {
    const Frame frame{pose.center,pose.rotation};
    const b3Capsule capsule{vector(frame.local(start)), vector(frame.local(end)), radius};
    const auto a = vector(capsule.center1), b = vector(capsule.center2);
    const auto low = glm::min(a,b)-V(capsule.radius), high = glm::max(a,b)+V(capsule.radius);
    std::optional<Contact> best;
    for (const auto& part : body) {
        if (glm::any(glm::greaterThan(low,vector(part.bounds.upperBound))) ||
            glm::any(glm::lessThan(high,vector(part.bounds.lowerBound)))) continue;
        V center(0);
        const auto hit = capsuleContact(frame,part.hull.get(),capsule,impactCenter ? &center : nullptr);
        if (hit && std::abs(hit->normal.y)<.995f && (!best || hit->depth>best->depth)) {
            best = hit;
            if (impactCenter) *impactCenter = center;
        }
    }
    return best;
}
} // namespace viewer
