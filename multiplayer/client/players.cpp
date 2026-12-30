#include "scene_depth.hpp"
#include "players.hpp"
#include "character_canvas.hpp"
#include "character_faces.hpp"
#include "character_skin.hpp"
#include "player_body_renderer.hpp"
#include "player_injury_animation.hpp"
#include "player_dimensions.hpp"
#include "resources.hpp"
#include "shader_program.hpp"
#include "streetlight_renderer.hpp"
#include "weapon_overlay.hpp"
#include "inventory/crafted_item.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <array>
#include <iostream>
#include <cstddef>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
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
    : fabric(program), lean(glGetUniformLocation(program, "uLean")), matrix(glGetUniformLocation(program, "uMatrix")),
      color(glGetUniformLocation(program, "uColor")), textured(glGetUniformLocation(program, "uTextured")),
      dayNightTint(glGetUniformLocation(program, "uDayNightTint")),
      projectionView(glGetUniformLocation(program, "uStreetProjectionView")),
      skinned(glGetUniformLocation(program, "uSkinned")), joints(glGetUniformLocation(program, "uJoints[0]")) {}

PlayerRenderer::PlayerRenderer(viewer::WeaponOverlay* sharedWeapon) : weapon_(sharedWeapon) {
    auto vertices = characterBox();
    for (auto& vertex : vertices)
        vertex.position = vertex.position / standingPlayerSize - glm::vec3(0, .5f, 0);
    const auto path = resourceRoot() / "multiplayer/client";
    program_ = viewer::createShaderProgram(path / "players.vert", path / "players.frag");
    uploadCharacterMesh(vao_, vbo_, vertices);
    plainUniforms_ = Uniforms(program_);
}
PlayerRenderer::~PlayerRenderer() {
    clearAppearances();
    glDeleteTextures(1,&legacyBody_.texture);
    glDeleteBuffers(1, &vbo_); glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}
bool PlayerRenderer::loadLocalRig(viewer::PlayerBodyRenderer* firstPerson, const viewer::PlayerOutfit& localOutfit,
                                  bool campaign) {
    try {
        const auto clips = resourceRoot() / "assets/player/locomotion.json";
        const auto skin = localPlayerSkin();
        if (firstPerson) firstPerson->enableRig(skin, clips, localOutfit);
        if (!locomotion_) enableRig(skin, clips, campaign);
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Using the standard player body. " << e.what() << '\n';
        return false;
    }
}

PlayerRenderer::Rig::Rig(const std::vector<viewer::PlayerSkinVertex>& skin,const viewer::CharacterOutfit* clothes) {
    if (clothes) outfit=*clothes;
    const CharacterMesh mesh(skin,clothes ? viewer::fitOutfit(*clothes) : viewer::playerOutfit());
    count=mesh.bodyCount;
    hands=mesh.hands;
    GLint oldVao=0,oldBuffer=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&oldBuffer);
    uploadCharacterMesh(vao,vbo,mesh.vertices);
    glBindVertexArray(oldVao);
    glBindBuffer(GL_ARRAY_BUFFER,oldBuffer);
}
PlayerRenderer::Rig::~Rig() {
    glDeleteBuffers(1,&vbo);
    glDeleteVertexArrays(1,&vao);
}
void PlayerRenderer::enableRig(const std::vector<viewer::PlayerSkinVertex>& mesh, const std::filesystem::path& clips,
                               bool campaign) {
    if (locomotion_ || mesh.empty() || mesh.size() % 3) throw std::invalid_argument("Invalid player rig setup");
    auto playback = std::make_unique<RemoteLocomotion>(clips);
    skin_=mesh;
    defaultRig_=std::make_shared<Rig>(skin_,nullptr);
    if (campaign) uploadAppearance(legacyBody_,defaultCharacterAppearance(),true);
    locomotion_ = std::move(playback);
}

void PlayerRenderer::updateLocomotion(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                                      const viewer::CollisionWorld& world, PlayerPoseSources sources) {
    if (weapon_) {
        sources.firearmContacts = [this,time = sources.weaponSeconds](const PlayerState& player) {
            const auto sample = weapons_.sample(player,time);
            if (!sample) return viewer::HandContacts{};
            const auto model = sample->eyeToWorld * weapon_->modelToEye(player.slot,sample->motion);
            return viewer::firearmContacts(player.slot,model,sample->motion.pumpTravel);
        };
    }
    if (locomotion_) locomotion_->update(players, self, seconds, world, sources);
}

void PlayerRenderer::resetLocomotion() {
    if (locomotion_) locomotion_->clear();
}

void PlayerRenderer::setAppearance(std::uint32_t player, const CharacterAppearance& appearance) {
    if (!player || appearance.rgb.size() != characterTextureBytes ||
        (!appearances_.count(player) && appearances_.size() >= maxPlayers+maxNearbyBodies))
        throw std::runtime_error("Invalid player appearance texture");
    uploadAppearance(appearances_[player],appearance,player>=firstBodyAppearance);
}
void PlayerRenderer::uploadAppearance(AppearanceTexture& stored,const CharacterAppearance& appearance,bool fallen) {
    // A replacement operator may reuse the outfit, never the old one's paint.
    std::shared_ptr<Rig> rig;
    if (appearance.outfit && !skin_.empty()) {
        for (const auto& entry:appearances_) {
            const auto& candidate=entry.second.rig;
            if (candidate && candidate->outfit==*appearance.outfit) { rig=candidate; break; }
        }
        if (!rig) rig=std::make_shared<Rig>(skin_,&*appearance.outfit);
    }
    stored.rig=std::move(rig);
    std::vector<std::uint8_t> bodyPaint;
    if (fallen) {
        static const auto icon=[] {
            try { return loadCharacterFaceImage(resourceRoot()/"data/assets/game-icons/hud/dead-head.png"); }
            catch (const std::exception& e) {
                std::cerr << "Keeping the original face on fallen operators. " << e.what() << '\n';
                return viewer::ImageData{};
            }
        }();
        if (icon.width>0) {
            bodyPaint=appearance.rgb;
            CharacterCanvas::replaceFace(bodyPaint,icon,appearance.base,appearance.ink);
        }
    }
    GLint active = 0, texture = 0, buffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active); glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture); glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    constexpr std::array<GLenum, 6> settings{GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_PIXELS,
        GL_UNPACK_SKIP_ROWS, GL_UNPACK_IMAGE_HEIGHT, GL_UNPACK_SKIP_IMAGES};
    std::array<GLint, 6> previous{};
    for (std::size_t i = 0; i < settings.size(); ++i) { glGetIntegerv(settings[i], &previous[i]); glPixelStorei(settings[i], i == 0 ? 1 : 0); }
    if (!stored.texture) glGenTextures(1, &stored.texture);
    stored.base = glm::vec3(appearance.rgb[0], appearance.rgb[1], appearance.rgb[2]) / 255.f;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); glBindTexture(GL_TEXTURE_2D_ARRAY, stored.texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGB8, characterTextureResolution, characterTextureResolution,
                 characterTextureFaces, 0, GL_RGB, GL_UNSIGNED_BYTE, bodyPaint.empty() ? appearance.rgb.data() : bodyPaint.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    for (std::size_t i = 0; i < settings.size(); ++i) glPixelStorei(settings[i], previous[i]);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer); glBindTexture(GL_TEXTURE_2D_ARRAY, texture); glActiveTexture(active);
}
void PlayerRenderer::removeAppearance(std::uint32_t player) {
    const auto it = appearances_.find(player);
    if (it != appearances_.end()) { glDeleteTextures(1, &it->second.texture); appearances_.erase(it); }
}
void PlayerRenderer::clearAppearances() {
    for (const auto& entry:appearances_) glDeleteTextures(1,&entry.second.texture);
    appearances_.clear();
}
void PlayerRenderer::receiveShots(const std::vector<SoundEvent>& shots, const std::vector<PlayerState>& players,
                                  double serverSeconds) {
    weapons_.receiveShots(shots, players, serverSeconds);
}
PlayerRenderer::WeaponEffects PlayerRenderer::weaponEffects(const std::vector<PlayerState>& players,
    std::uint32_t self, double seconds) {
    weapons_.receiveShots({},players,seconds);
    WeaponEffects result{weapons_.muzzleLights(seconds), {}};
    if (!weapon_) return result;
    for (const auto& player:players) {
        if (player.id == self || player.movement.vault) continue;
        if (player.slot != viewer::swordSlot && (player.slot != viewer::craftedSlot || !player.equippedCrafted)) continue;
        const auto sample=weapons_.sample(player,seconds);
        if (!sample) continue;
        if (sample->slot == viewer::swordSlot) {
            result.lights.push_back(weapon_->swordLight(sample->motion, sample->eyeToWorld));
            continue;
        }
        const auto item=viewer::restoreCraftedItem(*player.equippedCrafted);
        const auto flames=weapon_->torchFlames(sample->slot,&item,sample->motion,sample->eyeToWorld);
        result.flames.insert(result.flames.end(),flames.begin(),flames.end());
    }
    return result;
}
void PlayerRenderer::prepareStreetlights(const viewer::StreetlightRenderer& lights) {
    if (lit_) return;
    const auto path = resourceRoot() / "multiplayer/client";
    lit_ = std::make_unique<viewer::StreetlightProgram>(lights, path / "players.vert", path / "players.frag");
    litUniforms_ = Uniforms(lit_->id());
}
void PlayerRenderer::draw(const viewer::Camera& camera, const std::vector<PlayerState>& players,
                          std::uint32_t self, int width, int height, double serverSeconds,
                          const glm::vec3& tint, const viewer::StreetlightRenderer* lights,
                          const std::vector<OperatorBody>& fallen) {
    if (width <= 0 || height <= 0) return;
    if (lights && !lit_) prepareStreetlights(*lights);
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
    const auto bindRig=[&](const AppearanceTexture* appearance) -> const Rig& {
        const auto& rig=appearance && appearance->rig ? *appearance->rig : *defaultRig_;
        glBindVertexArray(rig.vao);
        uniforms.fabric.apply(rig.outfit);
        return rig;
    };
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
            const auto& rig=bindRig(textured ? &custom->second : nullptr);
            glUniformMatrix4fv(uniforms.matrix, 1, GL_FALSE, glm::value_ptr(vp));
            glUniformMatrix4fv(uniforms.joints, palette->size(), GL_FALSE, glm::value_ptr(palette->front()));
            if (p.vehicleStrike) {
                glDrawArrays(GL_TRIANGLES, 0, rig.count);
                for (const auto& hand : rig.hands) glDrawArrays(GL_TRIANGLES,hand.closed,hand.closedCount);
            } else if ((p.vehicle != noVehicle && p.seat == 0 && !p.vehicleClimb) ||
                       (weapon_ && gripsFirearm(p))) {
                glDrawArrays(GL_TRIANGLES, 0, rig.count);
                glDrawArrays(GL_TRIANGLES, rig.hands[0].grip, rig.hands[0].openCount + rig.hands[1].openCount);
            } else if (!p.melee.enabled || p.movement.vault) {
                glDrawArrays(GL_TRIANGLES, 0, rig.count + rig.hands[0].openCount + rig.hands[1].openCount);
            } else {
                glDrawArrays(GL_TRIANGLES, 0, rig.count);
                for (int i = 0; i < 2; ++i) {
                    const auto& range = rig.hands[i];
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
    if (defaultRig_ && !fallen.empty()) {
        const glm::mat4 identity(1);
        glUniform1i(uniforms.textured,true);
        glUniform1i(uniforms.skinned,true);
        glUniformMatrix4fv(uniforms.lean,1,GL_FALSE,glm::value_ptr(identity));
        glUniformMatrix4fv(uniforms.matrix,1,GL_FALSE,glm::value_ptr(vp));
        for (const auto& body:fallen) {
            const auto found=appearances_.find(body.appearanceId);
            if (body.appearanceId && found==appearances_.end()) continue; // Bulk transfer in flight.
            const auto& look=body.appearanceId ? found->second : legacyBody_;
            const auto& rig=bindRig(&look);
            glBindTexture(GL_TEXTURE_2D_ARRAY,look.texture);
            viewer::PlayerPalette palette;
            palette.fill(body.parts[0]);
            palette[viewer::playerRig::chest]=palette[viewer::playerRig::spine]=body.parts[1];
            palette[viewer::playerRig::neck]=palette[viewer::playerRig::head]=body.parts[2];
            for (int i=0;i<2;++i) {
                const viewer::playerRig::Side side(i);
                palette[side.collar]=body.parts[1];
                palette[side.arm]=body.parts[3+2*i];
                palette[side.hand]=palette[side.forearm]=body.parts[4+2*i];
                palette[side.thigh]=body.parts[7+2*i];
                palette[side.foot]=palette[side.shin]=body.parts[8+2*i];
            }
            glUniformMatrix4fv(uniforms.joints,palette.size(),GL_FALSE,glm::value_ptr(palette.front()));
            glDrawArrays(GL_TRIANGLES,0,rig.count+rig.hands[0].openCount+rig.hands[1].openCount);
        }
    }
    if (weapon_) for (const auto& player : players) {
        if (player.id == self || player.movement.vault) continue;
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
