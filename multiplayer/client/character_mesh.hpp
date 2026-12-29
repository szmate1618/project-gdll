#pragma once

#include "opengl.hpp"
#include "player_clothing.hpp"
#include "player_rig.hpp"

namespace multiplayer {
// The menu draws these positions directly. In play, only the positions are
// skinned, so a saved stroke always follows the same bind-pose triangles.
struct CharacterVertex {
    glm::vec3 position;
    glm::vec2 uv;
    float face;
    glm::vec4 joints{}, weights{};
    glm::vec4 garment{};
    float fabric = 0;
};

std::vector<viewer::PlayerSkinVertex> localPlayerSkin();
std::vector<CharacterVertex> characterBox();

// The editor, live operators and ragdolls share the same bind-pose prints.
class CharacterFabric {
public:
    CharacterFabric() = default;
    explicit CharacterFabric(GLuint program);
    void apply(const viewer::CharacterOutfit& outfit) const;
private:
    GLint print_ = -1, cuff_ = -1, dyes_ = -1;
};

// Contiguous body, open hands, then alternative closed and gripping hands.
struct CharacterMesh {
    struct HandRange { int open, closed, grip, openCount, closedCount; };
    std::vector<CharacterVertex> vertices;
    std::array<HandRange, 2> hands{};
    int bodyCount = 0;
    int openCount() const { return bodyCount + hands[0].openCount + hands[1].openCount; }

    explicit CharacterMesh(const std::vector<viewer::PlayerSkinVertex>& skin,
                           const viewer::PlayerOutfit& outfit = viewer::playerOutfit());
};

// Caller owns the resulting GL objects. Both shaders share this layout.
void uploadCharacterMesh(GLuint& vao, GLuint& vbo, const std::vector<CharacterVertex>& vertices);
} // namespace multiplayer
