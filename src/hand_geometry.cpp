#include "first_person_hands.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
using glm::vec3;
using Mesh = std::vector<HandVertex>;
using Pose = ViewHand::Pose;
constexpr vec3 skin{.80f,.56f,.40f}, nail{.91f,.68f,.55f};
constexpr float d = .70710678f;
constexpr std::array<glm::vec2,8> circle{{{1,0},{d,d},{0,1},{-d,d},{-1,0},{-d,-d},{0,-1},{d,-d}}};

vec3 unit(vec3 v, vec3 fallback) {
    const auto length = glm::length(v);
    return length > 1e-5f ? v / length : fallback;
}

struct Joint {
    vec3 center;
    float width, thickness;
    float shade = 1;
};

// Continuous tapered sections through wrist, knuckles and finger joints.
// Keep the broad axis aligned with the palm even when the wrist rolls.
void sweep(Mesh& mesh, vec3 across, std::initializer_list<Joint> joints) {
    std::array<HandVertex,8> ring, previous;
    const auto triangle = [&](HandVertex a, HandVertex b, HandVertex c) {
        const auto n = unit(glm::cross(b.position-a.position,c.position-a.position),a.normal);
        for (auto v : {a,b,c}) {
            v.normal = unit(v.normal + .65f*n,n);
            mesh.push_back(v);
        }
    };
    for (auto j = joints.begin(); j != joints.end(); ++j) {
        const auto first = j == joints.begin(), last = j + 1 == joints.end();
        const auto tangent = unit((last ? j : j+1)->center - (first ? j : j-1)->center,{0,0,-1});
        const auto ref = std::abs(tangent.y) < .9f ? vec3(0,1,0) : vec3(1,0,0);
        const auto v = unit(glm::cross(tangent,across),glm::normalize(glm::cross(tangent,ref)));
        const auto u = glm::cross(v,tangent);
        for (std::size_t k = 0; k < circle.size(); ++k) {
            const auto c = circle[k];
            const auto normal = glm::normalize(c.x*j->thickness*u + c.y*j->width*v);
            ring[k] = {j->center + c.x*j->width*u + c.y*j->thickness*v,normal,skin*j->shade};
        }
        for (std::size_t k = 0; k < ring.size(); ++k) {
            const auto m = (k+1)%ring.size();
            if (first) triangle({j->center,-tangent,skin*j->shade},ring[m],ring[k]);
            else {
                triangle(previous[k],previous[m],ring[m]);
                triangle(previous[k],ring[m],ring[k]);
            }
            if (last) triangle({j->center,tangent,skin*j->shade},ring[k],ring[m]);
        }
        previous = ring;
    }
}

void digit(Mesh& mesh, vec3 axis, vec3 base, vec3 knuckle, vec3 bend, vec3 last, vec3 tip,
           float r, vec3 outward) {
    sweep(mesh,axis,{{base,r*1.03f,r*1.12f,.93f},{knuckle,r,r*1.08f},{bend,r*.95f,r,.95f},
                    {last,r*.84f,r*.87f},{glm::mix(last,tip,.72f),r*.78f,r*.77f},
                    {tip,r*.54f,r*.5f,.95f}});
    const auto along = unit(tip-last,{0,0,-1});
    const auto width = unit(glm::cross(outward,along),axis);
    const auto normal = glm::cross(along,width);
    const auto a = last + r*.88f*normal;
    const auto b = glm::mix(last,tip,.78f) + r*.77f*normal;
    for (auto p : {a-r*.50f*width,b-r*.47f*width,b+r*.47f*width,
                   b+r*.47f*width,a+r*.50f*width,a-r*.50f*width})
        mesh.push_back({p,normal,nail});
}

void arm(Mesh& mesh, float side, vec3 wrist, vec3 axis) {
    // Solve the elbow below and outside the grip. A bladed shooting stance
    // leads with the support shoulder. Beyond normal reach keep the contact
    // fixed on the drawn object and let the elbow extend towards it.
    const vec3 shoulder{side*.207f,-.235f,side > 0 ? .045f : -.118f};
    const auto delta = wrist-shoulder;
    const float distance = std::max(.06f,glm::length(delta));
    const auto direction = unit(delta,{0,0,-1});
    const vec3 pole{side*.48f,-1,.16f};
    const auto outside = unit(pole-direction*glm::dot(pole,direction),{0,-1,0});
    constexpr float upper = .31f, lower = .28f;
    const float along = .5f*(distance + (upper*upper-lower*lower)/distance);
    const float bend = std::sqrt(std::max(.0016f,upper*upper-along*along));
    const auto elbow = shoulder+along*direction+bend*outside;
    const auto forearm = unit(wrist-elbow,direction);
    const auto broad = unit(axis-forearm*glm::dot(axis,forearm),{1,0,0});
    sweep(mesh,broad,{{shoulder,.068f,.067f,.83f},{glm::mix(shoulder,elbow,.51f),.055f,.061f,.9f},
        {elbow,.045f,.046f,.92f},{glm::mix(elbow,wrist,.32f),.047f,.051f,.96f},
        {glm::mix(elbow,wrist,.67f),.039f,.034f},{wrist-.019f*forearm,.031f,.024f,.94f},
        {wrist,.032f,.024f},{wrist+.014f*forearm,.027f,.021f}});
}

void append(Mesh& mesh, const ViewHand& hand, float side) {
    const auto axis = glm::normalize(hand.axis);
    const auto out = side*glm::normalize(glm::cross(axis,hand.back));
    const auto back = side*glm::cross(out,axis);
    const auto p = [&](float x, float y, float z) { return hand.center+x*out+y*axis+z*back; };
    const bool flat = hand.pose == Pose::Flat, open = flat || hand.pose == Pose::Relaxed;
    const float x = hand.radii.x, z = hand.radii.y;
    const bool round = hand.pose == Pose::Round;
    const auto wrist = round ? p(.063f,-.015f,.064f) : p(.017f+.68f*x,-.012f,z+.061f);
    arm(mesh,side,wrist,axis);
    const auto knuckles = p(x+.014f,0,open ? -.024f : -.006f);
    sweep(mesh,axis,{{wrist+.01f*back,.029f,.021f,.94f},{wrist,.033f,.024f},
        {p(x+.017f,-.004f,round ? .036f : z*.86f+.026f),.041f,.022f},
        {knuckles+.009f*back,.044f,.017f},{knuckles-.007f*back,.039f,.012f,.96f}});
    for (int i=0; i<4; ++i) {
        const float y = .0208f*(1.5f-i);
        const float r = i==3 ? .009f : .0106f;
        const float length = i==3 ? .060f : i==2 ? .073f : i==1 ? .078f : .072f;
        const auto root = knuckles + axis*y;
        const auto base = root+.019f*back;
        if (open) {
            const float curl = flat ? .003f : .023f+.006f*i;
            const auto at = [&](float t) {
                return root + axis*y*(flat ? .17f : .35f)*t - back*(t*length) - out*(t*t*curl);
            };
            digit(mesh,axis,base,root,at(.45f),at(.74f),at(1),r,out);
        } else if (round) {
            // Trace the curved bottle/grenade body with the finger pads.
            const float arc = length/.054f;
            const auto around = [&](float t) {
                const auto angle = .12f+arc*t;
                return p(.054f*std::cos(angle),y,-.054f*std::sin(angle));
            };
            digit(mesh,axis,base,root,around(.40f),around(.76f),around(1),r,-back);
        } else if (i==0 && hand.trigger) {
            // The index curves through the guard, independently of the
            // three fingers wrapped below it.
            const auto pad = *hand.trigger;
            digit(mesh,axis,base,root,p(x+.012f,y+.005f,-z-.01f),
                  pad+out*.013f-back*.006f,pad-out*.006f,r,-back);
        } else {
            const auto a = p(x+.009f,y,-z*.72f);
            const auto b = p(x*.67f,y,-z-.009f);
            const auto c = p(-x*.51f,y,-z-.009f);
            const auto tip = p(-x-.007f,y,-z*.56f);
            if (hand.pose == Pose::Cup)
                digit(mesh,axis,base,root,a,b,p(x*.67f-length*.36f,y,-z-.009f),r,-back);
            else
                digit(mesh,axis,base,root,a,glm::mix(b,c,.63f),tip,r,-back-out);
        }
    }
    const auto heel = p(x*.75f+.014f,.012f,z+.039f);
    if (round) {
        digit(mesh,axis,p(.061f,.004f,.036f),p(.044f,.017f,.045f),p(.023f,.031f,.052f),
              p(.004f,.042f,.057f),p(-.019f,.046f,.050f),.014f,back);
    } else if (open) {
        digit(mesh,back,heel,p(.017f,.032f,.032f),p(.016f,.048f,.018f),
              p(.013f,.064f,.001f),p(flat ? .011f : -.007f,.072f,-.017f),.014f,out);
    } else {
        digit(mesh,axis,heel,p(x*.35f,.024f,z+.018f),p(-x*.62f,.034f,z+.015f),
              p(-x-.012f,.039f,z*.61f),p(-x-.012f,.034f,z*.61f-.026f),.014f,-out);
    }
}
} // namespace

void buildHandMesh(std::vector<HandVertex>& vertices, const ViewHands& hands, glm::vec3 tint) {
    vertices.clear();
    if (hands.left) append(vertices,*hands.left,-1);
    if (hands.right) append(vertices,*hands.right,1);
    for (auto& vertex : vertices) vertex.color *= tint;
}
} // namespace viewer
