#include "visibility_buffer.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"

#include <algorithm>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr std::size_t texelsPerTriangle = 3 * 3; // position, normal, color at each corner
constexpr std::size_t bytesPerTriangle = texelsPerTriangle * 4 * sizeof(GLfloat);
constexpr std::size_t streamBudget = 32 * 1024 * 1024;
}

void Renderer::setCrowdShading(CrowdShading mode) {
    if (mode == CrowdShading::Standard || !zombieSource_) {
        opaqueCrowd_.reset();
        return;
    }
    const bool triangleIds = mode == CrowdShading::TriangleIds;
    if (opaqueCrowd_ && bool(opaqueCrowd_->visibility) == triangleIds) return;
    auto pass = std::make_unique<OpaqueCrowdPass>(shaderDirectory_, triangleIds);
    auto* buffer = pass->visibility.get();
    // The shipped assets have separate GL textures with identical contents.
    // Verify that once on opt-in, so the resolve needs just one sampler.
    const ImageData* palette = nullptr;
    const Texture* sampler = nullptr;
    const auto compatible = [&](const ZombieGeometry& geometry, const Model& model) {
        for (const auto& mesh : geometry.model.meshes) {
            const auto& mat = material(geometry.model, mesh.material);
            if (mat.alphaMode != "OPAQUE") return false;
            if (!buffer || mat.baseColorTexture < 0) continue;
            const auto index = static_cast<std::size_t>(mat.baseColorTexture);
            if (index >= model.textures.size() || index >= geometry.model.textures.size() ||
                !geometry.model.textures[index]) return false;
            const auto& texture = model.textures[index];
            // Mip selection needs derivatives across primitive boundaries.
            if (texture.minFilter != texture.magFilter) return false;
            if (texture.image < 0 || static_cast<std::size_t>(texture.image) >= model.images.size()) return false;
            const auto& image = model.images[texture.image];
            if (!palette) {
                palette = &image;
                sampler = &texture;
                buffer->palette = geometry.model.textures[index];
            } else if (texture.minFilter != sampler->minFilter || texture.wrapS != sampler->wrapS ||
                       texture.wrapT != sampler->wrapT || image.width != palette->width ||
                       image.height != palette->height || image.rgba != palette->rgba) return false;
        }
        return true;
    };
    for (std::size_t i = 0; i < zombieBatches_.size(); ++i) {
        auto& batch = zombieBatches_[i];
        batch.opaquePassCompatible = compatible(batch, zombieSource_->assets[i].model);
        for (std::size_t l = 0; l < batch.lods.size(); ++l)
            batch.lods[l].opaquePassCompatible = compatible(batch.lods[l], zombieSource_->lodAssets[i][l].model);
    }
    opaqueCrowd_ = std::move(pass);
}

std::size_t Renderer::opaqueCrowdTriangles() const {
    // Eligibility is gathered with the existing camera lists. Only the small
    // set of mesh batches needs a second visit, even for very large crowds.
    if (earlyCrowdStained_) return 0;
    std::size_t triangles = 0;
    const auto include = [&](const ZombieGeometry& geometry) {
        const auto& instances = geometry.earlyCameraInstances;
        if (instances.empty()) return true;
        if (!geometry.opaquePassCompatible) return false;
        for (const auto& mesh : geometry.model.meshes)
            triangles += instances.size() * (mesh.count / 3);
        return true;
    };
    for (const auto& batch : zombieBatches_) {
        if (!include(batch)) return 0;
        for (const auto& lod : batch.lods) if (!include(lod)) return 0;
    }
    if (opaqueCrowd_->visibility && !opaqueCrowd_->visibility->fits(triangles)) return 0;
    return triangles;
}

OpaqueCrowdPass::OpaqueCrowdPass(const std::filesystem::path& shaders, bool triangleIds) {
    constexpr auto actor = "#define ZOMBIE_WOUNDS 0\n#define ACTOR_EYESIGHT 1\n";
    if (triangleIds)
        program = createShaderProgram(shaders / "basic.vert", shaders / "visibility.frag",
            std::string(actor) + "#define VISIBILITY_CAPTURE",
            {"recordPosition", "recordNormal", "recordColor"});
    else
        program = createShaderProgram(shaders / "basic.vert", shaders / "basic.frag",
            std::string(actor) + "#define TOWN_DAYLIGHT\n#define OPAQUE_CROWD");
    try {
        uniforms = BasicShaderUniforms(program);
        eyesight = glGetUniformLocation(program, "uActorEyesight");
        if (triangleIds) visibility = std::make_unique<VisibilityBuffer>(shaders, program);
    } catch (...) {
        glDeleteProgram(program);
        throw;
    }
}

OpaqueCrowdPass::~OpaqueCrowdPass() { glDeleteProgram(program); }

VisibilityBuffer::VisibilityBuffer(const std::filesystem::path& shaders, GLuint captureProgram) {
    resolveProgram = createShaderProgram(shaders / "ambient_occlusion.vert", shaders / "basic.frag",
        "#define ZOMBIE_WOUNDS 0\n#define ACTOR_EYESIGHT 1\n#define TOWN_GEOMETRY 1\n"
        "#define TOWN_DAYLIGHT\n#define VISIBILITY_RESOLVE");
    try {
        resolveUniforms = BasicShaderUniforms(resolveProgram);
    } catch (...) {
        glDeleteProgram(resolveProgram);
        throw;
    }
    range_ = glGetUniformLocation(captureProgram, "uTriangleRange");
    visibility_ = glGetUniformLocation(resolveProgram, "uVisibility");
    recordsSampler_ = glGetUniformLocation(resolveProgram, "uRecords");
    viewRay_ = glGetUniformLocation(resolveProgram, "uViewRay");
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    limit_ = std::min(streamBudget / bytesPerTriangle, maxTexels / texelsPerTriangle);
    glGenTextures(1, &ids_);
    glGenBuffers(1, &stream_);
    glGenTextures(1, &records_);
    glGenVertexArrays(1, &vao_);
}

VisibilityBuffer::~VisibilityBuffer() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteTextures(1, &records_);
    glDeleteBuffers(1, &stream_);
    glDeleteTextures(1, &ids_);
    glDeleteProgram(resolveProgram);
}

void VisibilityBuffer::begin(int width, int height, std::size_t triangles) {
    glActiveTexture(GL_TEXTURE0);
    if (width_ != width || height_ != height) {
        width_ = width;
        height_ = height;
        glBindTexture(GL_TEXTURE_2D, ids_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, width, height, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    if (capacity_ < triangles) {
        capacity_ = std::min(limit_, std::max(triangles, capacity_ * 2));
        glBindBuffer(GL_TEXTURE_BUFFER, stream_);
        glBufferData(GL_TEXTURE_BUFFER, GLsizeiptr(capacity_ * bytesPerTriangle), nullptr, GL_STREAM_COPY);
        glBindTexture(GL_TEXTURE_BUFFER, records_);
        glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, stream_);
        glBindTexture(GL_TEXTURE_BUFFER, 0);
        glBindBuffer(GL_TEXTURE_BUFFER, 0);
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids_, 0);
    const GLuint clear[4]{};
    glClearBufferuiv(GL_COLOR, 0, clear);
    first_ = 0;
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, stream_);
    glBeginTransformFeedback(GL_TRIANGLES);
}

void VisibilityBuffer::drawRange(GLsizei triangles, GLsizei instances) {
    glUniform2ui(range_, first_, triangles);
    first_ += GLuint(triangles) * GLuint(instances);
}

void VisibilityBuffer::end(GLuint sceneColor) {
    glEndTransformFeedback();
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColor, 0);
}

void VisibilityBuffer::resolve(const glm::mat4& view, const glm::mat4& projection) {
    glm::mat3 ray = glm::transpose(glm::mat3(view));
    ray[0] /= projection[0][0];
    ray[1] /= projection[1][1];
    ray[2] *= -1.f;
    glUniformMatrix3fv(viewRay_, 1, GL_FALSE, glm::value_ptr(ray));
    glUniform1i(visibility_, 0);
    glUniform1i(recordsSampler_, 1);
    glUniform1i(resolveUniforms.textureLocation_, 2);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, palette);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, ids_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_BUFFER, records_);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

} // namespace viewer
