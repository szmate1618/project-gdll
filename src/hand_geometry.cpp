#include "first_person_hands.hpp"
#include "../assets/player/wardrobe.hpp"
#include "../assets/player/work_gloves.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
using glm::vec3;
using Mesh = std::vector<HandVertex>;
using Pose = ViewHand::Pose;
constexpr vec3 skin{.80f,.56f,.40f};
constexpr float d = .70710678f;
constexpr std::array<glm::vec2,8> circle{{{1,0},{d,d},{0,1},{-d,d},{-1,0},{-d,-d},{0,-1},{d,-d}}};

vec3 unit(vec3 v, vec3 fallback) {
    const auto length = glm::length(v);
    return length > 1e-5f ? v / length : fallback;
}

struct Joint {
    vec3 center;
    float width, thickness;
    vec3 color; // Constant around the band ending at this joint.
};

// Continuous tapered sections through wrist, knuckles and finger joints.
// Keep the broad axis aligned with the palm even when the wrist rolls.
template<std::size_t N>
void sweep(Mesh& mesh, vec3 across, const std::array<Joint, N>& joints) {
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
            ring[k] = {j->center + c.x*j->width*u + c.y*j->thickness*v,normal,j->color};
        }
        // Keep panel boundaries sharp without splitting the surface.
        if (!first) {
            for (auto& vertex : previous) vertex.color = j->color;
        }
        for (std::size_t k = 0; k < ring.size(); ++k) {
            const auto m = (k+1)%ring.size();
            if (first) triangle({j->center,-tangent,j->color},ring[m],ring[k]);
            else {
                triangle(previous[k],previous[m],ring[m]);
                triangle(previous[k],ring[m],ring[k]);
            }
            if (last) triangle({j->center,tangent,j->color},ring[k],ring[m]);
        }
        previous = ring;
    }
}

// The Python profiles are expressed along five moving grip controls. Their
// fractional rows put the seams between bends without moving the contacts.
template<std::size_t N>
void fitted(Mesh& mesh, const PlayerOutfit& outfit, vec3 axis, const gloves::Section (&profile)[N],
            const std::array<vec3, 5>& controls, float scale = 1.f) {
    const auto* style = outfit.glove;
    std::array<Joint, N> joints;
    for (std::size_t i = 0; i < N; ++i) {
        const auto& row = profile[i];
        const auto k = std::min(std::size_t(row.along), controls.size() - 2);
        const bool covered = style && !(style->fingerless && row.tip);
        const float thickness = covered ? style->thickness : 0;
        joints[i] = {glm::mix(controls[k], controls[k+1], row.along - k),
                     (row.width + thickness * row.widthScale) * scale,
                     (row.depth + thickness * row.depthScale) * scale,
                     covered ? outfit.gloveColor(row.material) : skin};
    }
    sweep(mesh, axis, joints);
}

void arm(Mesh& mesh, float side, vec3 wrist, vec3 axis, const PlayerOutfit& outfit) {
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
    const auto* shirt = outfit.layers[Garment::shirt];
    const auto* sleeve = outfit.longSleeve();
    const auto* pads = outfit.layers[Garment::elbows];
    const auto section = [&](vec3 center, float width, float depth, const Garment* layer, float shade = 1.f) {
        const float extra = layer ? layer->clearance : 0;
        const auto color = !layer ? skin * shade : layer == pads ? outfit.padColor(*pads) : outfit.sleeveColor();
        return Joint{center, width + extra, depth + extra, color};
    };
    std::array<Joint, 7 + std::size(gloves::cuff)> sections{{
        section(shoulder,.068f,.067f,shirt,.83f),
        section(glm::mix(shoulder,elbow,wardrobe::sleeveEnd),.054f,.058f,shirt,.9f),
        section(glm::mix(shoulder,elbow,wardrobe::padStart),.049f,.052f,sleeve,.91f),
        section(elbow,.045f,.046f,pads ? pads : sleeve,.92f),
        section(glm::mix(elbow,wrist,wardrobe::padEnd),.047f,.050f,pads ? pads : sleeve,.95f),
        section(glm::mix(elbow,wrist,.36f),.047f,.051f,sleeve,.96f),
        section(glm::mix(elbow,wrist,.67f),.039f,.034f,sleeve)}};
    const float taperLength = .33f * glm::length(wrist - elbow);
    std::size_t next = sections.size() - std::size(gloves::cuff);
    for (const auto& band : gloves::cuff) {
        const float t = band.distance / taperLength;
        const bool covered = outfit.glove && band.padding > 0;
        const float padding = covered ? band.padding + outfit.glove->thickness - gloves::padding : 0;
        const auto color = covered ? outfit.gloveColor(band.material) : sleeve ? outfit.sleeveColor() : skin;
        sections[next++] = {wrist - band.distance * forearm,
                            .032f + .007f * t + padding, .024f + .010f * t + padding, color};
    }
    sweep(mesh, broad, sections);
}

void append(Mesh& mesh, const ViewHand& hand, float side, const PlayerOutfit& outfit) {
    const auto axis = glm::normalize(hand.axis);
    const auto out = side*glm::normalize(glm::cross(axis,hand.back));
    const auto back = side*glm::cross(out,axis);
    const auto p = [&](float x, float y, float z) { return hand.center+x*out+y*axis+z*back; };
    const bool flat = hand.pose == Pose::Flat, open = flat || hand.pose == Pose::Relaxed;
    const float x = hand.radii.x, z = hand.radii.y;
    const bool round = hand.pose == Pose::Round;
    auto wrist = round ? p(.063f,-.015f,.064f) : p(.017f+.68f*x,-.012f,z+.061f);
    if (hand.pose == Pose::Knife) {
        // As the point turns forward, let the heel trail the pommel.
        // The finger pads stay wrapped around the same handle.
        const float extension = glm::smoothstep(.2f,.98f,-axis.z);
        wrist = glm::mix(wrist,hand.center+vec3(.046f,-.012f,.070f),extension);
    }
    arm(mesh,side,wrist,axis,outfit);
    const auto knuckles = p(x+.014f,0,open ? -.024f : -.006f);
    fitted(mesh, outfit, axis, gloves::palm, {wrist+.01f*back, wrist,
        p(x+.017f,-.004f,round ? .036f : z*.86f+.026f), knuckles+.009f*back, knuckles-.007f*back});
    const auto digit = [&](vec3 along, vec3 base, vec3 knuckle, vec3 bend, vec3 last, vec3 tip, float r) {
        fitted(mesh, outfit, along, gloves::digit, {base, knuckle, bend, last, tip}, r);
    };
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
            digit(axis,base,root,at(.45f),at(.74f),at(1),r);
        } else if (round) {
            // Trace the curved bottle/grenade body with the finger pads.
            const float arc = length/.054f;
            const auto around = [&](float t) {
                const auto angle = .12f+arc*t;
                return p(.054f*std::cos(angle),y,-.054f*std::sin(angle));
            };
            digit(axis,base,root,around(.40f),around(.76f),around(1),r);
        } else if (i==0 && hand.trigger) {
            // The index curves through the guard, independently of the
            // three fingers wrapped below it.
            const auto pad = *hand.trigger;
            digit(axis,base,root,p(x+.012f,y+.005f,-z-.01f),
                  pad+out*.013f-back*.006f,pad-out*.006f,r);
        } else {
            const auto a = p(x+.009f,y,-z*.72f);
            const auto b = p(x*.67f,y,-z-.009f);
            const auto c = p(-x*.51f,y,-z-.009f);
            const auto tip = p(-x-.007f,y,-z*.56f);
            if (hand.pose == Pose::Cup)
                digit(axis,base,root,a,b,p(x*.67f-length*.36f,y,-z-.009f),r);
            else
                digit(axis,base,root,a,glm::mix(b,c,.63f),tip,r);
        }
    }
    const auto heel = p(x*.75f+.014f,.012f,z+.039f);
    if (round) {
        digit(axis,p(.061f,.004f,.036f),p(.044f,.017f,.045f),p(.023f,.031f,.052f),
              p(.004f,.042f,.057f),p(-.019f,.046f,.050f),.014f);
    } else if (open) {
        digit(back,heel,p(.017f,.032f,.032f),p(.016f,.048f,.018f),
              p(.013f,.064f,.001f),p(flat ? .011f : -.007f,.072f,-.017f),.014f);
    } else {
        digit(axis,heel,p(x*.35f,.024f,z+.018f),p(-x*.62f,.034f,z+.015f),
              p(-x-.012f,.039f,z*.61f),p(-x-.012f,.034f,z*.61f-.026f),.014f);
    }
}
} // namespace

void buildHandMesh(std::vector<HandVertex>& vertices, const ViewHands& hands, glm::vec3 tint,
                   const PlayerOutfit& outfit) {
    vertices.clear();
    if (hands.left) append(vertices,*hands.left,-1,outfit);
    if (hands.right) append(vertices,*hands.right,1,outfit);
    for (auto& vertex : vertices) vertex.color *= tint;
}
} // namespace viewer
