#include "paint_renderer.hpp"
#include "collision_world.hpp"
#include "particle_draw_state.hpp"
#include "scene_depth.hpp"
#include "player_eyesight.hpp"
#include "shader_program.hpp"
#include "visibility.hpp"
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
PaintRenderer::PaintRenderer(const std::filesystem::path& shaders) {
    const ParticleDrawState restore;
    program_=createShaderProgram(shaders/"basic.vert",shaders/"basic.frag",
        "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define SPRAY_PAINT");
    uniforms_=BasicShaderUniforms(program_);
    glGenVertexArrays(1,&vao_); glGenBuffers(1,&buffer_);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,buffer_);
    const auto attribute=[](GLuint slot,int size,std::size_t offset) {
        glEnableVertexAttribArray(slot);
        glVertexAttribPointer(slot,size,GL_FLOAT,GL_FALSE,sizeof(PaintVertex),reinterpret_cast<const void*>(offset));
    };
    attribute(0,3,offsetof(PaintVertex,position));
    attribute(1,3,offsetof(PaintVertex,normal));
    attribute(2,4,offsetof(PaintVertex,brush));
    attribute(3,4,offsetof(PaintVertex,tint));
}
PaintRenderer::~PaintRenderer() {
    glDeleteBuffers(1,&buffer_); glDeleteVertexArrays(1,&vao_); glDeleteProgram(program_);
}

void PaintRenderer::draw(const Camera& camera,float aspect,const CollisionWorld& world,const PaintLayer& paint,
                         const std::vector<PaintStroke>* preview) {
    if (&paint!=layer_ || generation_!=paint.generation) {
        batches_.clear(); bulletMeshes_.clear(); layer_=&paint; generation_=paint.generation;
    }
    const auto& strokes=paint.strokes;
    for (std::size_t i=batches_.empty()?0:batches_.back().end;i<strokes.size();++i) {
        const auto& s=strokes[i];
        if (batches_.empty() || i-batches_.back().first>=128 ||
            glm::distance(strokes[batches_.back().first].to,s.to)>8)
            batches_.push_back({s.from,s.to,i,i,i,world.runtimeRevision(),{}});
        auto& batch=batches_.back();
        batch.low=glm::min(batch.low,glm::min(s.from,s.to)-glm::vec3(.14f));
        batch.high=glm::max(batch.high,glm::max(s.from,s.to)+glm::vec3(.14f));
        batch.end=i+1;
    }
    const auto eye=camera.position();
    const auto view=camera.view();
    const auto lens=camera.projection(aspect);
    const Frustum frustum(lens*view);
    const auto bulletRange=bulletDistance*eyesightMagnification(lens[1][1]);
    visible_.clear();
    for (auto& batch:batches_) {
        if (glm::distance(glm::clamp(eye,batch.low,batch.high),eye)>60 ||
            !frustum.intersects(batch.low,batch.high)) continue;
        if (batch.revision!=world.runtimeRevision()) {
            batch.mesh.clear(); batch.built=batch.first; batch.revision=world.runtimeRevision();
        }
        for (;batch.built<batch.end;++batch.built)
            appendPaintGeometry(world,strokes[batch.built],batch.built,batch.mesh);
        visible_.insert(visible_.end(),batch.mesh.begin(),batch.mesh.end());
    }
    if (preview) {
        auto id=strokes.size();
        for (const auto& stroke:*preview) appendPaintGeometry(world,stroke,id++,visible_);
    }
    // Interiors can unload and reload while the authoritative marks remain.
    if (bulletRevision_!=world.runtimeRevision()) {
        bulletMeshes_.clear();
        bulletRevision_=world.runtimeRevision();
    }
    const auto& marks=paint.bullets.marks();
    for (auto it=bulletMeshes_.begin();it!=bulletMeshes_.end();) {
        if (marks.empty() || it->first<marks.front().id) it=bulletMeshes_.erase(it);
        else ++it;
    }
    for (const auto& mark:marks) {
        const auto p=mark.hit.point;
        if (glm::distance(p,eye)>bulletRange || !frustum.intersects(p-glm::vec3(.03f),p+glm::vec3(.03f)))
            continue;
        auto [it,added]=bulletMeshes_.try_emplace(mark.id);
        if (added) appendBulletGeometry(world,mark.hit,mark.id,it->second);
        visible_.insert(visible_.end(),it->second.begin(),it->second.end());
    }
    for (const auto& p:paint.bullets.previews)
        if (glm::distance(p.hit.point,eye)<=bulletRange)
            appendBulletGeometry(world,p.hit,std::uint32_t(p.command),visible_);
    if (visible_.empty()) return;
    submit(camera,aspect,visible_.data(),visible_.size());
}

void PaintRenderer::warmDraw() {
    // Exercise the first six-vertex bullet decal without adding a world mark.
    const PaintVertex decal[6]{};
    submit(Camera{},1,decal,6);
}

void PaintRenderer::submit(const Camera& camera,float aspect,const PaintVertex* vertices,std::size_t count) {
    const ParticleDrawState restore;
    glUseProgram(program_);
    const auto projection=sceneProjection(camera,aspect);
    const auto view=camera.view();
    const auto eye=camera.position();
    glUniformMatrix4fv(uniforms_.projectionLocation_,1,GL_FALSE,glm::value_ptr(projection));
    glUniformMatrix4fv(uniforms_.viewLocation_,1,GL_FALSE,glm::value_ptr(view));
    glUniformMatrix4fv(uniforms_.modelLocation_,1,GL_FALSE,glm::value_ptr(glm::mat4(1)));
    glUniformMatrix3fv(uniforms_.normalLocation_,1,GL_FALSE,glm::value_ptr(glm::mat3(1)));
    glUniform3fv(uniforms_.eyeLocation_,1,glm::value_ptr(eye));
    glUniform4f(uniforms_.colorLocation_,1,1,1,1);
    glUniform1i(uniforms_.hasTextureLocation_,GL_FALSE);
    glUniform1i(uniforms_.alphaLocation_,2);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
    glEnable(GL_CULL_FACE); glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,buffer_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(count*sizeof(PaintVertex)),vertices,GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES,0,GLsizei(count));
}
} // namespace viewer
