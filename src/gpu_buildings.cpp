#include "gpu_buildings.hpp"
#include "building_batch.hpp"
#include "ground_detail.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>

namespace viewer {
namespace {
struct Member {
    glm::vec3 lo;
    GLuint first;
    glm::vec3 hi;
    GLuint count;
};
static_assert(sizeof(Member)==32);
constexpr auto commandBytes = 5*sizeof(GLuint);
}

GpuBuildings::GpuBuildings(Renderer& r) : r_(r) {
    if (!r.depthBuffer_ || r.width_<=0 || r.height_<=0 || r.buildingVisibility_.empty())
        throw std::runtime_error("GPU building comparison needs a sized forward view with building cells");
    // buildBatches appends each source's original index count in draw order.
    // Reconstruct those subranges once, checking against the actual packed EBO.
    std::vector<Member> members;
    const auto pack = [&](const auto& owners, const auto& ranges, auto& spans) {
        std::vector<std::vector<std::size_t>> sources(ranges.size());
        for (std::size_t i=0; i<owners.size(); ++i)
            if (owners[i]!=noBuildingBatch) sources.at(owners[i]).push_back(i);
        for (std::size_t i=0; i<ranges.size(); ++i) {
            const auto& range = ranges[i];
            spans.push_back({GLuint(members.size()),GLuint(sources[i].size())});
            std::size_t first = range.firstIndex;
            for (auto id : sources[i]) {
                const auto& box = r.sceneVisibility_.drawBounds(id);
                const auto count = r.model_.meshes[r.sceneDraws_[id].primitive].count;
                members.push_back({box.minimum,GLuint(first),box.maximum,GLuint(count)});
                first += count;
            }
            if (first != range.firstIndex + range.count)
                throw std::runtime_error("GPU building subranges disagree with packed geometry");
        }
    };
    pack(r.fixedExteriorBatchForDraw_,r.fixedExteriorRanges_,fixed_);
    pack(r.wallBatchForDraw_,r.wallRanges_,walls_);
    try {
        tilesProgram_ = createComputeProgram(r.shaderDirectory_/"scenery_depth.comp");
        cullProgram_ = createComputeProgram(r.shaderDirectory_/"scenery_buildings.comp");
        glGenTextures(1,&depth_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,depth_);
        const auto format = r.sceneDepthMode_==SceneDepthMode::Conventional24 ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT32F;
        glTexStorage2D(GL_TEXTURE_2D,1,format,r.width_,r.height_);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D,0);
        glGenBuffers(BufferCount,buffers_);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Members]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(members.size()*sizeof(Member)),members.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Commands]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(members.size()*commandBytes),nullptr,GL_DYNAMIC_COPY);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Tiles]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(((r.width_+7)/8)*((r.height_+7)/8)*sizeof(float)),nullptr,GL_DYNAMIC_COPY);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
        r.checkErrors("GPU building buffers");
    } catch (...) {
        release();
        throw;
    }
}

GpuBuildings::~GpuBuildings() {
    enable(false);
    release();
}

void GpuBuildings::release() noexcept {
    glDeleteBuffers(BufferCount,buffers_);
    glDeleteTextures(1,&depth_);
    glDeleteProgram(tilesProgram_);
    glDeleteProgram(cullProgram_);
}

void GpuBuildings::enable(bool enabled) {
    if (enabled == (r_.gpuBuildings_ == this)) return;
    if (enabled && r_.gpuBuildings_) throw std::logic_error("Overlapping building trials");
    r_.gpuBuildings_ = enabled ? this : nullptr;
    glBindFramebuffer(GL_FRAMEBUFFER,r_.framebuffer_);
    if (enabled) glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth_,0);
    else glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,r_.depthBuffer_);
}

void GpuBuildings::begin(const glm::mat4& projectionView) {
    projectionView_ = projectionView;
    cells_.clear();
    items_.clear();
    count_ = 0;
    collecting_ = false;
}

void GpuBuildings::queue(const BuildingDrawRange& range, Span span) {
    cells_.emplace_back(span.first,span.count,count_,0);
    items_.push_back({&range,cells_.size()-1});
    count_ += span.count;
}

std::size_t GpuBuildings::finish() {
    collecting_ = false;
    auto& r = r_;
    GLint previous = 0, indirect = 0;
    if (count_) {
        glGetIntegerv(GL_CURRENT_PROGRAM,&previous);
        glGetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING,&indirect);
        glUseProgram(tilesProgram_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,depth_);
        glUniform1i(0,sceneReversedDepth);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,buffers_[Tiles]);
        glDispatchCompute((r.width_+7)/8,(r.height_+7)/8,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glBindTexture(GL_TEXTURE_2D,0);
        r.materialState_.reset();

        glUseProgram(cullProgram_);
        glUniformMatrix4fv(0,1,GL_FALSE,glm::value_ptr(projectionView_));
        glUniform2i(4,r.width_,r.height_);
        glUniform1i(5,sceneReversedDepth);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Cells]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(cells_.size()*sizeof(glm::uvec4)),cells_.data(),GL_STREAM_DRAW);
        const Stats zero{};
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Totals]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,sizeof(Stats),&zero,GL_STREAM_READ);
        for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,buffers_[i]);
        glDispatchCompute(GLuint(cells_.size()),1,1);
        glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
        for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,0);
        glUseProgram(GLuint(previous));
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER,buffers_[Commands]);
    }

    // Replay the original sequence. Individual near walls and non-batched
    // details still bind their normal shaders and may split indirect spans.
    std::size_t calls = 0;
    for (std::size_t i=0; i<items_.size();) {
        const auto& item = items_[i++];
        ++calls;
        if (!item.range) {
            r.draw(r.sceneDraws_[item.source]);
            continue;
        }
        const auto& range = *item.range;
        r.setGroundSurface(GroundSurface::None);
        const glm::mat4 identity(1);
        const glm::mat3 normal(1);
        glUniformMatrix4fv(r.modelLocation_,1,GL_FALSE,glm::value_ptr(identity));
        glUniformMatrix3fv(r.normalLocation_,1,GL_FALSE,glm::value_ptr(normal));
        glBindVertexArray(r.buildingModel_.meshes[range.page].vao);
        r.applyMaterial(r.model_,r.buildingModel_.materials[range.material],false,range.packedSolid);
        while (i<items_.size() && items_[i].range && items_[i].range->page==range.page &&
               items_[i].range->material==range.material) ++i;
        const auto first = cells_[item.source].z;
        const auto& last = cells_[items_[i-1].source];
        glMultiDrawElementsIndirect(GL_TRIANGLES,GL_UNSIGNED_INT,reinterpret_cast<const void*>(first*commandBytes),
                                    GLsizei(last.z+last.y-first),0);
    }
    if (count_) glBindBuffer(GL_DRAW_INDIRECT_BUFFER,GLuint(indirect));
    return calls;
}

GpuBuildings::Stats GpuBuildings::readStats() const {
    Stats stats;
    if (r_.gpuBuildings_ == this && count_) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Totals]);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER,0,sizeof(stats),&stats);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
        if (stats.tested!=count_ || stats.hidden+stats.outside>count_)
            throw std::runtime_error("Invalid GPU building command counts");
    }
    return stats;
}
} // namespace viewer
