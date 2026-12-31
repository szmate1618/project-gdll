#include "character_mesh.hpp"
#include "application_paths.hpp"
#include "character_canvas.hpp"
#include "player_dimensions.hpp"
#include "player_fists.hpp"
#include "player_model.hpp"
#include "resources.hpp"

#include <algorithm>
#include <cstddef>

namespace multiplayer {
namespace {
// The six images still describe the box in metres. Reserve unused margins
// for surfaces the box cannot see, or an inner thigh would share texels
// with the opposite outer thigh, an arm with the ribs, etc.
glm::vec3 canvasPoint(glm::vec3 p, glm::vec3 center, int face, bool arm) {
    if (face == 0) {
        // Fit the head to the saved 42 cm stamp and the torso below it.
        constexpr float half = CharacterCanvas::faceSize * .5f;
        constexpr float chin = CharacterCanvas::faceCenter - half;
        if (center.y > 1.55f) {
            p.x *= half / .080f;
            p.y = std::max(chin, CharacterCanvas::faceCenter + (p.y - 1.665f) * (half / .105f));
        } else if (p.y > 1.05f) {
            const float limit = chin - standingPlayerSize.y / CharacterCanvas::resolution;
            p.y = glm::mix(1.05f, limit, std::min(1.f, (p.y - 1.05f) / .50f));
        }
    } else if (face == 1 && arm && center.y < .95f) {
        // The fingers line up in a rear projection. Project the back of
        // each hand obliquely to fit the spread inside the canvas edge.
        p.x = .5f * p.x + glm::sign(center.x) * (.125f - .5f * p.z);
    } else if (face == 2 || face == 3) {
        const bool inward = face == 2 ? center.x < 0 : center.x > 0;
        if (inward) {
            // Front edge of the side image, hands above the inner thighs.
            p.z = .16f + .18f * p.z;
            if (arm || center.y > 1.1f) p.y = 1.05f + .7f * (p.y - .7f);
        } else if (arm) {
            // Back edge. Leave the torso and outer legs in place.
            p.z = -.17f + .14f * p.z;
        }
    } else if (face == 4 && center.y < .3f) {
        p.z = .10f + .8f * p.z; // Tops of feet clear the shoulders.
    } else if (face >= 4 && center.y > .3f && (arm || center.y < 1.2f)) {
        // Hips and exposed sleeve edges must clear the chin and soles.
        p.z = -.16f + .2f * p.z;
    }
    return p;
}

// Select one canvas layer per triangle in the bind pose. Paint follows the
// skin through turns, arm swings and foot placement without switching layers.
void appendPart(std::vector<CharacterVertex>& vertices, const std::vector<viewer::PlayerSkinVertex>& mesh, bool arm) {
    const auto& surfaces = CharacterCanvas::surfaces();
    for (std::size_t i = 0; i < mesh.size(); i += 3) {
        const auto a = mesh[i].position, b = mesh[i+1].position, c = mesh[i+2].position;
        const auto normal = glm::cross(b-a, c-a);
        const auto surface = std::max_element(surfaces.begin(), surfaces.end(), [&](const auto& u, const auto& v) {
            return glm::dot(normal, u.normal) < glm::dot(normal, v.normal);
        });
        const int face = static_cast<int>(surface - surfaces.begin());
        const auto center = (a + b + c) / 3.f;
        for (auto k = i; k < i + 3; ++k) {
            const auto& v = mesh[k];
            const auto p = canvasPoint(v.position, center, face, arm);
            const auto coordinate = [&](glm::vec3 edge) {
                return glm::dot(p - surface->origin, edge) / glm::dot(edge, edge);
            };
            vertices.push_back({v.position, {coordinate(surface->across), coordinate(surface->down)},
                                static_cast<float>(face), v.joints, v.weights, v.garment, float(v.fabric)});
        }
    }
}
} // namespace

std::vector<viewer::PlayerSkinVertex> localPlayerSkin() {
    const auto& directory = viewer::executableDirectory();
    // Only a development build looks for a key outside its own folder.
    const auto key = directory == resourceRoot() ? std::filesystem::path{} :
        directory.parent_path() / "private-player/human.key";
    return viewer::playerModel(directory / "assets/player/human.gdr", key);
}

std::vector<CharacterVertex> characterBox() {
    const std::array<glm::vec2, 4> corners{{{0,0},{1,0},{1,1},{0,1}}};
    std::vector<CharacterVertex> vertices;
    for (int face = 0; face < CharacterCanvas::faceCount; ++face) for (const int corner : {0,2,1,0,3,2}) {
        const auto uv = corners[corner];
        const auto point = CharacterCanvas::surfacePoint(face, uv);
        vertices.push_back({point, uv, float(face)});
    }
    return vertices;
}

CharacterMesh::CharacterMesh(const std::vector<viewer::PlayerSkinVertex>& skin, const viewer::PlayerOutfit& outfit) {
    const viewer::PlayerFistMesh parts(skin, outfit);
    vertices.reserve(skin.size());
    appendPart(vertices, parts.torso, false);
    for (const auto& arm : parts.arms) appendPart(vertices, arm, true);
    bodyCount = static_cast<int>(vertices.size());
    for (int i = 0; i < 2; ++i) {
        hands[i].open = static_cast<int>(vertices.size());
        hands[i].openCount = static_cast<int>(parts.open[i].size());
        appendPart(vertices, parts.open[i], true);
    }
    for (int i = 0; i < 2; ++i) {
        hands[i].closed = static_cast<int>(vertices.size());
        hands[i].closedCount = static_cast<int>(parts.closed[i].size());
        appendPart(vertices, parts.closed[i], true);
    }
    for (int i = 0; i < 2; ++i) {
        hands[i].grip = static_cast<int>(vertices.size());
        appendPart(vertices, parts.grip(i), true);
    }
}

CharacterFabric::CharacterFabric(GLuint program)
    : print_(glGetUniformLocation(program, "uPrint")), cuff_(glGetUniformLocation(program, "uCuff")),
      dyes_(glGetUniformLocation(program, "uDyes[0]")) {}

void CharacterFabric::apply(const viewer::CharacterOutfit& outfit) const {
    using viewer::ClothingSlot;
    const auto* shirt = outfit[ClothingSlot::Upper].style;
    const auto* legs = outfit[ClothingSlot::Lower].style;
    glUniform1i(print_, shirt ? shirt->print : 0);
    glUniform1f(cuff_, legs && legs->id == "shorts" ? .615f : legs && legs->id == "underwear" ? .79f : .164f);
    std::array<float, 36> palette;
    auto out = palette.begin();
    for (auto slot : {ClothingSlot::Face, ClothingSlot::Upper, ClothingSlot::Lower, ClothingSlot::Feet})
        for (const auto& color : outfit[slot].colors)
            for (int i = 0; i < 3; ++i) *out++ = color[i] / 255.f;
    glUniform3fv(dyes_, 12, palette.data());
}

void uploadCharacterMesh(GLuint& vao, GLuint& vbo, const std::vector<CharacterVertex>& vertices) {
    if (!vao) glGenVertexArrays(1, &vao);
    if (!vbo) glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(CharacterVertex)), vertices.data(), GL_STATIC_DRAW);
    const auto attribute = [](GLuint slot, GLint count, std::size_t offset) {
        glEnableVertexAttribArray(slot);
        glVertexAttribPointer(slot, count, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void*>(offset));
    };
    attribute(0, 3, offsetof(CharacterVertex, position));
    attribute(1, 2, offsetof(CharacterVertex, uv));
    attribute(2, 1, offsetof(CharacterVertex, face));
    attribute(3, 4, offsetof(CharacterVertex, joints));
    attribute(4, 4, offsetof(CharacterVertex, weights));
    attribute(5, 4, offsetof(CharacterVertex, garment));
    attribute(6, 1, offsetof(CharacterVertex, fabric));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
} // namespace multiplayer
