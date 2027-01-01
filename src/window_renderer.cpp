#include "ground_detail.hpp"
#include "renderer.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
// Rebuild only the affected transparent building draw. The fixed border
// stays in the wall and each moving rail keeps its original texture region.
Primitive windowMesh(const WindowLayer& layer,const WindowBuilding& building) {
    Primitive mesh;
    for (auto k=building.first;k<building.end;++k) {
        const auto first=k*2;
        const auto& w=layer.opening(first);
        const auto quad=[&](glm::vec3 center,glm::vec3 right,glm::vec3 normal,
                            float x0,float x1,float y0,float y1,float offset) {
            const auto index=std::uint32_t(mesh.vertices.size());
            for (const auto p:{glm::vec2(x0,y0),glm::vec2(x1,y0),glm::vec2(x1,y1),glm::vec2(x0,y1)}) {
                const auto uv=glm::vec2((p.x+offset)/w.width+.5f,p.y/w.height+.5f);
                mesh.vertices.push_back({center+right*p.x+glm::vec3(0,p.y,0),normal,uv});
            }
            mesh.indices.insert(mesh.indices.end(),{index,index+1,index+2,index,index+2,index+3});
        };
        const float x=w.width*.5f, y=w.height*.5f;
        const auto fixed=[&](float a,float b,float c,float d) {
            quad(w.center,w.right(),w.outward(),a,b,c,d,0);
        };
        if (!layer.state(first).cutsWall() && (!building.paired || !layer.state(first+1).cutsWall())) {
            fixed(-x,x,-y,y);
            continue;
        }
        const auto half=w.halfAperture();
        const float top=half.y;
        fixed(-x,x,-y,-top); fixed(-x,x,top,y);
        fixed(-x,-half.x,-top,top); fixed(half.x,x,-top,top);
        for (auto id=first;id<=first+unsigned(building.paired);++id) {
            const auto sash=layer.leaf(id);
            const float edge=sash.width*.5f;
            const float offset=building.paired?((id&1)?edge:-edge):0;
            const auto state=layer.state(id);
            // Give the exposed stiles the collision panel's thickness so
            // an open sash remains visible even when viewed edge-on.
            const auto side=[&](float x,float low,float high,float sign) {
                const auto index=std::uint32_t(mesh.vertices.size());
                const auto depth=sash.outward*sash.box().halfExtents.z;
                const auto bottom=sash.point(x,low), upper=sash.point(x,high);
                const glm::vec2 uv(.04f,.5f);
                for (auto v:{bottom-depth,bottom+depth,upper+depth,upper-depth})
                    mesh.vertices.push_back({v,sign*sash.right,uv});
                mesh.indices.insert(mesh.indices.end(),{index,index+1,index+2,index,index+2,index+3});
            };
            const auto panel=[&](float a,float b,float c,float d) {
                quad(sash.center,sash.right,sash.outward,a,b,c,d,offset);
                if (state.angle && a==-edge) side(a,c,d,-1);
                if (state.angle && b==edge) side(b,c,d,1);
            };
            if (!state.broken()) panel(-edge,edge,-top,top);
            else {
                sash.visitBrokenRails(panel);
                const auto& gap=sash.brokenGap;
                if (gap.left>-edge) side(gap.left,-gap.halfHeight,gap.halfHeight,1);
                if (gap.right<edge) side(gap.right,-gap.halfHeight,gap.halfHeight,-1);
            }
        }
    }
    return mesh;
}
} // namespace

void Renderer::updateWindows(const CollisionWorld& collision,double seconds) {
    const auto* next=collision.windows() && collision.windows()->hasCutouts()?&collision:nullptr;
    for (auto it=windowMeshes_.begin();it!=windowMeshes_.end();) {
        if (windowWorld_!=next || !it->second.visible) {
            releaseModel(it->second.gpu);
            it=windowMeshes_.erase(it);
        } else {
            it->second.visible=false;
            ++it;
        }
    }
    if (windowWorld_!=next) shards_=WindowShards{};
    windowWorld_=next;
    windowSeconds_=seconds;
}
Renderer::MeshGPU& Renderer::bindWindowMesh(ModelGPU& gpu) {
    if (gpu.meshes.empty()) {
        gpu.meshes.resize(1);
        auto& m=gpu.meshes.front();
        glGenVertexArrays(1,&m.vao); glGenBuffers(1,&m.vbo); glGenBuffers(1,&m.ebo);
        glBindVertexArray(m.vao);
        glBindBuffer(GL_ARRAY_BUFFER,m.vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,m.ebo);
        bindMeshAttributes(false);
    }
    auto& m=gpu.meshes.front();
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER,m.vbo);
    return m;
}
void Renderer::streamWindowMesh(ModelGPU& gpu,const Primitive& mesh) {
    auto& m=bindWindowMesh(gpu);
    m.count=GLsizei(mesh.indices.size());
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(mesh.vertices.size()*sizeof(Vertex)),mesh.vertices.data(),GL_DYNAMIC_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(mesh.indices.size()*sizeof(std::uint32_t)),mesh.indices.data(),GL_DYNAMIC_DRAW);
}
const WindowBuilding* Renderer::modifiedWindowBuilding(std::size_t draw) const {
    if (!windowWorld_) return nullptr;
    const auto& layer=*windowWorld_->windows();
    const auto* building=layer.forDraw(draw);
    if (!building || building->draw!=draw) return nullptr;
    return layer.building(2*building->first).modified.empty() ? nullptr : building;
}
void Renderer::drawWindowBuilding(const WindowBuilding& building) {
    const auto& layer=*windowWorld_->windows();
    const auto& owner=layer.building(2*building.first);
    auto& cached=windowMeshes_[building.draw];
    cached.visible=true;
    if (cached.revision!=owner.revision) {
        streamWindowMesh(cached.gpu,windowMesh(layer,building));
        cached.revision=owner.revision;
    }
    const auto& mesh=cached.gpu.meshes.front();
    setGroundSurface(GroundSurface::None);
    applyMaterial(model_,model_.meshes.at(sceneDraws_[building.draw].primitive).material,false);
    glUniformMatrix4fv(modelLocation_,1,GL_FALSE,glm::value_ptr(glm::mat4(1)));
    glUniformMatrix3fv(normalLocation_,1,GL_FALSE,glm::value_ptr(glm::mat3(1)));
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr);
}
void Renderer::drawWindowShards(glm::vec3 eye) {
    if (!windowWorld_) return;
    const bool changed=shards_.update(*windowWorld_,floorplanSource_,eye,windowSeconds_);
    const auto& data=shards_.mesh();
    if (data.indices.empty()) return;
    if (changed) {
        auto& m=bindWindowMesh(shardMesh_);
        const auto& ranges=shards_.changedRanges();
        constexpr auto stride=WindowShards::verticesPerLeaf;
        if (data.vertices.size()>shardCapacity_ || ranges.size()*stride>=data.vertices.size()) {
            // Grow with the CPU buffer so entering one more leaf doesn't
            // reallocate the entire GPU mesh on every step.
            shardCapacity_=data.vertices.capacity();
            glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(shardCapacity_*sizeof(Vertex)),nullptr,GL_DYNAMIC_DRAW);
            glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(data.vertices.size()*sizeof(Vertex)),data.vertices.data());
        } else {
            for (auto first:ranges)
                glBufferSubData(GL_ARRAY_BUFFER,GLintptr(first*sizeof(Vertex)),stride*sizeof(Vertex),
                                data.vertices.data()+first);
        }
        if (shards_.indicesChanged()) {
            m.count=GLsizei(data.indices.size());
            glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(data.indices.size()*sizeof(std::uint32_t)),
                         data.indices.data(),GL_DYNAMIC_DRAW);
        }
    }
    const auto& mesh=shardMesh_.meshes.front();
    setGroundSurface(GroundSurface::None);
    Material glass;
    glass.doubleSided=true; glass.alphaMode="BLEND";
    applyMaterial(shardMesh_,glass,false);
    glUniformMatrix4fv(modelLocation_,1,GL_FALSE,glm::value_ptr(glm::mat4(1)));
    glUniformMatrix3fv(normalLocation_,1,GL_FALSE,glm::value_ptr(glm::mat3(1)));
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr);
    ++sceneStats_.drawCalls;
}
} // namespace viewer
