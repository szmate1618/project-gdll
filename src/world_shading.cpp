#include "world_shading.hpp"
#include "building_geometry.hpp"

#include "frame_stage_profile.hpp"
#include "ground_detail.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr int pageUnit = 10; // Ground field uses 9.

glm::vec2 along(glm::vec2 n) { return {n.y, -n.x}; }

} // namespace

WorldShadingCache::Program::Program(const std::filesystem::path& directory, const char* defines)
    : id(createShaderProgram(directory/"basic.vert", directory/"basic.frag",
          std::string("#define PACKED_BUILDINGS 1\n#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n"
                      "#define TOWN_DAYLIGHT 1\n") + defines)) {
    try {
        uniforms = BasicShaderUniforms(id);
        pages = glGetUniformLocation(id, "uMaterialPages");
        plane = glGetUniformLocation(id, "uWallPlane");
        chart = glGetUniformLocation(id, "uWallChart");
        ground = glGetUniformLocation(id, "uGroundPage");
    } catch (...) {
        glDeleteProgram(id);
        throw;
    }
}

WorldShadingCache::Program::~Program() { glDeleteProgram(id); }

WorldShadingCache::WorldShadingCache(const Model& model, const std::filesystem::path& directory)
    : buildings(directory, "#define TOWN_BUILDINGS\n#define WORLD_WALLS"),
      terrain(directory, "#define OPAQUE_TERRAIN\n#define WORLD_GROUND"),
      town(directory, "#define WORLD_GROUND"),
      bake_(directory, "#define WORLD_BAKE\n#define WORLD_WALLS\n#define WORLD_GROUND") {
    indexWalls(model);
    glGenTextures(1, &texture_);
    glGenFramebuffers(1, &framebuffer_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, resolution, resolution, wallCount + groundCount,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

WorldShadingCache::~WorldShadingCache() {
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &texture_);
}

void WorldShadingCache::discardPages() {
    // Leave the immutable face index and programs intact. New pages are
    // cleared on fill, so invalidating their metadata is sufficient.
    walls_ = {};
    visibleWalls.clear();
    frame_ = 0;
    groundLayers_ = 0;
    lookingDown_ = false;
}

bool WorldShadingCache::frameWall(Camera& camera) const {
    // Aim the loading camera at a real, sufficiently large wall. The cache
    // skips surfaces closer than 1.5 m and small projected rectangles.
    for (const auto& face : faces_) {
        const auto size = face.high - face.low;
        if (size.x < 4 || size.y < 2) continue;
        const auto center = (face.low + face.high) * .5f;
        const auto eye = along(face.normal) * center.x + face.normal * (face.offset + 3.f);
        camera.setPosition({eye.x, center.y, eye.y});
        camera = camera.aimed({-face.normal.x, 0, -face.normal.y});
        return true;
    }
    return false;
}

void WorldShadingCache::indexWalls(const Model& model) {
    // Build separate planar rectangles once. Concave buildings can have
    // parallel faces with the same normal but very different offsets.
    firstFace_.reserve(model.draws.size() + 1);
    for (const auto& draw : model.draws) {
        firstFace_.push_back(faces_.size());
        const auto& mesh = model.primitives.at(draw.primitive);
        if (mesh.material < 0 || model.materials.at(mesh.material).wallFinish == WallFinish::None) continue;
        const auto normals = glm::transpose(glm::inverse(glm::mat3(draw.transform)));
        const BuildingMeshView geometry(mesh);
        for (std::size_t i = 0; i < geometry.vertexCount(); ++i) {
            const auto normal = normals * geometry.wallNormal(i);
            const glm::vec2 horizontal(normal.x, normal.z);
            if (glm::dot(horizontal, horizontal) < 1.e-8f || std::abs(normal.y) > .001f) continue;
            const auto n = glm::normalize(horizontal);
            const auto p = draw.transform * glm::vec4(geometry.position(i), 1);
            const glm::vec2 xz(p.x, p.z);
            const float offset = glm::dot(n, xz);
            const glm::vec2 uv(glm::dot(along(n), xz), p.y);
            auto it = std::find_if(faces_.begin() + firstFace_.back(), faces_.end(), [&](const Face& f) {
                return glm::dot(n, f.normal) > .999999f && std::abs(glm::dot(xz, f.normal) - f.offset) < .01f;
            });
            if (it == faces_.end()) faces_.push_back({n, offset, uv, uv});
            else {
                it->low = glm::min(it->low, uv);
                it->high = glm::max(it->high, uv);
            }
        }
    }
    firstFace_.push_back(faces_.size());
}

int WorldShadingCache::selectWalls(Renderer& r, glm::vec3 eye, const glm::mat4& projectionView) {
    if (visibleWalls.empty()) return -1;

    // Sample the projected wall rectangles at 25 screen locations. Retain
    // the closest plane at each location, including two-sided back faces.
    // These are estimates for shading priority only, never visibility tests.
    struct Sample {
        glm::vec3 direction;
        float depth = 16.f;
        std::size_t draw = 0, face = 0;
        glm::vec2 uv{};
    };
    std::array<Sample, 25> samples{};
    const auto axes = glm::transpose(projectionView);
    const auto horizontal = glm::vec3(axes[0]), vertical = glm::vec3(axes[1]);
    const auto right = horizontal / glm::dot(horizontal, horizontal);
    const auto up = vertical / glm::dot(vertical, vertical);
    for (int i = 0; i < 25; ++i)
        samples[i].direction = glm::vec3(axes[3]) + .4f * float(i%5-2) * right + .4f * float(i/5-2) * up;

    const glm::vec2 xz(eye.x, eye.z);
    for (const auto draw : visibleWalls) {
        const auto& bounds = r.sceneVisibility_.drawBounds(draw);
        const auto delta = glm::clamp(eye, bounds.minimum, bounds.maximum) - eye;
        if (glm::dot(delta, delta) > 16.f*16.f) continue;
        ++r.sceneStats_.world.candidates;
        const auto& mesh = r.model_.meshes[r.sceneDraws_[draw].primitive];
        const bool twoSided = r.material(r.model_, mesh.material).doubleSided;
        for (auto i = firstFace_[draw]; i < firstFace_[draw + 1]; ++i) {
            const auto& face = faces_[i];
            const float distance = face.offset - glm::dot(xz, face.normal);
            if ((!twoSided && distance >= 0) || std::abs(distance) > 16.f) continue;
            const float u = glm::dot(xz, along(face.normal));
            for (auto& sample : samples) {
                const auto ray = sample.direction;
                const glm::vec2 step(ray.x, ray.z);
                const auto denominator = glm::dot(step, face.normal);
                if (std::abs(denominator) < .001f) continue;
                const auto depth = distance / denominator;
                if (depth < .1f || depth >= sample.depth) continue;
                const glm::vec2 uv(u + depth * glm::dot(step, along(face.normal)), eye.y + depth * ray.y);
                if (glm::any(glm::lessThan(uv, face.low)) || glm::any(glm::greaterThan(uv, face.high))) continue;
                sample = {ray, depth, draw, i, uv};
            }
        }
    }
    std::array<Candidate, wallCount> best{};
    for (auto& hit : samples) {
        if (hit.depth == 16.f) continue;
        const auto& face = faces_[hit.face];
        const float d = std::abs(glm::dot(xz, face.normal) - face.offset);
        if (d < 1.5f) continue; // preserve the full material at arm's length
        glm::vec2 center(0);
        int count = 0;
        for (auto& sample : samples) {
            if (sample.depth == 16.f || sample.face != hit.face) continue;
            center += sample.uv;
            ++count;
            sample.depth = 16.f;
        }
        if (count < 2) continue;
        center /= float(count);
        const auto extent = glm::min(face.high - face.low, glm::vec2(8, 6) * glm::clamp(d / 3.f, 1.f, 2.f));
        if (extent.x < .25f || extent.y < .25f) continue;
        const auto origin = glm::clamp(center - .5f * extent, face.low, face.high - extent);
        Page page{hit.draw, hit.face, {origin, 1.f / extent}, frame_};
        int resident = -1;
        for (int j = 0; j < wallCount; ++j) {
            const auto& old = walls_[j];
            if (!old.used || old.face != hit.face) continue;
            const auto uv = (center - glm::vec2(old.chart)) * glm::vec2(old.chart.z, old.chart.w);
            if (glm::all(glm::lessThan(glm::abs(uv - .5f), glm::vec2(.4f))) ||
                glm::all(glm::lessThan(glm::abs(origin - glm::vec2(old.chart)), .2f * extent))) {
                resident = j;
                page = old;
                break;
            }
        }
        const auto& mesh = r.model_.meshes[r.sceneDraws_[hit.draw].primitive];
        const auto finish = r.material(r.model_, mesh.material).wallFinish;
        const float cost = finish == WallFinish::Plaster ? 1.f : .65f;
        const float score = count * cost * (resident >= 0 ? 1.25f : 1.f);
        if (score < 3.f) continue;
        // One chart per draw. Keep the four most valuable draws.
        auto slot = std::find_if(best.begin(), best.end(), [&](const Candidate& c) {
            return c.score && c.page.draw == hit.draw;
        });
        if (slot == best.end())
            slot = std::min_element(best.begin(), best.end(),
                [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
        if (score > slot->score) *slot = {page, score, resident};
    }
    const Candidate* missing = nullptr;
    for (const auto& entry : best) {
        if (entry.resident >= 0) walls_[entry.resident].used = frame_;
        else if (entry.score && (!missing || entry.score > missing->score)) missing = &entry;
    }
    if (!missing) return -1;
    auto slot = std::min_element(walls_.begin(), walls_.end(),
        [](const Page& a, const Page& b) { return a.used < b.used; });
    *slot = missing->page;
    return int(slot - walls_.begin());
}

int WorldShadingCache::selectGround(glm::vec3 eye, float directionY) {
    // At level pitch most samples miss a small top-down page. Hysteresis
    // keeps looking slightly up and down from switching programs every frame.
    lookingDown_ = directionY < (lookingDown_ ? -.25f : -.4f);
    if (!lookingDown_) return -1;
    if (!groundLayers_ || glm::any(glm::greaterThan(glm::abs(eye - center_), glm::vec3(3.f)))) {
        center_ = glm::round(eye);
        groundLayers_ = 0;
    }
    return groundLayers_ < groundCount ? wallCount + groundLayers_ : -1;
}

void WorldShadingCache::prepare(Renderer& r, const Camera& camera, const glm::mat4& projectionView, bool allowGround) {
    auto& stats = r.sceneStats_.world;
    int layer;
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::worldSelection);
        ++frame_;
        layer = selectWalls(r, camera.position(), projectionView);
        int ground = allowGround ? selectGround(camera.position(), camera.direction().y) : -1;
        if (ground >= wallCount && !r.groundDetail_->textures[ground - wallCount + 1]) ground = -1;
        if (layer < 0) layer = ground; // at most one page per frame
        for (const auto& page : walls_) stats.wallPages += page.used == frame_;
    }
    if (layer >= 0) {
        fill(r, layer, camera.position());
        stats.filledWall = layer < wallCount;
        stats.filledGround = !stats.filledWall;
        if (stats.filledGround) ++groundLayers_;
    }
    stats.ground = allowGround && lookingDown_ && groundLayers_ > 0;
    if (stats.wallPages || stats.ground) {
        glActiveTexture(GL_TEXTURE0 + pageUnit);
        glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
        glActiveTexture(GL_TEXTURE0);
    }
}

void WorldShadingCache::setWall(const Program& program, int layer) const {
    const auto& page = walls_[layer];
    const auto& face = faces_[page.face];
    glUniform4f(program.plane, face.normal.x, face.normal.y, face.offset, float(layer));
    glUniform4fv(program.chart, 1, glm::value_ptr(page.chart));
}

void WorldShadingCache::bindWall(std::size_t draw) const {
    for (int layer = 0; layer < wallCount; ++layer) {
        if (walls_[layer].used == frame_ && walls_[layer].draw == draw) {
            setWall(buildings, layer);
            return;
        }
    }
    glUniform4f(buildings.plane, 0, 0, 0, -1);
}

void WorldShadingCache::bind(const Program& program) const {
    glUniform1i(program.pages, pageUnit);
    if (program.ground >= 0) glUniform4f(program.ground, center_.x, center_.y, center_.z, float(groundLayers_));
}

void WorldShadingCache::fill(Renderer& r, int layer, glm::vec3 eye) {
    // Called with the live scene target bound, before the terrain pass.
    // The bake program never samples the page array, even on a refill.
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer_);
    glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture_, 0, layer);
    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot attach a world shading page");
    glViewport(0, 0, resolution, resolution);
    glDisable(GL_DEPTH_TEST);
    const GLfloat empty[4]{};
    glClearBufferfv(GL_COLOR, 0, empty);
    r.bindBasicProgram(bake_.id, bake_.uniforms);
    r.applyBasicSamplersAndVisibility();
    glUniform3fv(r.eyeLocation_, 1, glm::value_ptr(eye));
    if (layer < wallCount) {
        setWall(bake_, layer);
        const auto& mesh = r.bindSceneMesh(r.sceneDraws_[walls_[layer].draw]);
        glDisable(GL_CULL_FACE);
        mesh.drawBound();
    } else {
        glUniform4f(bake_.ground, center_.x, center_.y, center_.z, 1);
        r.groundDetail_->bindField(r);
        const VisibilityBounds box{center_ - .5f * groundSide, center_ + .5f * groundSide};
        r.sceneVisibility_.query(box, groundSources_);
        for (const auto id : groundSources_) {
            const auto& draw = r.sceneDraws_[id];
            if (int(draw.surface) != layer - wallCount + 1) continue;
            const auto& surface = r.material(r.model_, r.model_.meshes[draw.primitive].material);
            if (surface.alphaMode != "OPAQUE" || surface.unlit) continue;
            r.bindSceneMesh(draw);
            glDisable(GL_CULL_FACE);
            r.drawSurfaceRegion(id, box, r.modelLocation_);
        }
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r.framebuffer_);
    glViewport(0, 0, r.width_, r.height_);
    glEnable(GL_DEPTH_TEST);
    glFrontFace(GL_CCW);
    glBindVertexArray(0);
    r.selectBasicShader();
}

} // namespace viewer
