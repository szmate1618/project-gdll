#include "gpu_trees.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
constexpr GLuint lanes = 128;
struct Record {
    glm::vec3 lo;
    GLuint id;
    glm::vec3 hi;
    GLuint billboard;
    glm::vec4 authoredLo, authoredHi, root;
};
static_assert(sizeof(Record)==80);
}

GpuTrees::GpuTrees(Renderer& r) : r_(r) {
    static_assert(sizeof(Command)==20 && sizeof(List)==16);
    if (r.gpuTrees_) throw std::logic_error("Overlapping GPU tree selectors");
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 4 || (major == 4 && minor < 3))
        throw std::runtime_error("GPU tree selection requires OpenGL 4.3");
    if (!r.indexedTreeColor_.program || !r.treeRecordTexture_)
        throw std::runtime_error("GPU tree selection needs resident indexed tree records");
    GLint64 limit = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &limit);
    if (r.treeInstances_.size() > std::size_t(limit)/sizeof(Record))
        throw std::runtime_error("Tree records exceed GPU storage capacity");

    // Group by asset without changing relative order inside a BVH. Both
    // selected cards and full trees use that order to break depth ties.
    std::vector<Record> records;
    std::vector<std::vector<Block>> perAsset(r.treeBatches_.size());
    const auto& groups = r.treeVisibility_.groups_;
    for (std::size_t patch=0; patch<groups.size(); ++patch) {
        const auto& group = groups[patch];
        std::vector<std::vector<GLuint>> ids(perAsset.size());
        for (auto local : group.index.order_) {
            auto id = group.trees[local];
            ids[r.treeInstances_[id].asset].push_back(GLuint(id));
        }
        for (GLuint asset=0; asset<ids.size(); ++asset) {
            for (const auto id : ids[asset]) {
                const auto& box = r.treeCacheBounds_[id];
                const auto& authored = r.treeAuthoredBounds_[id];
                auto& queue = perAsset[asset];
                if (queue.empty() || queue.back().patch != patch || queue.back().count == lanes)
                    queue.push_back({box, GLuint(records.size()), 0, asset, patch});
                auto& block = queue.back();
                block.bounds.minimum = glm::min(block.bounds.minimum, box.minimum);
                block.bounds.maximum = glm::max(block.bounds.maximum, box.maximum);
                ++block.count;
                records.push_back({box.minimum,id,box.maximum,GLuint(r.treeBatches_[asset].billboard.has_value()),
                    {authored.minimum,0}, {authored.maximum,0}, {r.treeInstances_[id].root,0}});
            }
        }
    }
    GLuint base = 0;
    for (std::size_t i=0; i<perAsset.size(); ++i) {
        const auto& batch = r.treeBatches_[i];
        const auto first = base;
        for (const auto& block : perAsset[i]) {
            blocks_.push_back(block);
            base += block.count;
        }
        for (int mode=0; mode<3; ++mode) {
            const GLuint count = mode ? GLuint(batch.billboard.has_value()) : GLuint(batch.draws.size());
            lists_.push_back({0,0,GLuint(commands_.size()),count});
            commands_.insert(commands_.end(),count,Command{0,0,0,0,GLuint(mode*records.size() + first)});
        }
    }
    if (records.empty() || base != r.treeInstances_.size()) throw std::runtime_error("Incomplete GPU tree blocks");
    GLint maxGroups = 0;
    glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 0, &maxGroups);
    if (std::max(blocks_.size(),lists_.size()) > std::size_t(maxGroups) ||
        blocks_.size() > std::size_t(limit)/(3*lanes*sizeof(GLuint)))
        throw std::runtime_error("Tree blocks exceed GPU dispatch or storage capacity");
    active_.reserve(blocks_.size());
    // Separate shadow, camera and optional masked prepass commands. The
    // distant capture finishes using the camera allocation before live trees.
    cameraOffset_ = GLuint(commands_.size());
    program_ = createComputeProgram(r.shaderDirectory_/"scenery_trees.comp");
    try {
        glGenBuffers(BufferCount,buffers_);
        const auto allocate = [&](Buffer which, std::size_t bytes, const void* data=nullptr) {
            glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[which]);
            glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(bytes),data,GL_DYNAMIC_COPY);
        };
        allocate(Records,records.size()*sizeof(Record),records.data());
        allocate(Counts,blocks_.size()*3*lanes*sizeof(GLuint));
        allocate(Selections,blocks_.size()*lanes*sizeof(glm::uvec2));
        allocate(Ids,records.size()*3*sizeof(GLuint));
        uploadCommands();
        r.checkErrors("GPU tree preparation");
    } catch (...) {
        release();
        throw;
    }
    r_.gpuTrees_ = this;
}

GpuTrees::~GpuTrees() {
    activate(false);
    r_.gpuTrees_ = nullptr;
    release();
}

void GpuTrees::release() noexcept {
    glDeleteBuffers(BufferCount,buffers_);
    glDeleteProgram(program_);
}

// A card switch changes the static parts of all three indirect lists.
// Only instance counts are written by the per-frame compute shader.
void GpuTrees::uploadCommands() {
    for (std::size_t i=0; i<lists_.size(); ++i) {
        const auto& batch = r_.treeBatches_[i/3];
        const auto& list = lists_[i];
        const auto mode = static_cast<TreeBillboardMode>(i%3);
        for (GLuint j=0; j<list.commandCount; ++j) {
            const auto draw = mode == TreeBillboardMode::Full ? j :
                mode == TreeBillboardMode::Side ? batch.billboard->sideDraw : batch.billboard->topDraw;
            const auto range = batch.cards[batch.draws[draw].primitive].select(r_.cardShape(batch), mode);
            auto& command = commands_[list.firstCommand+j];
            command.indices = range.count;
            command.firstIndex = range.first;
        }
    }
    std::vector<Command> draws;
    for (int i=0; i<3; ++i) draws.insert(draws.end(),commands_.begin(),commands_.end());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Commands]);
    glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(draws.size()*sizeof(Command)),draws.data(),GL_DYNAMIC_COPY);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
}

bool GpuTrees::active() const { return r_.gpuTreesActive_; }

bool GpuTrees::denseForest() {
    // Measure local forest density independently of the heading. Turning
    // in place should keep the same path even when facing a gap.
    const glm::vec3 extent(48.f);
    const VisibilityBounds region{r_.treeViewEye_-extent, r_.treeViewEye_+extent};
    r_.forestVisibility_.query(region, patches_);
    // Separate thresholds avoid switching back and forth at a clearing.
    const std::size_t threshold = active() ? 128 : 160;
    std::size_t count = 0;
    for (const auto patch : patches_) {
        if (!r_.forestDetail_[patch]) continue;
        const auto& group = r_.treeAuthoredVisibility_.groups_[patch+1];
        group.index.query(region, nearby_);
        count += nearby_.size();
        if (count >= threshold) return true;
    }
    return false;
}

void GpuTrees::beginFrame(bool occluded) {
    sunDrawn_ = false;
    if (mode_ != Mode::DenseForests) return;
    // Select once before shadows, so the far capture and foreground can
    // share one selection policy even when the camera crosses a boundary.
    const bool eligible = r_.indexedTrees_ && r_.treeCulling_ && r_.treeDepthOrdering_ &&
        r_.treeBillboardsForFrame_ && !occluded && !r_.useAtlas_ && !r_.vegetationCache_;
    activate(eligible && denseForest());
}

void GpuTrees::activate(bool enabled) {
    if (enabled == active()) return;
    r_.gpuTreesActive_ = enabled;
    for (const auto& batch : r_.treeBatches_) {
        glBindBuffer(GL_ARRAY_BUFFER,enabled ? buffers_[Ids] : batch.instanceBuffer);
        for (const auto vao : batch.indexedVaos) {
            glBindVertexArray(vao);
            glVertexAttribIPointer(4,1,GL_UNSIGNED_INT,sizeof(GLuint),nullptr);
        }
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
}

GLuint GpuTrees::commandOffset(TreePass pass) const {
    // Keep sunlight counts for readStats(). Flashlight draws finish before
    // the camera uses its commands, so they can share the same allocation.
    return pass == TreePass::SunShadow ? 0 : cameraOffset_;
}

void GpuTrees::prepare(const glm::mat4& projectionView, TreePass pass) {
    const bool shadow = pass != TreePass::Camera;
    if (pass == TreePass::SunShadow) sunDrawn_ = true;
    const Frustum frustum(projectionView);
    const auto range = r_.forestVisibilityRange();
    const auto split = shadow ? Renderer::StaticPass::All : r_.staticPass_;
    const auto origin = split == Renderer::StaticPass::All ? glm::vec3(0) : r_.distantCache_->origin();
    // Reject whole inactive patches and coarse blocks before dispatch. The
    // CPU never builds a per-tree list or waits for GPU counts.
    active_.clear();
    for (auto& list : lists_) list.blocks = 0;
    for (const auto& block : blocks_) {
        if (block.patch && !r_.forestDetail_[block.patch-1]) continue;
        if (range && !range->intersects(block.bounds)) continue;
        if (!frustum.intersects(block.bounds.minimum,block.bounds.maximum)) continue;
        if (split==Renderer::StaticPass::Near &&
            DistantSceneCache::distant(block.bounds,origin,r_.distantSceneDistance_)) continue;
        auto& list = lists_[3*block.asset];
        if (!list.blocks) list.firstBlock = GLuint(active_.size());
        ++list.blocks;
        active_.emplace_back(block.first,block.count,0,0);
    }
    for (std::size_t i=0; i<lists_.size(); ++i) {
        const auto& full = lists_[i-i%3];
        lists_[i].blocks = full.blocks;
        lists_[i].firstBlock = full.firstBlock;
    }
    const auto stream = [&](Buffer which, std::size_t bytes, const void* data) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[which]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(bytes),data,GL_STREAM_DRAW);
    };
    stream(Blocks,std::max<std::size_t>(1,active_.size())*sizeof(glm::uvec4),active_.empty()?nullptr:active_.data());
    stream(Lists,lists_.size()*sizeof(List),lists_.data());
    const glm::uvec2 zero(0);
    stream(Totals,sizeof(zero),&zero);

    GLint previous = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM,&previous);
    glUseProgram(program_);
    for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,buffers_[i]);
    glUniform4fv(0,6,glm::value_ptr(frustum.planes_[0]));
    glUniform4fv(6,1,glm::value_ptr(glm::vec4(r_.treeViewEye_,r_.treeBillboardDistance_)));
    glUniform3fv(7,1,glm::value_ptr(r_.treeViewForward_));
    glUniform3fv(8,1,glm::value_ptr(range ? glm::vec3(range->center,range->radius) : glm::vec3(0)));
    glUniform4fv(9,1,glm::value_ptr(glm::vec4(origin,r_.distantSceneDistance_)));
    glUniform1i(10,int(split));
    glUniform1i(11,shadow);
    glUniform1ui(12,commandOffset(pass));
    glUniform1ui(13,GLuint(commands_.size()));
    for (int stage=0; stage<3; ++stage) {
        glUniform1i(14,stage);
        glDispatchCompute(GLuint(stage==1 ? lists_.size() : active_.size()),1,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_COMMAND_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,0);
    glUseProgram(GLuint(previous));
    if (!shadow) depthEligible_ = split != Renderer::StaticPass::Far && !r_.useAtlas_ && !range;
}

void GpuTrees::readStats() {
    if (!active()) return;
    std::vector<Command> draws(commands_.size()*3);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers_[Commands]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER,0,GLsizeiptr(draws.size()*sizeof(Command)),draws.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    auto& stats = r_.treeStats_;
    stats.visible = stats.triangles = stats.depthTriangles = 0;
    stats.fullDetail = stats.sideBillboards = stats.topBillboards = 0;
    r_.sceneStats_.sunTrees = 0;
    for (std::size_t i=0; i<lists_.size(); ++i) {
        const auto& list = lists_[i];
        if (!list.commandCount) continue;
        const auto first = list.firstCommand;
        const auto count = draws[cameraOffset_ + first].instances;
        stats.visible += count;
        auto& level = i%3==0 ? stats.fullDetail : i%3==1 ? stats.sideBillboards : stats.topBillboards;
        level += count;
        if (sunDrawn_ && i%3==0) r_.sceneStats_.sunTrees += draws[first].instances;
        for (GLuint j=first; j<first+list.commandCount; ++j) {
            const auto& draw = draws[cameraOffset_+j];
            if (draw.instances != count || draw.firstInstance != commands_[j].firstInstance)
                throw std::runtime_error("Inconsistent GPU tree indirect command");
            const auto depth = depthEligible_ ? draws[2*cameraOffset_+j].instances : 0;
            stats.depthTriangles += std::size_t(depth)*(draw.indices/3);
            stats.triangles += std::size_t(count+depth)*(draw.indices/3);
        }
    }
}
} // namespace viewer
