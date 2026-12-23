#define GLM_ENABLE_EXPERIMENTAL
#include "zombie_gore_geometry.hpp"
#include "zombie_contents.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
// Low-resolution bands, branching creases and an off-center exposed core.
// Both halves share the same coordinates before the skeleton separates.
ImageData cutTexture() {
    constexpr int size = 64;
    ImageData image{size,size,{}};
    image.rgba.reserve(size * size * 4);
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const auto p = (glm::vec2(x,y) + .5f) * (2.f / size) - 1.f;
        const float angle = std::atan2(p.y,p.x);
        const float grain = std::sin(17*p.x + 5*p.y) + .45f*std::cos(24*p.y - 7*p.x);
        const float radius = glm::length(p) + .052f*grain + .035f*std::cos(7*angle);
        const float crease = std::sin(13*angle + 2.8f*radius + grain*.4f);
        glm::vec3 color = radius > .89f ? glm::vec3(64,10,19) :
                          radius > .78f ? glm::vec3(167,52,48) :
                          radius > .49f ? glm::vec3(126,19,30) : glm::vec3(81,9,24);
        color *= 1.f + .10f*grain + .12f*crease;
        if (crease > .88f && radius > .29f && radius < .8f) color *= .53f;
        const float core = glm::length((p - glm::vec2(.09f,-.04f))*glm::vec2(1.13f,.85f)) + .028f*grain;
        if (core < .23f) color = core < .13f ? glm::vec3(109,40,42) : glm::vec3(213,161,115);
        image.rgba.insert(image.rgba.end(), {std::uint8_t(color.r),std::uint8_t(color.g),std::uint8_t(color.b),255});
    }
    return image;
}
}

Model shadedZombieCut(const Model& prepared) {
    Model result = prepared;
    if (result.primitives.size() != 2) return result;
    auto& cut = result.primitives[1];
    if (cut.material < 0 || cut.material == result.primitives.front().material ||
        std::size_t(cut.material) >= result.materials.size()) return result;
    auto& material = result.materials[cut.material];
    if (material.baseColorTexture >= 0) return result;
    // Area-weighted plane, flipping the opposing side toward the first face.
    glm::vec3 normal(0);
    for (std::size_t i = 0; i + 2 < cut.indices.size(); i += 3) {
        const auto a = cut.vertices[cut.indices[i]].position;
        auto area = glm::cross(cut.vertices[cut.indices[i+1]].position-a,
                               cut.vertices[cut.indices[i+2]].position-a);
        normal += glm::dot(normal, area) < 0 ? -area : area;
    }
    if (glm::length(normal) < 1e-8f) return result;
    normal = glm::normalize(normal);
    const auto u = glm::normalize(glm::cross(normal,std::abs(normal.y) > .9f ? glm::vec3(1,0,0) : glm::vec3(0,1,0)));
    const auto v = glm::cross(normal,u);
    glm::vec2 low(1e9f), high(-1e9f);
    for (auto& vertex : cut.vertices) {
        vertex.uv = {glm::dot(vertex.position,u), glm::dot(vertex.position,v)};
        low = glm::min(low, vertex.uv);
        high = glm::max(high, vertex.uv);
    }
    for (auto& vertex : cut.vertices)
        vertex.uv = (vertex.uv-low)/glm::max(high-low,glm::vec2(1e-6f));
    material.baseColor = glm::vec4(1);
    material.baseColorTexture = int(result.textures.size());
    result.textures.push_back({int(result.images.size()),9987,9729,33071,33071});
    static const auto texture = cutTexture();
    result.images.push_back(texture);
    return result;
}

glm::mat4 ZombieContentPose::pieceTransform() const {
    static constexpr std::array<glm::vec3,3> shapes{{{1,.8f,1},{.69f,1,.76f},{.93f,.96f,.72f}}};
    // Match the old boxes' projected area. Turn alternate pieces around local
    // X to show the opposite flank without changing winding or physics.
    auto scale = brain() ? glm::vec3(1,.86f,1) : 1.62f * shapes[(slot()+owner())%shapes.size()];
    if (slot()%2) scale *= glm::vec3(1,-1,-1);
    return glm::scale(glm::translate(glm::mat4(1),center)*glm::mat4_cast(rotation),pieceSize*scale);
}

namespace {
constexpr int sides = 9;
template<class Ring, class Colour>
Model facetedContents(int rows, Ring ring, Colour colour) {
    Model model;
    model.materials.emplace_back();
    auto& mesh = model.primitives.emplace_back();
    mesh.material = 0;
    const auto face = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, int row, int side) {
        const auto n = glm::normalize(glm::cross(b-a,c-a));
        const auto color = glm::vec4(colour(row,side),1);
        for (auto p : {a,b,c}) {
            mesh.indices.push_back(std::uint32_t(mesh.vertices.size()));
            mesh.vertices.push_back({p,n,{},color});
        }
    };
    for (int row = -1; row < rows; ++row) for (int i = 0; i < sides; ++i) {
        const auto a = ring(row,i), b = ring(row+1,i), c = ring(row+1,i+1), d = ring(row,i+1);
        if (row + 1 < rows) face(a,b,c,row,i);
        if (row >= 0) face(a,c,d,row,i);
    }
    model.draws.push_back({0,glm::mat4(1),"Cavity contents"});
    model.boundsMin = glm::vec3(-.5f);
    model.boundsMax = glm::vec3(.5f);
    return model;
}
}

Model zombieCavityContents(bool brain) {
    // Uneven lobes joined by a pinched fold. Flat normals and distinct facet
    // colors match the character palette. Stay inside the original unit box.
    constexpr std::array<float,5> radii{.235f,.405f,.36f,.425f,.29f};
    const auto ring = [&](int row, int i) {
        if (row < 0) return glm::vec3(-.06f,-.49f,.035f);
        if (row >= int(radii.size())) return glm::vec3(.09f,.49f,-.035f);
        const float a = float(i % sides) * 6.2831853f / sides + .17f * row;
        const float r = radii[row] * (1.f + .09f*std::sin(3*a + row));
        return glm::vec3(r*std::cos(a) + .037f*(row-2),
                         .18f*(row-2) + .03f*std::sin(2*a + .8f*row), r*std::sin(a)*.91f + .04f*std::cos(1.7f*row));
    };
    // Keep broad patches of colour together as the pieces turn. The two
    // lobes meet at a dark crease, with a warmer highlight on one flank.
    constexpr std::array<glm::vec3, sides> lower{{
        {.31f,.021f,.028f}, {.37f,.039f,.034f}, {.27f,.014f,.019f},
        {.18f,.008f,.026f}, {.14f,.006f,.029f}, {.19f,.011f,.039f},
        {.24f,.013f,.046f}, {.23f,.008f,.025f}, {.29f,.015f,.022f}}};
    constexpr std::array<glm::vec3, sides> upper{{
        {.16f,.011f,.046f}, {.12f,.009f,.048f}, {.17f,.015f,.055f},
        {.32f,.043f,.055f}, {.45f,.069f,.057f}, {.27f,.020f,.017f},
        {.23f,.011f,.014f}, {.22f,.009f,.022f}, {.19f,.013f,.033f}}};
    return facetedContents(int(radii.size()),ring,[&](int row,int side) {
        const float tint = .8f + .2f*std::sin(float(11*side + 7*row));
        if (brain) {
            if (row == 1) return tint*glm::vec3(.30f,.145f,.18f);
            return tint*glm::mix(glm::vec3(.47f,.31f,.35f),glm::vec3(.73f,.52f,.51f),
                            .5f+.5f*std::sin(1.7f*side+row));
        }
        return tint*(row == 1 ? glm::vec3(.075f,.003f,.014f) : (row < 1 ? lower : upper)[side]);
    });
}

Model zombieRopeSegment() {
    // One uninterrupted shaft. Rounded caps overlap at the shared points.
    constexpr std::array<float,4> heights{-.47f,-.41f,.41f,.47f};
    constexpr std::array<float,4> radii{.35f,.5f,.5f,.35f};
    const auto ring=[&](int row,int i) {
        if (row < 0) return glm::vec3(0,-.5f,0);
        if (row >= int(radii.size())) return glm::vec3(0,.5f,0);
        const float a = float(i % sides)*6.2831853f/sides;
        return glm::vec3(radii[row]*std::cos(a),heights[row],radii[row]*std::sin(a));
    };
    return facetedContents(int(radii.size()),ring,[](int,int) { return glm::vec3(.30f,.08f,.08f); });
}

glm::mat4 zombieRopeTransform(glm::vec3 start, glm::vec3 end) {
    const auto length=glm::length(end-start);
    const auto rotation=length>1e-6f ? glm::rotation(glm::vec3(0,1,0),(end-start)/length) : glm::quat(1,0,0,0);
    constexpr float width=ZombieContentPose::diameter;
    return glm::scale(glm::translate(glm::mat4(1),(start+end)*.5f)*glm::mat4_cast(rotation),
                      {width,length+width,width});
}
} // namespace viewer
