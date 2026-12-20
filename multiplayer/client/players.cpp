#include "scene_depth.hpp"
#include "players.hpp"
#include "player_body_renderer.hpp"
#include "player_fists.hpp"
#include "player_injury_animation.hpp"
#include "player_dimensions.hpp"
#include "application_paths.hpp"
#include "character_canvas.hpp"
#include "resources.hpp"
#include "shader_program.hpp"
#include "streetlight_renderer.hpp"
#include "weapon_overlay.hpp"
#include "inventory/crafted_item.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <cstddef>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
struct Vertex {
    glm::vec3 position;
    glm::vec2 uv;
    float face;
    glm::vec4 joints{}, weights{};
};

void upload(GLuint& vao, GLuint& vbo, const std::vector<Vertex>& vertices) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
    const auto attribute = [](GLuint slot, GLint count, std::size_t offset) {
        glEnableVertexAttribArray(slot);
        glVertexAttribPointer(slot, count, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offset));
    };
    attribute(0, 3, offsetof(Vertex, position));
    attribute(1, 2, offsetof(Vertex, uv));
    attribute(2, 1, offsetof(Vertex, face));
    attribute(3, 4, offsetof(Vertex, joints));
    attribute(4, 4, offsetof(Vertex, weights));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// Select one canvas layer per triangle in the bind pose. Paint follows the
// skin through turns, arm swings and foot placement without switching layers.
std::vector<Vertex> projectAppearance(const std::vector<viewer::PlayerSkinVertex>& mesh) {
    const auto& surfaces = CharacterCanvas::surfaces();
    std::vector<Vertex> vertices;
    vertices.reserve(mesh.size());
    for (std::size_t i = 0; i < mesh.size(); i += 3) {
        const auto a = mesh[i].position, b = mesh[i+1].position, c = mesh[i+2].position;
        const auto normal = glm::cross(b-a, c-a);
        const auto surface = std::max_element(surfaces.begin(), surfaces.end(), [&](const auto& u, const auto& v) {
            return glm::dot(normal, u.normal) < glm::dot(normal, v.normal);
        });
        const auto face = surface - surfaces.begin();
        const bool head = (a.y + b.y + c.y) / 3.f > 1.55f;
        for (auto k = i; k < i + 3; ++k) {
            const auto& v = mesh[k];
            auto p = v.position;
            if (face == 0) {
                // CharacterCanvas stamps a 42 cm square at 1.45 m. Reserve it
                // for the smaller head and fit the torso below the stamp.
                constexpr float half = CharacterCanvas::faceSize * .5f;
                if (head) {
                    p.x *= half / .080f;
                    p.y = CharacterCanvas::faceCenter + (p.y - 1.665f) * (half / .105f);
                } else if (p.y > 1.05f) {
                    // Preserve paint height around the waist and legs. Leave
                    // one texel between the shoulders and the face stamp.
                    const float limit = CharacterCanvas::faceCenter - half - standingPlayerSize.y / CharacterCanvas::resolution;
                    p.y = glm::mix(1.05f, limit, std::min(1.f, (p.y - 1.05f) / .50f));
                }
            }
            const auto coordinate = [&](glm::vec3 edge) {
                return glm::dot(p - surface->origin, edge) / glm::dot(edge, edge);
            };
            vertices.push_back({v.position, {coordinate(surface->across), coordinate(surface->down)},
                                static_cast<float>(face), v.joints, v.weights});
        }
    }
    return vertices;
}

// The fallback box has no gait phase or leg joints. Approximate the
// weight transfer on the playback clock, keeping its base planted.
glm::vec3 fallbackSway(const PlayerState& p, double seconds) {
    const auto& movement = p.movement;
    if (p.vehicle != noVehicle || !movement.grounded || movement.vault || p.health <= 0 ||
        p.melee.striking || p.melee.returning || p.melee.guard > 0) return {};
    const auto injury = viewer::playerLegInjury(movement.injuryMovement);
    if (injury == glm::vec2(0)) return {};
    const auto limp = viewer::playerLimp(injury, float(glm::fract(seconds * 1.4)),
                                         glm::length(movement.horizontalVelocity), movement.posture);
    const float yaw = glm::radians(movement.bodyYawDegrees);
    const float offset = limp.shift + .8f * limp.lean;
    return {-std::sin(yaw) * offset, -limp.dip, std::cos(yaw) * offset};
}
} // namespace

PlayerRenderer::Uniforms::Uniforms(GLuint program)
    : lean(glGetUniformLocation(program, "uLean")), matrix(glGetUniformLocation(program, "uMatrix")),
      color(glGetUniformLocation(program, "uColor")), textured(glGetUniformLocation(program, "uTextured")),
      dayNightTint(glGetUniformLocation(program, "uDayNightTint")),
      projectionView(glGetUniformLocation(program, "uStreetProjectionView")),
      skinned(glGetUniformLocation(program, "uSkinned")), joints(glGetUniformLocation(program, "uJoints[0]")) {}

PlayerRenderer::PlayerRenderer(viewer::WeaponOverlay* sharedWeapon) : weapon_(sharedWeapon) {
    const std::array<glm::vec2, 4> corners{{{0,0},{1,0},{1,1},{0,1}}};
    std::vector<Vertex> vertices;
    for (int face = 0; face < CharacterCanvas::faceCount; ++face) for (const int corner : {0,2,1,0,3,2}) {
        const auto uv = corners[corner];
        const auto point = CharacterCanvas::surfacePoint(face, uv) / standingPlayerSize - glm::vec3(0, .5f, 0);
        vertices.push_back({point, uv, float(face)});
    }
    const auto path = resourceRoot() / "multiplayer/client";
    program_ = viewer::createShaderProgram(path / "players.vert", path / "players.frag");
    upload(vao_, vbo_, vertices);
    plainUniforms_ = Uniforms(program_);
}
PlayerRenderer::~PlayerRenderer() {
    for (const auto& [id, appearance] : appearances_) { (void)id; glDeleteTextures(1, &appearance.texture); }
    glDeleteBuffers(1, &rigVbo_); glDeleteVertexArrays(1, &rigVao_);
    glDeleteBuffers(1, &vbo_); glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}
bool PlayerRenderer::loadLocalRig(viewer::PlayerBodyRenderer* firstPerson) {
    try {
        const auto& directory = executableDirectory();
        const auto model = directory / "assets/player/human.gdr";
        if (!std::filesystem::exists(model)) return false;
        const auto clips = resourceRoot() / "assets/player/locomotion.json";
        if (!std::filesystem::exists(clips)) return false;
        const auto* keyPath = std::getenv("GD_PLAYER_RIG_KEY");
        if ((!keyPath || !*keyPath) && directory == resourceRoot()) return false;
        const auto key = keyPath && *keyPath ? std::filesystem::u8path(keyPath) :
            directory.parent_path() / "private-player/human.key";
        const auto skin = viewer::loadPlayerSkin(model, key);
        enableRig(skin, clips);
        if (firstPerson) firstPerson->enableRig(skin);
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Using the standard player body. " << e.what() << '\n';
        return false;
    }
}

void PlayerRenderer::enableRig(const std::vector<viewer::PlayerSkinVertex>& mesh, const std::filesystem::path& clips) {
    if (locomotion_ || mesh.empty() || mesh.size() % 3) throw std::invalid_argument("Invalid player rig setup");
    auto playback = std::make_unique<RemoteLocomotion>(clips);
    viewer::PlayerFistMesh parts(mesh);
    auto& combined = parts.torso;
    for (const auto& arm : parts.arms) combined.insert(combined.end(), arm.begin(), arm.end());
    rigCount_ = static_cast<GLsizei>(combined.size());
    for (int i = 0; i < 2; ++i) {
        hands_[i].open = static_cast<GLint>(combined.size());
        hands_[i].openCount = static_cast<GLsizei>(parts.open[i].size());
        combined.insert(combined.end(), parts.open[i].begin(), parts.open[i].end());
    }
    for (int i = 0; i < 2; ++i) {
        hands_[i].closed = static_cast<GLint>(combined.size());
        hands_[i].closedCount = static_cast<GLsizei>(parts.closed[i].size());
        combined.insert(combined.end(), parts.closed[i].begin(), parts.closed[i].end());
    }
    upload(rigVao_, rigVbo_, projectAppearance(combined));
    locomotion_ = std::move(playback);
}

void PlayerRenderer::updateLocomotion(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                                      const viewer::CollisionWorld& world, PlayerPoseSources sources) {
    if (locomotion_) locomotion_->update(players, self, seconds, world, sources);
}

void PlayerRenderer::resetLocomotion() {
    if (locomotion_) locomotion_->clear();
}

void PlayerRenderer::setAppearance(std::uint32_t player, const CharacterAppearance& appearance) {
    if (!player || appearance.rgb.size() != characterTextureBytes || (!appearances_.count(player) && appearances_.size() >= maxPlayers))
        throw std::runtime_error("Invalid player appearance texture");
    GLint active = 0, texture = 0, buffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active); glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture); glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    constexpr std::array<GLenum, 6> settings{GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_PIXELS,
        GL_UNPACK_SKIP_ROWS, GL_UNPACK_IMAGE_HEIGHT, GL_UNPACK_SKIP_IMAGES};
    std::array<GLint, 6> previous{};
    for (std::size_t i = 0; i < settings.size(); ++i) { glGetIntegerv(settings[i], &previous[i]); glPixelStorei(settings[i], i == 0 ? 1 : 0); }
    auto& stored = appearances_[player];
    if (!stored.texture) glGenTextures(1, &stored.texture);
    stored.base = glm::vec3(appearance.rgb[0], appearance.rgb[1], appearance.rgb[2]) / 255.f;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); glBindTexture(GL_TEXTURE_2D_ARRAY, stored.texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGB8, characterTextureResolution, characterTextureResolution,
                 characterTextureFaces, 0, GL_RGB, GL_UNSIGNED_BYTE, appearance.rgb.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    for (std::size_t i = 0; i < settings.size(); ++i) glPixelStorei(settings[i], previous[i]);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer); glBindTexture(GL_TEXTURE_2D_ARRAY, texture); glActiveTexture(active);
}
void PlayerRenderer::removeAppearance(std::uint32_t player) {
    const auto it = appearances_.find(player);
    if (it != appearances_.end()) { glDeleteTextures(1, &it->second.texture); appearances_.erase(it); }
}
void PlayerRenderer::receiveShots(const std::vector<SoundEvent>& shots, const std::vector<PlayerState>& players,
                                  double serverSeconds) {
    weapons_.receiveShots(shots, players, serverSeconds);
}
std::vector<viewer::MuzzleFlashLight> PlayerRenderer::muzzleLights(double seconds) const {
    return weapons_.muzzleLights(seconds);
}
std::vector<viewer::TorchFlame> PlayerRenderer::torchFlames(const std::vector<PlayerState>& players,
    std::uint32_t self,double seconds) {
    std::vector<viewer::TorchFlame> result;
    if (!weapon_) return result;
    weapons_.receiveShots({},players,seconds);
    for (const auto& player:players) {
        if (player.id==self || player.slot!=viewer::craftedSlot || !player.equippedCrafted) continue;
        const auto sample=weapons_.sample(player,seconds);
        if (!sample) continue;
        const auto item=viewer::restoreCraftedItem(*player.equippedCrafted);
        const auto flames=weapon_->torchFlames(sample->slot,&item,sample->motion,sample->eyeToWorld);
        result.insert(result.end(),flames.begin(),flames.end());
    }
    return result;
}
void PlayerRenderer::draw(const viewer::Camera& camera, const std::vector<PlayerState>& players,
                          std::uint32_t self, int width, int height, double serverSeconds,
                          const glm::vec3& tint, const viewer::StreetlightRenderer* lights) {
    if (width <= 0 || height <= 0) return;
    if (lights && !lit_) {
        const auto path = resourceRoot() / "multiplayer/client";
        lit_ = std::make_unique<viewer::StreetlightProgram>(*lights, path / "players.vert", path / "players.frag");
        litUniforms_ = Uniforms(lit_->id());
    }
    const auto& uniforms = lights ? litUniforms_ : plainUniforms_;
    weapons_.receiveShots({}, players, serverSeconds);
    GLint program = 0, vao = 0, front = 0, active = 0, texture = 0, sampler = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_FRONT_FACE, &front); glFrontFace(GL_CCW);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active); glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture); glGetIntegerv(GL_SAMPLER_BINDING, &sampler); glBindSampler(0, 0);
    auto vp = viewer::sceneProjection(camera, static_cast<float>(width) / height) * camera.view();
    glUseProgram(lights ? lit_->id() : program_);
    if (lights) {
        lit_->apply(*lights);
        glUniformMatrix4fv(uniforms.projectionView, 1, GL_FALSE, glm::value_ptr(vp));
        vp = glm::mat4(1); // Pass world matrices for both the appearance box and physical limbs.
    }
    glUniform3fv(uniforms.dayNightTint, 1, glm::value_ptr(tint));
    for (const auto& p : players) {
        if (p.id == self) continue;
        const auto identity = glm::mat4(1);
        glUniformMatrix4fv(uniforms.lean, 1, GL_FALSE, glm::value_ptr(identity));
        const auto custom = appearances_.find(p.id);
        const bool textured = custom != appearances_.end();
        glUniform1i(uniforms.textured, textured);
        if (textured) glBindTexture(GL_TEXTURE_2D_ARRAY, custom->second.texture);
        glUniform3f(uniforms.color, .15f + .12f * (p.id % 4), .65f, .95f);
        const auto* palette = locomotion_ ? locomotion_->palette(p.id) : nullptr;
        glUniform1i(uniforms.skinned, palette != nullptr);
        if (palette) {
            glBindVertexArray(rigVao_);
            glUniformMatrix4fv(uniforms.matrix, 1, GL_FALSE, glm::value_ptr(vp));
            glUniformMatrix4fv(uniforms.joints, palette->size(), GL_FALSE, glm::value_ptr(palette->front()));
            if (!p.melee.enabled || p.movement.vault) {
                glDrawArrays(GL_TRIANGLES, 0, rigCount_ + hands_[0].openCount + hands_[1].openCount);
            } else {
                glDrawArrays(GL_TRIANGLES, 0, rigCount_);
                for (int i = 0; i < 2; ++i) {
                    const auto& range = hands_[i];
                    const bool closed = p.movement.posture < 1.4f || ((p.melee.striking | p.melee.returning) & (1u << i));
                    glDrawArrays(GL_TRIANGLES, closed ? range.closed : range.open,
                                 closed ? range.closedCount : range.openCount);
                }
            }
            continue;
        }
        glBindVertexArray(vao_);
        const auto sway = fallbackSway(p, serverSeconds);
        if (p.melee.enabled && !textured && std::abs(p.movement.lean) < .001f) {
            const auto arms = viewer::displayArms(p.melee);
            const auto bodyView = glm::translate(vp, sway);
            for (const auto& part : arms.parts) {
                const auto m = bodyView * part;
                glUniformMatrix4fv(uniforms.matrix,1,GL_FALSE,glm::value_ptr(m));
                glDrawArrays(GL_TRIANGLES,0,36);
            }
            continue;
        }
        viewer::FPSController body;
        body.restoreMovement(p.movement);
        const bool sitting = p.vehicle != noVehicle && p.seat != viewer::vehicleTrunk && !p.vehicleClimb;
        const float heightMeters = sitting ? .9f : body.bodyHeight();
        const auto base = !sitting ? p.movement.feet :
            p.movement.feet + glm::vec3(0, body.eyeHeight() - .8f, 0);
        const auto model = glm::translate(glm::mat4(1), base + glm::vec3(0, heightMeters * .5f, 0)) *
            glm::rotate(glm::mat4(1), glm::radians(textured ? 90.f - p.yaw : -p.yaw), glm::vec3(0, 1, 0)) *
            glm::scale(glm::mat4(1), glm::vec3(standingPlayerSize.x, heightMeters, standingPlayerSize.z));
        const auto neutralEye = p.movement.feet + glm::vec3(0, body.eyeHeight(), 0);
        auto lean = body.lean() == 0 ? identity : glm::inverse(model) * viewer::playerLeanTransform(neutralEye,
            body.eyeHeight(), p.movement.bodyYawDegrees, body.lean()) * model;
        if (sway != glm::vec3(0)) lean[3] += glm::inverse(model) * glm::vec4(sway, 0);
        glUniformMatrix4fv(uniforms.lean, 1, GL_FALSE, glm::value_ptr(lean));
        const auto m = vp * model;
        glUniformMatrix4fv(uniforms.matrix, 1, GL_FALSE, glm::value_ptr(m));
        glUniform3f(uniforms.color, .15f + .12f * (p.id % 4), .65f, .95f);
        glDrawArrays(GL_TRIANGLES, 0, 36);
        glUniformMatrix4fv(uniforms.lean, 1, GL_FALSE, glm::value_ptr(identity));
        if (p.melee.enabled) {
            // Keep the authored box (including face/head and lower body) while
            // physical arms/fists retain their authoritative animation.
            glUniform1i(uniforms.textured, false);
            if (textured) glUniform3fv(uniforms.color, 1, glm::value_ptr(custom->second.base));
            const auto arms = viewer::displayArms(p.melee);
            const auto bodyView = glm::translate(vp, sway);
            for (std::size_t part = static_cast<std::size_t>(viewer::PlayerBodyPart::leftUpperArm); part < arms.parts.size(); ++part) {
                const auto arm = bodyView * arms.parts[part];
                glUniformMatrix4fv(uniforms.matrix, 1, GL_FALSE, glm::value_ptr(arm)); glDrawArrays(GL_TRIANGLES, 0, 36);
            }
        }
    }
    if (weapon_) for (const auto& player : players) {
        if (player.id == self) continue;
        if (const auto sample = weapons_.sample(player, serverSeconds)) {
            const auto crafted=sample->slot==viewer::craftedSlot && player.equippedCrafted ?
                std::optional<viewer::Item>(viewer::restoreCraftedItem(*player.equippedCrafted)) : std::nullopt;
            weapon_->drawWorld(sample->slot, camera, static_cast<float>(width) / height,
                sample->eyeToWorld, sample->flash, sample->motion,crafted ? &*crafted : nullptr);
        }
    }
    glFrontFace(static_cast<GLenum>(front));
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_ARRAY, texture); glBindSampler(0, sampler); glActiveTexture(active);
    glBindVertexArray(static_cast<GLuint>(vao)); glUseProgram(static_cast<GLuint>(program));
}
} // namespace multiplayer
