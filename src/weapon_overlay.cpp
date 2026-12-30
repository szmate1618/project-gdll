#include "scene_depth.hpp"
#include "day_night.hpp"
#include "weapon_overlay.hpp"
#include "model.hpp"
#include "sword_geometry.hpp"
#include "sword_melee.hpp"
#include "particle_draw_state.hpp"
#include "crafted_melee_geometry.hpp"
#include "fire_renderer.hpp"
#include "item_model_geometry.hpp"
#include "shader_program.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
struct OverlayVertex { glm::vec3 position, normal, color; float pump; };

MuzzleFlashLight bladeLight(const glm::mat4& pose) {
    const glm::vec4 center(0, (swordBladeBase + swordBladeTip) * .5f, 0, 1);
    return {glm::vec3(pose * center), {.08f, 1.f, 4.f}, 4.f};
}

void appendModel(const Model& model, bool shotgun, std::vector<OverlayVertex>& vertices) {
    for (const auto& draw : model.draws) {
        const auto& primitive = model.primitives.at(draw.primitive);
        const auto color = primitive.material < 0 ? glm::vec3(.25f) :
            glm::vec3(model.materials.at(static_cast<std::size_t>(primitive.material)).baseColor);
        const auto normals = glm::transpose(glm::inverse(glm::mat3(draw.transform)));
        const float pump = shotgun && draw.name == "TacticalPump_Pump" ? 1.0f : 0.0f;
        for (const auto index : primitive.indices) {
            const auto& vertex = primitive.vertices.at(index);
            vertices.push_back({glm::vec3(draw.transform * glm::vec4(vertex.position, 1)),
                                glm::normalize(normals * vertex.normal), color * glm::vec3(vertex.color), pump});
        }
    }
}

class WeaponDrawState {
public:
    explicit WeaponDrawState(bool overlay) {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
        glGetIntegerv(GL_FRONT_FACE, &front_); glGetIntegerv(GL_CULL_FACE_MODE, &cullMode_);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunction_); glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite_);
        glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth_); glGetDoublev(GL_DEPTH_RANGE, depthRange_);
        depth_ = glIsEnabled(GL_DEPTH_TEST); blend_ = glIsEnabled(GL_BLEND);
        cull_ = glIsEnabled(GL_CULL_FACE); scissor_ = glIsEnabled(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST); glDepthFunc(sceneReversedDepth ? GL_GREATER : GL_LESS); glDepthMask(GL_TRUE); glDepthRange(0, 1);
        glDisable(GL_BLEND); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
        if (overlay) {
            glDisable(GL_SCISSOR_TEST);
            glClearDepth(sceneReversedDepth ? 0 : 1); glClear(GL_DEPTH_BUFFER_BIT);
        }
    }
    ~WeaponDrawState() {
        glBindVertexArray(static_cast<GLuint>(vao_)); glUseProgram(static_cast<GLuint>(program_));
        if (depth_) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (blend_) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (cull_) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        if (scissor_) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        glCullFace(static_cast<GLenum>(cullMode_)); glFrontFace(static_cast<GLenum>(front_));
        glDepthFunc(static_cast<GLenum>(depthFunction_)); glDepthMask(depthWrite_);
        glClearDepth(clearDepth_); glDepthRange(depthRange_[0], depthRange_[1]);
    }
private:
    GLint program_ = 0, vao_ = 0, front_ = 0, cullMode_ = 0, depthFunction_ = 0;
    GLboolean depth_ = GL_FALSE, blend_ = GL_FALSE, cull_ = GL_FALSE, scissor_ = GL_FALSE, depthWrite_ = GL_TRUE;
    GLdouble clearDepth_ = 1, depthRange_[2]{};
};
} // namespace

WeaponOverlay::WeaponOverlay(const std::filesystem::path& shaders, const std::filesystem::path& models,
                             WeaponViewBody body, const PlayerOutfit& outfit, const Item& axe)
    : outfit_(outfit), chop_(chopGeometry(axe)), shaderDirectory_(shaders) {
    // Load and flatten once, preserving part transforms and flat source normals.
    // One shared buffer and one draw per equipped weapon; no per-frame loading.
    std::vector<OverlayVertex> vertices;
    for (std::size_t slot = 0; slot < weaponIds.size(); ++slot) {
        ranges_[slot].first = static_cast<GLint>(vertices.size());
        const auto model = loadModel(models / (std::string(weaponIds[slot]) + ".glb"));
        poses_[slot] = slot == stakeSlot ? glm::translate(glm::mat4(1), {.22f, -.22f, -.8f}) : slot >= 4 ? glm::rotate(glm::translate(glm::mat4(1), {.17f, -.17f, -.5f}),
                                             glm::radians(-15.0f), glm::vec3(0, 0, 1)) :
                                  weaponViewPose(model, slot == 0, body);
        appendModel(model, slot == 2, vertices);
        ranges_[slot].count = static_cast<GLsizei>(vertices.size()) - ranges_[slot].first;
    }
    for (std::uint8_t color=0;color<sprayColors.size();++color) {
        const auto slot=firstSpraySlot+color;
        ranges_[slot].first=static_cast<GLint>(vertices.size());
        poses_[slot]=glm::rotate(glm::translate(glm::mat4(1),{.145f,-.155f,-.365f}),.12f,glm::vec3(0,0,1));
        appendModel(buildItemModel(sprayCanModel(color)),false,vertices);
        ranges_[slot].count=static_cast<GLsizei>(vertices.size())-ranges_[slot].first;
    }
    poses_[swordSlot] = swordRestPose();
    const auto sword = makeSwordModel();
    // The emissive blade precedes the normally shaded handle in the shared mesh.
    blade_ = {static_cast<GLint>(vertices.size()), static_cast<GLsizei>(sword.primitives.front().indices.size())};
    appendModel(sword, false, vertices);
    ranges_[swordSlot].first = blade_.first + blade_.count;
    ranges_[swordSlot].count = static_cast<GLsizei>(vertices.size()) - ranges_[swordSlot].first;
    ranges_[axeSlot].first = static_cast<GLint>(vertices.size());
    poses_[axeSlot] = swordRestPose();
    appendModel(makeAxeModel(chop_), false, vertices);
    ranges_[axeSlot].count = static_cast<GLsizei>(vertices.size()) - ranges_[axeSlot].first;
    poses_[craftedSlot] = swordRestPose();
    program_ = createShaderProgram(shaders / "weapon.vert", shaders / "weapon.frag");
    transform_ = glGetUniformLocation(program_, "uTransform");
    pose_ = glGetUniformLocation(program_, "uPose");
    pumpTravel_ = glGetUniformLocation(program_, "uPumpTravel");
    lightDirection_ = glGetUniformLocation(program_, "uLightDirection");
    lightTint_ = glGetUniformLocation(program_, "uLightTint");
    flashPosition_ = glGetUniformLocation(program_, "uMuzzleFlashPosition");
    flashColor_ = glGetUniformLocation(program_, "uMuzzleFlashColor");
    flashRange_ = glGetUniformLocation(program_, "uMuzzleFlashRange");
    bladeProgram_ = createShaderProgram(shaders / "laser_blade.vert", shaders / "laser_blade.frag");
    bladeProjection_ = glGetUniformLocation(bladeProgram_, "uProjection");
    bladePose_ = glGetUniformLocation(bladeProgram_, "uPose");
    bladeDimensions_ = glGetUniformLocation(bladeProgram_, "uBlade");
    bladeHalo_ = glGetUniformLocation(bladeProgram_, "uHalo");
    GLint previousVao = 0, previousBuffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousBuffer);
    glGenVertexArrays(1, &vao_); glGenBuffers(1, &buffer_);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(OverlayVertex)), vertices.data(), GL_STATIC_DRAW);
    for (GLuint attribute = 0; attribute < 4; ++attribute) glEnableVertexAttribArray(attribute);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, normal)));
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, color)));
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, pump)));
    glGenVertexArrays(1, &handVao_); glGenBuffers(1, &handBuffer_);
    glBindVertexArray(handVao_); glBindBuffer(GL_ARRAY_BUFFER, handBuffer_);
    for (GLuint attribute = 0; attribute < 3; ++attribute) glEnableVertexAttribArray(attribute);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(HandVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(HandVertex), reinterpret_cast<void*>(offsetof(HandVertex, normal)));
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(HandVertex), reinterpret_cast<void*>(offsetof(HandVertex, color)));
    glBindVertexArray(static_cast<GLuint>(previousVao));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
}

WeaponOverlay::~WeaponOverlay() {
    glDeleteProgram(bladeProgram_);
    glDeleteBuffers(1, &handBuffer_); glDeleteVertexArrays(1, &handVao_);
    for (const auto& [key,mesh]:craftedMeshes_) {
        (void)key;
        glDeleteBuffers(1,&mesh.buffer); glDeleteVertexArrays(1,&mesh.vao);
    }
    glDeleteBuffers(1, &buffer_); glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}

glm::mat4 WeaponOverlay::modelToEye(std::size_t slot, const WeaponMotionPose& motion) const {
    return animatedWeaponPose(firearmMount(slot, poses_.at(slot), motion.firearm), motion);
}

glm::vec3 WeaponOverlay::muzzlePosition(std::size_t slot, glm::vec3 modelMuzzle, const WeaponMotionPose& motion) const {
    return glm::vec3(modelToEye(slot, motion) * glm::vec4(modelMuzzle, 1));
}

MuzzleFlashLight WeaponOverlay::swordLight(const WeaponMotionPose& motion, const glm::mat4& eyeToWorld) const {
    return bladeLight(eyeToWorld * animatedWeaponPose(poses_[swordSlot], motion));
}

void WeaponOverlay::setLighting(const DayNightLighting& lighting, const Camera& camera) {
    // All grip, handling and equipment normals are transformed into eye space.
    // Keep a little diffuse fill for visibility at night. Flash is added separately.
    sunInEye_ = glm::mat3(camera.view()) * lighting.sun.direction;
    const auto fill = glm::vec3(.30f,.35f,.45f);
    displayTint_ = glm::max(fill, dayNightDisplayTint(lighting));
}

void WeaponOverlay::drawHands(const ViewHands& hands, const glm::mat4& projection,
                              const MuzzleFlashLight& flash, glm::vec3 tint) {
    buildHandMesh(handVertices_, hands, tint, outfit_);
    if (handVertices_.empty()) return;
    GLint buffer;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, handBuffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(handVertices_.size()*sizeof(HandVertex)), handVertices_.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(buffer));
    drawMesh(handVao_, {0, static_cast<GLsizei>(handVertices_.size())}, projection, glm::mat4(1), flash);
}

void WeaponOverlay::drawHandling(const Camera& camera, float aspect, const HandContacts& contacts,
                                 bool rightOccupied, glm::vec3 tint) {
    auto hands = handlingHands(contacts, camera.view());
    if (rightOccupied) hands.right.reset();
    const WeaponDrawState restore(false);
    drawHands(hands, sceneProjection(camera, aspect), {}, tint);
}

void WeaponOverlay::draw(std::size_t slot, int width, int height, const MuzzleFlashLight& flash,
                         const WeaponMotionPose& motion, const Item* crafted, double seconds,
                         glm::vec3 worldUpInEye, WeaponHold hold) {
    if (width <= 0 || height <= 0 || slot >= ranges_.size()) return;
    if (slot == craftedSlot ? !prepareCrafted(crafted) : !ranges_[slot].count) return;
    const WeaponDrawState restore(true);
    const auto projection = sceneLocalProjection(glm::perspective(glm::radians(60.f),float(width)/height,.01f,5.f));
    const auto pose = modelToEye(slot,motion);
    const auto light = slot == swordSlot ? bladeLight(pose) : flash;
    drawGeometry(slot,projection,pose,light,motion.pumpTravel);
    if (hold != WeaponHold::ModelOnly) {
        auto hands = weaponHands(slot,pose,motion.pumpTravel,crafted,&chop_);
        if (hold == WeaponHold::Lowered) hands.left.reset();
        drawHands(hands,projection,light,glm::vec3(1));
    }
    if (crafted && itemHasTorchParts(*crafted)) {
        const auto frame = slot == craftedSlot ? pose*craftedItemToGrip(*crafted) : pose;
        const auto flames = itemTorchFlames(*crafted,frame,worldUpInEye);
        if (!torchFire_) torchFire_ = std::make_unique<FireRenderer>(shaderDirectory_);
        torchFire_->drawTorches(projection,{1,0,0},worldUpInEye,flames,seconds);
    }
}
std::vector<TorchFlame> WeaponOverlay::torchFlames(std::size_t slot,const Item* item,const WeaponMotionPose& motion,
    const glm::mat4& eyeToWorld) const {
    if (!item || slot>=poses_.size()) return {};
    auto frame=eyeToWorld*animatedWeaponPose(poses_[slot],motion);
    if (slot==craftedSlot) {
        if (item->grips().empty()) return {};
        frame*=craftedItemToGrip(*item);
    }
    return itemTorchFlames(*item,frame);
}

void WeaponOverlay::drawWorld(std::size_t slot, const Camera& camera, float aspect, const glm::mat4& eyeToWorld,
                              const MuzzleFlashLight& worldFlash, const WeaponMotionPose& motion,const Item* crafted) {
    if (slot >= ranges_.size() || !std::isfinite(aspect) || aspect <= 0) return;
    if (slot == craftedSlot ? !prepareCrafted(crafted) : !ranges_[slot].count) return;
    const WeaponDrawState restore(false);
    const auto view = camera.view();
    const auto pose = view * eyeToWorld * modelToEye(slot,motion);
    const auto light = slot == swordSlot ? bladeLight(pose) : worldFlash.transformed(view);
    drawGeometry(slot, sceneProjection(camera, aspect), pose, light, motion.pumpTravel);
}
bool WeaponOverlay::prepareCrafted(const Item* item) {
    activeCrafted_=nullptr;
    if (!item || item->grips().empty() || item->inventory().model.parts.empty()) return false;
    auto key=itemModelGeometryKey(item->inventory().model);
    const auto& grip=item->grips().front();
    key.append(reinterpret_cast<const char*>(&grip.position.x),sizeof(float)*3);
    for (const float component:{grip.rotation.x,grip.rotation.y,grip.rotation.z,grip.rotation.w})
        key.append(reinterpret_cast<const char*>(&component),sizeof(component));
    if (const auto found=craftedMeshes_.find(key); found!=craftedMeshes_.end()) {
        activeCrafted_=&found->second;
        return activeCrafted_->count>0;
    }
    auto model=buildItemModel(item->inventory().model);
    const auto toGrip=craftedItemToGrip(*item);
    for (auto& draw:model.draws) draw.transform=toGrip*draw.transform;
    std::vector<OverlayVertex> vertices;
    appendModel(model,false,vertices);
    GLint previousVao=0,previousBuffer=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao); glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&previousBuffer);
    CraftedMesh mesh;
    glGenVertexArrays(1,&mesh.vao); glGenBuffers(1,&mesh.buffer);
    glBindVertexArray(mesh.vao); glBindBuffer(GL_ARRAY_BUFFER,mesh.buffer);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(vertices.size()*sizeof(OverlayVertex)),vertices.data(),GL_STATIC_DRAW);
    for (GLuint attribute=0;attribute<4;++attribute) glEnableVertexAttribArray(attribute);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(OverlayVertex),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(OverlayVertex),reinterpret_cast<void*>(offsetof(OverlayVertex,normal)));
    glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(OverlayVertex),reinterpret_cast<void*>(offsetof(OverlayVertex,color)));
    glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,sizeof(OverlayVertex),reinterpret_cast<void*>(offsetof(OverlayVertex,pump)));
    glBindVertexArray(static_cast<GLuint>(previousVao)); glBindBuffer(GL_ARRAY_BUFFER,static_cast<GLuint>(previousBuffer));
    mesh.count=static_cast<GLsizei>(vertices.size());
    activeCrafted_=&craftedMeshes_.emplace(std::move(key),mesh).first->second;
    return activeCrafted_->count>0;
}
void WeaponOverlay::drawGeometry(std::size_t slot, const glm::mat4& projection, const glm::mat4& modelToEye,
                                 const MuzzleFlashLight& flash, float pumpTravel) {
    if (slot == craftedSlot)
        drawMesh(activeCrafted_->vao, {0, activeCrafted_->count}, projection, modelToEye, flash);
    else
        drawMesh(vao_, ranges_[slot], projection, modelToEye, flash, pumpTravel);
    if (slot == swordSlot) drawBlade(projection, modelToEye);
}

void WeaponOverlay::drawBlade(const glm::mat4& projection, const glm::mat4& modelToEye) {
    glUseProgram(bladeProgram_);
    glBindVertexArray(vao_);
    glUniformMatrix4fv(bladeProjection_, 1, GL_FALSE, glm::value_ptr(projection));
    glUniformMatrix4fv(bladePose_, 1, GL_FALSE, glm::value_ptr(modelToEye));
    glUniform3f(bladeDimensions_, swordBladeBase, swordBladeTip, laserBladeRadius);
    glUniform1i(bladeHalo_, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, blade_.first, blade_.count);

    // The light around the solid core respects scene depth without occluding objects.
    const ParticleDrawState restore;
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glUniform1i(bladeHalo_, GL_TRUE);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void WeaponOverlay::drawMesh(GLuint vao, Range range, const glm::mat4& projection, const glm::mat4& modelToEye,
                             const MuzzleFlashLight& flash, float pumpTravel) {
    glUseProgram(program_); glBindVertexArray(vao);
    const auto transform = projection * modelToEye;
    glUniformMatrix4fv(transform_, 1, GL_FALSE, glm::value_ptr(transform));
    glUniformMatrix4fv(pose_, 1, GL_FALSE, glm::value_ptr(modelToEye));
    glUniform1f(pumpTravel_, pumpTravel);
    glUniform3fv(lightDirection_, 1, glm::value_ptr(sunInEye_));
    glUniform3fv(lightTint_, 1, glm::value_ptr(displayTint_));
    glUniform3fv(flashPosition_, 1, glm::value_ptr(flash.position));
    glUniform3fv(flashColor_, 1, glm::value_ptr(flash.color));
    glUniform1f(flashRange_, flash.range);
    glDrawArrays(GL_TRIANGLES, range.first, range.count);
}
} // namespace viewer
