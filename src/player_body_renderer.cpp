#include "scene_depth.hpp"
#include "player_body_renderer.hpp"
#include "player_fall_pose.hpp"
#include "player_body_ik.hpp"
#include "fps_controller.hpp"
#include "player_body.hpp"
#include "player_fists.hpp"
#include "player_seated.hpp"
#include "vehicle_player.hpp"
#include "player_injury_animation.hpp"
#include "box_layer.hpp"
#include "shader_program.hpp"
#include "streetlight_renderer.hpp"
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <vector>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
struct OverlayVertex {
    glm::vec3 position, normal, color;
    glm::vec4 joints{}, weights{};
};

void appendModel(const Model& model, std::vector<OverlayVertex>& vertices) {
    for (const auto& draw : model.draws) {
        const auto& primitive = model.primitives.at(draw.primitive);
        const auto color = primitive.material < 0 ? glm::vec3(.25f) :
            glm::vec3(model.materials.at(static_cast<std::size_t>(primitive.material)).baseColor);
        const auto normals = glm::transpose(glm::inverse(glm::mat3(draw.transform)));
        for (const auto index : primitive.indices) {
            const auto& vertex = primitive.vertices.at(index);
            vertices.push_back({glm::vec3(draw.transform * glm::vec4(vertex.position, 1)),
                                glm::normalize(normals * vertex.normal), color * glm::vec3(vertex.color)});
        }
    }
}
void upload(GLuint& vao, GLuint& buffer, const std::vector<OverlayVertex>& vertices) {
    GLint previousVao = 0, previousBuffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousBuffer);
    glGenVertexArrays(1, &vao); glGenBuffers(1, &buffer);
    glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(OverlayVertex)), vertices.data(), GL_STATIC_DRAW);
    for (GLuint attribute = 0; attribute < 5; ++attribute) glEnableVertexAttribArray(attribute);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, normal)));
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, color)));
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, joints)));
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(OverlayVertex), reinterpret_cast<void*>(offsetof(OverlayVertex, weights)));
    glBindVertexArray(static_cast<GLuint>(previousVao));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
}
// The camera stays upright while the remote torso pitches over the hands.
// Bring the shoulder ends behind the camera and solve back from the same
// fixed wrists. Carry the original bone roll through the change of axis.
void fitViewArms(PlayerPalette& skin, glm::vec3 eye, glm::vec3 facing) {
    using glm::vec3;
    constexpr vec3 up{0,1,0};
    const auto right = glm::cross(facing,up);
    const auto adjust = [](glm::mat4& bone, vec3 a, vec3 b, vec3 start, vec3 end) {
        const auto axis = glm::normalize(b-a);
        const auto rotation = glm::mat3_cast(glm::quat(axis,glm::normalize(end-start)));
        const float stretch = glm::length(end-start)/glm::length(b-a);
        const auto transform = rotation * (glm::mat3(1) + (stretch-1)*glm::outerProduct(axis,axis));
        glm::mat4 correction(transform);
        correction[3] = {start - transform*a,1};
        bone = correction * bone;
    };
    for (int i = 0; i < 2; ++i) {
        const playerRig::Side side(i);
        auto& upper = skin[side.arm];
        auto& lower = skin[side.forearm];
        const auto shoulder = vec3(upper * glm::vec4(side.shoulder,1));
        const auto elbow = vec3(lower * glm::vec4(side.elbow,1));
        const auto wrist = vec3(skin[side.hand] * glm::vec4(side.wrist,1));
        const auto outside = -side.s*right;
        const auto anchor = eye + .22f*outside - .16f*facing - .24f*up;
        const auto delta = wrist-anchor;
        const float length = glm::length(delta);
        if (length < .01f) continue;
        const auto axis = delta/length;
        const auto pole = outside - up - .45f*facing;
        const auto across = pole - axis * glm::dot(axis,pole);
        const float bend = std::sqrt(std::max(.004f,.30f*.30f - .25f*length*length));
        const auto joint = anchor + .48f*delta + bend * (glm::length(across) > .001f ? glm::normalize(across) : outside);
        adjust(upper,shoulder,elbow,anchor,joint);
        adjust(lower,elbow,wrist,joint,wrist);
        // Keep the cuff and sleeve seam on the same side of the near plane.
        skin[side.collar] = upper;
    }
}
} // namespace

PlayerBodyRenderer::Uniforms::Uniforms(GLuint program)
    : transform(glGetUniformLocation(program, "uTransform")), opacity(glGetUniformLocation(program, "uOpacity")),
      projectionView(glGetUniformLocation(program, "uStreetProjectionView")),
      skinned(glGetUniformLocation(program, "uSkinned")), joints(glGetUniformLocation(program, "uJoints[0]")),
      tint(glGetUniformLocation(program, "uTint")) {}

PlayerBodyRenderer::PlayerBodyRenderer(const std::filesystem::path& shaders) : shaders_(shaders) {
    std::vector<OverlayVertex> vertices;
    auto cube = BoxLayer::unitCube();
    cube.draws.emplace_back();
    for (auto& material : cube.materials) material.baseColor = {.58f, .39f, .28f, 1};
    appendModel(cube, vertices);
    vertexCount_ = static_cast<GLsizei>(vertices.size());
    program_ = createShaderProgram(shaders / "player_body.vert", shaders / "player_body.frag");
    plainUniforms_ = Uniforms(program_);
    upload(vao_, buffer_, vertices);
}

struct PlayerBodyRenderer::Traversal {
    explicit Traversal(const std::filesystem::path& clips) : gaits(clips), motion(gaits) {}
    PlayerGaits gaits;
    PlayerLocomotion motion;
    PlayerPalette skin{};
    bool visible = false, grip = false;
    GLsizei torso = 0, legs = 0, shoulders = 0, arms = 0, hands = 0;
};

void PlayerBodyRenderer::enableRig(const std::vector<PlayerSkinVertex>& skin, const std::filesystem::path& clips,
                                   const PlayerOutfit& outfit) {
    const PlayerFistMesh parts(skin, outfit);
    if (parts.arms[0].empty() || parts.arms[1].empty()) return;
    std::vector<OverlayVertex> vertices;
    const auto append = [&](const PlayerFistMesh::Mesh& mesh, int half = 0) {
        for (std::size_t k = 0; k < mesh.size(); k += 3) {
            const auto* v = mesh.data() + k;
            // Split at the waist so the chase camera can include the head.
            if (half && (std::min({v[0].position.y,v[1].position.y,v[2].position.y}) > .89f) != (half>0)) continue;
            const auto n = glm::cross(v[1].position - v[0].position, v[2].position - v[0].position);
            if (glm::length(n) < 1e-9f) continue;
            for (int j = 0; j < 3; ++j) {
                const auto color = v[j].garment.a > 0 ? glm::vec3(v[j].garment) : glm::vec3(.80f,.56f,.40f);
                vertices.push_back({v[j].position, glm::normalize(n), color, v[j].joints, v[j].weights});
            }
        }
    };
    for (int i = 0; i < 2; ++i) {
        const auto first = vertices.size();
        append(parts.arms[i]);
        append(parts.closed[i]);
        armCounts_[i] = static_cast<GLsizei>(vertices.size() - first);
    }
    if (!clips.empty()) {
        traversal_ = std::make_unique<Traversal>(clips);
        auto& ranges = *traversal_;
        ranges.torso = static_cast<GLsizei>(vertices.size());
        append(parts.torso,1);
        ranges.legs = static_cast<GLsizei>(vertices.size());
        append(parts.torso,-1);
        ranges.shoulders = static_cast<GLsizei>(vertices.size());
        for (const auto& arm : parts.arms) append(arm);
        ranges.arms = static_cast<GLsizei>(vertices.size());
        for (const auto& hand : parts.open) append(hand);
        ranges.hands = static_cast<GLsizei>(vertices.size()) - ranges.arms;
        for (int i = 0; i < 2; ++i) append(parts.grip(i));
    }
    glDeleteBuffers(1,&rigBuffer_); glDeleteVertexArrays(1,&rigVao_);
    upload(rigVao_, rigBuffer_, vertices);
}

bool PlayerBodyRenderer::updatePhysical(const PlayerPalette& skin) {
    if (!traversal_) return false;
    traversal_->skin = skin;
    traversal_->grip = false;
    traversal_->visible = true;
    return true;
}

bool PlayerBodyRenderer::updateTraversal(const FPSState& player, PlayerGround ground, float dt,
                                         glm::vec3 eye, bool visible, KickPose kick) {
    if (!traversal_) return false;
    auto& t = *traversal_;
    if (!visible || (!kick.active() && !player.vault && !player.traversal.sideways && !player.traversal.landingBrace)) {
        t.visible = false;
        return false;
    }
    if (!t.visible) t.motion.reset(player,ground);
    else t.motion.update(dt,player,ground);
    auto pose = t.motion.pose();
    if (!player.vault) playerRig::applyKick(pose, kick, ground);
    PlayerUpperBody body;
    if (player.vault && !player.vault->foldsFlat()) {
        // Lift the hands into the lower view on approach. Relinquish them
        // completely to the shared world contacts before taking any weight.
        const auto& path = *player.vault;
        const auto facing = glm::normalize((path.landing-path.start) * glm::vec3(1,0,1));
        const auto right = glm::cross(facing,glm::vec3(0,1,0));
        const float reach = glm::smoothstep(0.f,.07f,path.progress) *
            (1 - glm::smoothstep(.10f,.23f,path.progress));
        for (int i = 0; i < 2; ++i) {
            if (pose.supports[i].weight == 0) continue;
            const auto across = (i ? 1.f : -1.f)*right;
            auto& target = body.targets[i];
            target.weight = reach;
            const float distance = std::min(.51f,glm::dot(path.ledge-player.feet,facing)-.05f);
            target.palm = player.feet + .205f*across + distance*facing + glm::vec3(0,1.52f,0);
            target.elbow = player.feet + .31f*across + .16f*facing + glm::vec3(0,1.19f,0);
        }
    }
    const auto yaw = glm::radians(player.bodyYawDegrees);
    const glm::vec3 facing{std::cos(yaw),0,std::sin(yaw)};
    if (kick.active() && kick.height < 0) {
        // Looking straight down exposes the cut edge of the first-person
        // waist. Frame it below the camera, keeping both boots in world space.
        const auto offset = .68f * glm::smoothstep(.15f, 1.f, -kick.height) * facing;
        pose.pelvis -= offset;
        for (auto& leg : pose.legs) {
            leg.hip -= offset;
            leg.knee -= .35f * offset;
        }
    }
    t.skin = playerSkinMatrices(pose,body);
    fitViewArms(t.skin,eye,facing);
    t.grip = player.vault && player.vault->fence() && pose.vaultSupport > .65f;
    t.visible = true;
    return true;
}

PlayerBodyRenderer::~PlayerBodyRenderer() {
    glDeleteBuffers(1, &rigBuffer_); glDeleteVertexArrays(1, &rigVao_);
    glDeleteBuffers(1, &buffer_); glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}
void PlayerBodyRenderer::captureBody(const PlayerBody& body, float seconds) { capturePose(body.pose(), seconds); }
void PlayerBodyRenderer::capturePose(const PlayerBodyPose& body, float seconds) {
    if (!body.enabled) { bodyHistoryCount_ = 0; bodyTime_ = 0; return; }
    if (seconds <= 0) return;
    bodyTime_ += seconds;
    BodySample sample;
    sample.time = bodyTime_;
    sample.hip = glm::vec3(body.parts[static_cast<std::size_t>(PlayerBodyPart::hip)][3]);
    sample.pose = rigVao_ ? body : displayArms(body);
    // Do not draw a streak across teleport/reset discontinuities.
    if (bodyHistoryCount_ && glm::distance(sample.hip, bodyHistory_[0].hip) > 1.f)
        bodyHistoryCount_ = 0;
    const auto last = std::min(bodyHistoryCount_, bodyHistory_.size() - 1);
    for (auto i = last; i > 0; --i) bodyHistory_[i] = bodyHistory_[i - 1];
    bodyHistory_[0] = sample;
    bodyHistoryCount_ = std::min(bodyHistoryCount_ + 1, bodyHistory_.size());
}
void PlayerBodyRenderer::drawBodyTrail(const PlayerBodyPose& body, const glm::mat4& projectionView,
                                     float secondsBehindNewest, const Uniforms& uniforms, glm::vec3 viewDirection) {
    if (bodyHistoryCount_ < 2) return;
    const bool left = (body.striking | body.returning) & 1;
    const bool right = (body.striking | body.returning) & 2;
    if (!left && !right) return;
    GLint srcRgb = 0, dstRgb = 0, srcAlpha = 0, dstAlpha = 0, equationRgb = 0, equationAlpha = 0;
    glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb); glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha); glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    // The opaque arm and scene already own depth. Ghosts only read it.
    glDepthMask(GL_FALSE);
    const double displayedTime = bodyHistory_[0].time - std::max(0.f, secondsBehindNewest);
    for (int tap = 4; tap > 0; --tap) {
        const double time = displayedTime - tap * .008;
        for (std::size_t i = 1; i < bodyHistoryCount_; ++i) {
            const auto& newer = bodyHistory_[i - 1];
            const auto& older = bodyHistory_[i];
            if (time < older.time || time > newer.time) continue;
            const float t = static_cast<float>((time - older.time) / (newer.time - older.time));
            if (rigVao_) {
                const auto sample = interpolatePlayerBodyPose(older.pose, newer.pose, t);
                const auto skin = firstPersonPunchMatrices(sample, viewDirection);
                glUniformMatrix4fv(uniforms.joints, skin.size(), GL_FALSE, glm::value_ptr(skin[0]));
                for (int side = 0; side < 2; ++side) {
                    if (!(side ? right : left)) continue;
                    const auto fist = std::size_t(side ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist);
                    const float travel = glm::distance(glm::vec3(sample.parts[fist][3]), glm::vec3(body.parts[fist][3]));
                    const float opacity = .035f * (5 - tap) * std::clamp(travel / .04f, 0.f, 1.f);
                    if (opacity < .005f) continue;
                    glUniform1f(uniforms.opacity, opacity);
                    glDrawArrays(GL_TRIANGLES, side ? armCounts_[0] : 0, armCounts_[side]);
                }
                break;
            }
            for (std::size_t part = 0; part < 6; ++part) {
                if (!(part < 3 ? left : right)) continue;
                // Interpolate only nearby recorded poses; no velocity extrapolation
                // through an impact, and no camera-turn smear of an idle guard.
                const auto index = static_cast<std::size_t>(PlayerBodyPart::leftUpperArm) + part;
                const auto pose = older.pose.parts[index] * (1.f - t) + newer.pose.parts[index] * t;
                const auto& displayed = body.parts[index];
                const float travel = glm::distance(glm::vec3(pose[3]), glm::vec3(displayed[3]));
                const float opacity = .035f * (5 - tap) * std::clamp(travel / .04f, 0.f, 1.f);
                if (opacity < .005f) continue;
                const auto transform = projectionView * pose;
                glUniform1f(uniforms.opacity, opacity);
                glUniformMatrix4fv(uniforms.transform, 1, GL_FALSE, glm::value_ptr(transform));
                glDrawArrays(GL_TRIANGLES, 0, vertexCount_);
            }
            break;
        }
    }
    glUniform1f(uniforms.opacity, 1.f);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glBlendFuncSeparate(srcRgb, dstRgb, srcAlpha, dstAlpha);
    glBlendEquationSeparate(equationRgb, equationAlpha);
}
void PlayerBodyRenderer::drawBody(const PlayerBody& body, const glm::mat4& projectionView, int width, int height) {
    drawPose(body.pose(), projectionView, width, height);
}
void PlayerBodyRenderer::drawPose(const PlayerBodyPose& body, const glm::mat4& projectionView, int width, int height,
                                  float secondsBehindNewest, const StreetlightRenderer* lights,
                                  glm::vec3 viewDirection, glm::vec3 tint) {
    draw(body,projectionView,width,height,secondsBehindNewest,lights,viewDirection,tint,nullptr,View::walking);
}

void PlayerBodyRenderer::drawDriver(const VehiclePlayer& player, const VehicleLayer& cars, const PlayerSeatFit* seat,
                                    const Camera& camera, int width, int height, const StreetlightRenderer* lights,
                                    glm::vec3 tint) {
    if (!traversal_ || !player.occupied() || width<=0 || height<=0) return;
    const auto& access = player.access();
    const bool across = access.climb && access.climb->route == VehicleRoute::across;
    if (access.climb && access.climb->route == VehicleRoute::bailout) {
        const auto pose = vehicleJumpPose(cars,{*player.car(),player.seat()},*access.climb);
        const auto skin = physicalPalette(pose.parts);
        draw({},camera.projection(float(width)/height)*camera.view(),width,height,0,lights,camera.direction(),tint,
             &skin,View::walking);
        return;
    }
    if (access.climb && access.climb->emergency()) {
        draw({},camera.projection(float(width)/height)*camera.view(),width,height,0,lights,camera.direction(),tint,
             nullptr,View::escape);
        return;
    }
    if ((player.climbing() && !across) || (!across && !access.strike && (!seat || player.seat()!=0))) return;
    const auto car = *player.car();
    const auto eye = vehicleCabinEye(cars.config(car),player.seat(),across ? access.climb->progress : 0);
    const auto pose = cars.pose(car);
    // Orbiting the external camera should not twist the driver's neck.
    const auto look = player.thirdPerson() ? pose.chassis.rotation*glm::vec3(0,0,-1) : camera.direction();
    const auto skin = vehiclePlayerSkinMatrices(pose,eye,seat ? *seat : PlayerSeatFit{1.f},
        player.seat()==0 && !across,look,player.lean(),access.strike ? &*access.strike : nullptr);
    draw({},camera.projection(float(width)/height)*camera.view(),width,height,0,lights,camera.direction(),tint,
         &skin,access.strike ? View::strike : player.thirdPerson() ? View::chase : View::seated);
}

void PlayerBodyRenderer::prepareStreetlights(const StreetlightRenderer& lights) {
    if (lit_) return;
    lit_ = std::make_unique<StreetlightProgram>(lights, shaders_ / "player_body.vert", shaders_ / "player_body.frag");
    litUniforms_ = Uniforms(lit_->id());
}

void PlayerBodyRenderer::draw(const PlayerBodyPose& body, const glm::mat4& projectionView, int width, int height,
                              float secondsBehindNewest, const StreetlightRenderer* lights, glm::vec3 viewDirection,
                              glm::vec3 tint, const PlayerPalette* driver, View view) {
    const bool traversing = traversal_ && traversal_->visible;
    if (!body.enabled && !traversing && !driver) { bodyHistoryCount_ = 0; bodyTime_ = 0; return; }
    if (width <= 0 || height <= 0) return;
    if (lights && !lit_) prepareStreetlights(*lights);
    const auto& uniforms = lights ? litUniforms_ : plainUniforms_;
    GLint previousProgram = 0, previousVao = 0, previousFront = 0, previousCullMode = 0, previousDepthFunction = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_FRONT_FACE, &previousFront);
    glGetIntegerv(GL_CULL_FACE_MODE, &previousCullMode);
    glGetIntegerv(GL_DEPTH_FUNC, &previousDepthFunction);
    const auto depth = glIsEnabled(GL_DEPTH_TEST), blend = glIsEnabled(GL_BLEND), cull = glIsEnabled(GL_CULL_FACE);
    const auto scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean depthWrite = GL_TRUE;
    GLdouble clearDepth = 1, depthRange[2]{};
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
    glGetDoublev(GL_DEPTH_RANGE, depthRange);
    glEnable(GL_DEPTH_TEST); glDepthFunc(sceneReversedDepth ? GL_GREATER : GL_LESS); glDepthMask(GL_TRUE); glDepthRange(0, 1);
    glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
    glUseProgram(lights ? lit_->id() : program_);
    glBindVertexArray(rigVao_ ? rigVao_ : vao_);
    auto vp = sceneLocalProjection(projectionView);
    if (lights) {
        lit_->apply(*lights);
        glUniformMatrix4fv(uniforms.projectionView, 1, GL_FALSE, glm::value_ptr(vp));
        vp = glm::mat4(1); // The lit shader needs world transforms for the body and trails.
    }
    glUniform1f(uniforms.opacity, 1.f);
    glUniform3fv(uniforms.tint, 1, glm::value_ptr(tint));
    glUniform1i(uniforms.skinned, rigVao_ != 0);
    if (rigVao_) {
        glDisable(GL_CULL_FACE);
        const auto skin = driver ? *driver : traversing ? traversal_->skin : firstPersonPunchMatrices(body, viewDirection);
        glUniformMatrix4fv(uniforms.joints, skin.size(), GL_FALSE, glm::value_ptr(skin[0]));
        glUniformMatrix4fv(uniforms.transform, 1, GL_FALSE, glm::value_ptr(vp));
        if (view == View::strike) {
            glDrawArrays(GL_TRIANGLES, 0, armCounts_[0] + armCounts_[1]);
        } else if (traversing || driver) {
            const auto& t = *traversal_;
            // Pulling up through a horizontal window folds the knees into
            // the camera. Use the same arms and sill contacts without legs.
            const auto first = view == View::chase ? t.torso : view == View::escape ? t.shoulders : t.legs;
            glDrawArrays(GL_TRIANGLES, first, t.arms - first);
            glDrawArrays(GL_TRIANGLES, t.arms + (driver || t.grip ? t.hands : 0), t.hands);
        } else {
            glDrawArrays(GL_TRIANGLES, 0, armCounts_[0] + armCounts_[1]);
            drawBodyTrail(body, vp, secondsBehindNewest, uniforms, viewDirection);
        }
    } else {
        const auto displayed = displayArms(body);
        for (const auto& part : displayed.parts) {
            const auto transform = vp * part;
            glUniformMatrix4fv(uniforms.transform, 1, GL_FALSE, glm::value_ptr(transform));
            glDrawArrays(GL_TRIANGLES, 0, vertexCount_);
        }
        drawBodyTrail(displayed, vp, secondsBehindNewest, uniforms, viewDirection);
    }
    glBindVertexArray(static_cast<GLuint>(previousVao)); glUseProgram(static_cast<GLuint>(previousProgram));
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glCullFace(static_cast<GLenum>(previousCullMode)); glFrontFace(static_cast<GLenum>(previousFront));
    glDepthFunc(static_cast<GLenum>(previousDepthFunction)); glDepthMask(depthWrite);
    glClearDepth(clearDepth); glDepthRange(depthRange[0], depthRange[1]);
}
} // namespace viewer
