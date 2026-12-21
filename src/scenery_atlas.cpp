#include "scenery_atlas.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

SceneryAtlas::SceneryAtlas(const Renderer& r) { groupGeometry(r); }

void SceneryAtlas::invalidate() {
    if (!light_) return;
    light_.reset();
    for (auto& page : pages_) page = {};
    for (auto& group : groups_) group.tile = {};
}

// Keep one slot size per page. Reclaim a whole page only if every resident
// is outside this frame's working set. Otherwise the new owner draws live.
bool SceneryAtlas::reserve(int id, glm::ivec2 size) {
    auto& tile = groups_[id].tile;
    if (tile.page >= 0) {
        auto& current = pages_[tile.page];
        if (current.width == size.x && current.height == size.y) return true;
    }
    int chosen = -1;
    auto oldest = frame_;
    for (int i = 0; i < int(pages_.size()); ++i) {
        const auto& page = pages_[i];
        if (page.width == size.x && page.height == size.y &&
            std::find(page.owners.begin(), page.owners.end(), -1) != page.owners.end()) {
            chosen = i;
            break;
        }
        if (!oldest) continue;
        std::uint64_t last = 0;
        for (const int owner : page.owners) {
            if (owner >= 0) last = std::max(last, groups_[owner].tile.lastSeen);
            if (last >= oldest) break;
        }
        if (last < oldest) {
            oldest = last;
            chosen = i;
        }
    }
    if (chosen < 0) return false;
    auto& page = pages_[chosen];
    if (page.width != size.x || page.height != size.y ||
        std::find(page.owners.begin(), page.owners.end(), -1) == page.owners.end()) {
        for (const int owner : page.owners)
            if (owner >= 0) groups_[owner].tile.page = -1;
        page.width = size.x;
        page.height = size.y;
        page.owners.assign(pageSide * pageSide / (size.x * size.y), -1);
    }
    if (tile.page >= 0) pages_[tile.page].owners[tile.slot] = -1;
    tile.page = chosen;
    tile.slot = int(std::find(page.owners.begin(), page.owners.end(), -1) - page.owners.begin());
    page.owners[tile.slot] = id;
    return true;
}

void SceneryAtlas::plan(int id, glm::vec3 eye, float focal) {
    auto& group = groups_[id];
    auto& tile = group.tile;
    tile.lastSeen = frame_;
    const auto& bounds = group.bounds;
    const float distance = glm::length((bounds.minimum + bounds.maximum) * .5f - eye);
    float pressure = 10;
    if (tile.page >= 0) {
        // Estimate the worst reprojection error at the two ends of the
        // group's depth interval. A pure camera turn leaves this at zero.
        const auto motion = eye - glm::vec3(tile.quad.origin);
        const float dz = glm::dot(tile.ray, motion);
        const float nearZ = tile.nearZ - dz, farZ = tile.farZ - dz, proxy = tile.quad.origin.w - dz;
        const float toward = glm::dot(tile.center, motion);
        if (nearZ > 0 && tile.distance > toward) {
            const float lateral = glm::length(motion - tile.ray * dz);
            const float error = focal * (lateral + std::abs(dz) * tile.slope) *
                                std::max(1 / nearZ - 1 / proxy, 1 / proxy - 1 / farZ);
            const float angle = glm::length(motion - tile.center * toward) / (tile.distance - toward);
            pressure = std::max(error / 6.f, angle / std::tan(glm::radians(8.f)));
            const float scale = tile.distance / distance;
            if (scale > 1.3f || scale < .67f) pressure = std::max(pressure, 1.1f);
            group.usable = pressure <= 2.5f && scale <= 1.6f;
            if (pressure < 1.f) return;
        }
    }
    const float span = focal * glm::length(bounds.maximum - bounds.minimum) / distance;
    group.priority = std::min(pressure, 10.f) * std::sqrt(float(group.triangles)) * std::min(span, 80.f);
    dirty_.push_back(id);
}

bool SceneryAtlas::prepare(int id, Capture& capture, glm::vec3 eye, float focal,
                           const glm::mat4& view, const glm::mat4& gpuProjection, int& pixels) {
    auto& group = groups_[id];
    const auto& bounds = group.bounds;
    const auto center = (bounds.maximum + bounds.minimum) * .5f;
    const auto direction = glm::normalize(center - eye);
    const auto row = [](const glm::mat4& m, int i) { return glm::vec3(m[0][i], m[1][i], m[2][i]); };
    const bool aligned = glm::dot(direction, -row(view, 2)) > .5f;
    const auto up = std::abs(direction.y) > .99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    capture.view = aligned ? view : glm::lookAt(eye, center, up);
    const auto x = row(capture.view, 0), y = row(capture.view, 1), ray = -row(capture.view, 2);
    float nearZ = std::numeric_limits<float>::max(), farZ = 0;
    glm::vec2 low(nearZ), high(-nearZ);
    for (int i = 0; i < 8; ++i) {
        const auto offset = glm::vec3(i & 1 ? bounds.maximum.x : bounds.minimum.x,
                                      i & 2 ? bounds.maximum.y : bounds.minimum.y,
                                      i & 4 ? bounds.maximum.z : bounds.minimum.z) - eye;
        const float z = glm::dot(ray, offset);
        if (z <= 0) return false;
        const auto point = glm::vec2(glm::dot(x, offset), glm::dot(y, offset)) / z;
        low = glm::min(low, point);
        high = glm::max(high, point);
        nearZ = std::min(nearZ, z);
        farZ = std::max(farZ, z);
    }
    // Snap to screen pixels when possible, retain one guard texel per edge.
    // The slot is power-of-two sized but unused padding need never be drawn.
    glm::ivec2 slot(8);
    auto span = glm::max(high - low, glm::vec2(.00002f));
    for (int i = 0; i < 2; ++i) {
        const float start = std::floor(low[i] * focal);
        const float count = std::ceil((low[i] + span[i]) * focal) - start;
        if (aligned && count > 0 && count <= pageSide - 2) {
            low[i] = start / focal;
            span[i] = count / focal;
            capture.size[i] = int(count) + 2;
        } else {
            capture.size[i] = std::clamp(int(std::min(std::ceil(span[i] * focal), float(pageSide))) + 2, 3, pageSide);
        }
        while (slot[i] < capture.size[i]) slot[i] *= 2;
    }
    const int cost = slot.x * slot.y;
    if (pixels + cost > pixelBudget || !reserve(id, slot)) return false;
    pixels += cost;
    const auto pad = span / glm::vec2(capture.size - 2);
    low -= pad;
    span += 2.f * pad;
    capture.projection = gpuProjection;
    capture.projection[0][0] = 2 / span.x;
    capture.projection[1][1] = 2 / span.y;
    capture.projection[2][0] = 1 + 2 * low.x / span.x;
    capture.projection[2][1] = 1 + 2 * low.y / span.y;

    auto& tile = group.tile;
    const int across = pageSide / slot.x;
    const glm::ivec2 origin = glm::ivec2(tile.page % pagesAcross, tile.page / pagesAcross) * pageSide +
                              glm::ivec2(tile.slot % across, tile.slot / across) * slot;
    tile.nearZ = nearZ;
    tile.farZ = farZ;
    tile.ray = ray;
    tile.slope = glm::length(glm::max(-low, low + span));
    tile.distance = glm::length(center - eye);
    tile.center = direction;
    // Harmonic mean minimizes the larger inverse-depth error at both ends.
    tile.quad.origin = glm::vec4(eye, 2 / (1 / nearZ + 1 / farZ));
    tile.quad.base = glm::vec4(ray + low.x * x + low.y * y, 1 / farZ);
    tile.quad.dx = glm::vec4(x * span.x, std::max(1e-10f, 1 / nearZ - 1 / farZ));
    tile.quad.dy = glm::vec4(y * span.y, float(updates_.size()));
    tile.quad.region = glm::vec4(origin, capture.size) / float(side);
    group.usable = true;
    return true;
}

bool SceneryAtlas::render(Renderer& r, glm::vec3 eye, const glm::mat4& view,
                          const glm::mat4& projection, const glm::mat4& gpuProjection,
                          const DayNightLighting& light, const Atmosphere& atmosphere,
                          const std::function<void()>& prepareTown) {
    // A stationary camera should keep its tiles, but never retain daylight
    // through sunset. Compare against capture lighting, not the prior frame.
    const float wetness = r.wetAsphalt_ ? r.weather_.roadWetness : 0.f;
    if (light_ && (glm::distance(light_->sun.color, light.sun.color) > .06f ||
                   glm::distance(light_->sun.direction, light.sun.direction) > .10f ||
                   glm::distance(light_->sun.skyAmbient, light.sun.skyAmbient) > .04f ||
                   glm::distance(light_->sun.groundAmbient, light.sun.groundAmbient) > .04f ||
                   glm::distance(light_->unlitColor, light.unlitColor) > .04f ||
                   glm::distance(atmosphere_.color, atmosphere.color) > .04f ||
                   std::abs(atmosphere_.density - atmosphere.density) > .00008f ||
                   std::abs(atmosphere_.groundFog.density - atmosphere.groundFog.density) > .001f ||
                   std::abs(wetness_ - wetness) > .1f || (wetness_ > 0) != (wetness > 0)))
        invalidate();
    if (!light_) {
        light_ = light;
        atmosphere_ = atmosphere;
        wetness_ = wetness;
    }
    ++frame_;
    dirty_.clear();
    updates_.clear();
    quads_.clear();
    const float focal = .5f * r.height_ * projection[1][1];
    index_.query(projection * view, visible_);
    for (const int id : visible_) {
        auto& group = groups_[id];
        group.usable = false;
        if (!group.triangles || (group.patch >= 0 && r.forestDetail_[group.patch])) continue;
        if (DistantSceneCache::distant(group.bounds, eye, r.distantSceneDistance_) &&
            !buildingDetailsNear(group.bounds, group.detailDistance, eye, projection))
            plan(id, eye, focal);
    }

    // Fill missing or badly displaced tiles before optional refinements.
    const auto limit = std::min<std::size_t>(dirty_.size(), updateLimit);
    std::partial_sort(dirty_.begin(), dirty_.begin() + limit, dirty_.end(), [&](int a, int b) {
        const auto& left = groups_[a];
        const auto& right = groups_[b];
        if (left.usable != right.usable) return !left.usable;
        return left.priority > right.priority;
    });
    int pixels = 0;
    for (std::size_t i = 0; i < limit; ++i) {
        const auto id = dirty_[i];
        Capture capture;
        if (!prepare(id, capture, eye, focal, view, gpuProjection, pixels)) continue;
        if (updates_.empty()) {
            // Allocate the 20 MiB targets only when a group can be captured.
            if (!vao_) initialize(r.shaderDirectory_);
            r.beginTownPass(eye, projection, nullptr);
            prepareTown();
            r.materialState_.reset();
            glBindFramebuffer(GL_FRAMEBUFFER, scratchFbo_);
            glEnable(GL_SCISSOR_TEST);
            glClearColor(0, 0, 0, 0);
        }
        const int slot = int(updates_.size());
        const int x = slot % columns * pageSide, y = slot / columns * pageSide;
        glViewport(x, y, capture.size.x, capture.size.y);
        glScissor(x, y, capture.size.x, capture.size.y);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        drawGroup(r, groups_[id], capture);
        updates_.push_back(groups_[id].tile.quad);
    }

    auto& stats = r.distantStats_;
    for (const int id : visible_) {
        const auto& group = groups_[id];
        setLive(id, !group.usable);
        if (group.usable) quads_.push_back(group.tile.quad);
        else if (group.tile.lastSeen == frame_) ++stats.atlasFallbacks;
    }
    if (quads_.empty()) return false;
    stats.active = true;
    stats.refreshed = !updates_.empty();
    stats.atlasGroups = quads_.size();
    stats.atlasUpdates = updates_.size();
    glDisable(GL_CULL_FACE);
    if (!updates_.empty()) {
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, atlasFbo_);
        glViewport(0, 0, side, side);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, depth_);
        submit(pack_, scratch_, gpuProjection, updates_);
        glEnable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, r.framebuffer_);
        glViewport(0, 0, r.width_, r.height_);
        const auto restore = [&] {
            glUniformMatrix4fv(r.viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(r.projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
        };
        if (wetness > 0) {
            r.selectWetAsphaltShader();
            restore();
        }
        if (r.treeProgram_) {
            r.selectTreeShader();
            restore();
        }
        r.selectBasicShader();
        restore();
        // The live town programs are prepared again after camera selection.
    }
    glUseProgram(composite_.id);
    glUniform3fv(eyeLocation_, 1, glm::value_ptr(eye));
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    submit(composite_, atlas_, gpuProjection, quads_);
    r.selectBasicShader();
    r.materialState_.reset();
    return true;
}

void SceneryAtlas::initialize(const std::filesystem::path& shaders) {
    const auto link = [&](const char* vert, const char* frag) {
        const auto id = createShaderProgram(shaders / vert, shaders / frag);
        return Program{id, glGetUniformLocation(id, "projection"), glGetUniformLocation(id, "reversed")};
    };
    pack_ = link("scenery_pack.vert", "scenery_pack.frag");
    composite_ = link("scenery_atlas.vert", "scenery_atlas.frag");
    eyeLocation_ = glGetUniformLocation(composite_.id, "eye");
    viewLocation_ = glGetUniformLocation(composite_.id, "view");
    glUseProgram(pack_.id);
    glUniform1i(glGetUniformLocation(pack_.id, "depth"), 1);
    glUniform1i(glGetUniformLocation(pack_.id, "side"), side);
    glUniform1i(glGetUniformLocation(pack_.id, "pageSide"), pageSide);
    glUniform1i(glGetUniformLocation(pack_.id, "columns"), columns);
    glActiveTexture(GL_TEXTURE0);
    const auto target = [](GLuint& fbo, GLuint& color, GLuint* depth, int width, int height) {
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        const auto attach = [&](GLuint& texture, bool z) {
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, z ? GL_DEPTH_COMPONENT32F : GL_RGBA8, width, height, 0,
                         z ? GL_DEPTH_COMPONENT : GL_RGBA, z ? GL_FLOAT : GL_UNSIGNED_BYTE, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, z ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                                   GL_TEXTURE_2D, texture, 0);
        };
        attach(color, false);
        if (depth) attach(*depth, true);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete scenery atlas framebuffer");
    };
    target(atlasFbo_, atlas_, nullptr, side, side);
    target(scratchFbo_, scratch_, &depth_, columns * pageSide, updateLimit / columns * pageSide);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    static_assert(sizeof(Quad) == 5 * sizeof(glm::vec4));
    for (GLuint i = 0; i < 5; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(Quad),
                              reinterpret_cast<const void*>(i * sizeof(glm::vec4)));
        glVertexAttribDivisor(i, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void SceneryAtlas::submit(const Program& program, GLuint texture, const glm::mat4& gpuProjection,
                          const std::vector<Quad>& instances) {
    glUseProgram(program.id);
    glUniformMatrix4fv(program.projection, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    glUniform1i(program.reversed, sceneReversedDepth);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(instances.size() * sizeof(Quad)), instances.data(), GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(instances.size()));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

SceneryAtlas::~SceneryAtlas() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteFramebuffers(1, &atlasFbo_);
    glDeleteFramebuffers(1, &scratchFbo_);
    glDeleteTextures(1, &atlas_);
    glDeleteTextures(1, &scratch_);
    glDeleteTextures(1, &depth_);
    glDeleteProgram(pack_.id);
    glDeleteProgram(composite_.id);
}
} // namespace viewer
