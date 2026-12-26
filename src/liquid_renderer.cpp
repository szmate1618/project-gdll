#include "liquid_renderer.hpp"
#include "ground_items.hpp"
#include "item_model_geometry.hpp"
#include "liquid_effects.hpp"
#include "liquid_geometry.hpp"
#include "particle_draw_state.hpp"
#include "scene_depth.hpp"
#include "shader_program.hpp"
#include "sun_lighting.hpp"
#include "visibility.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <set>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr float pi = 3.14159265358979323846f;
constexpr glm::vec3 liquidColor{.055f,.045f,.025f};
struct LiquidDrawState {
    ParticleDrawState common;
    GLint cullMode = GL_BACK, frontFace = GL_CCW;
    LiquidDrawState() {
        glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);
        glGetIntegerv(GL_FRONT_FACE,&frontFace);
        glCullFace(GL_BACK); glFrontFace(GL_CCW);
    }
    ~LiquidDrawState() { glCullFace(GLenum(cullMode)); glFrontFace(GLenum(frontFace)); }
};

// Legacy bottle weapons have mesh assets rather than item primitives. Build a
// hollow polygonal shell from the same cavity and opening used by the liquid.
Model columnShell(const LiquidContainerConfig& config) {
    Model result;
    result.materials.emplace_back();
    result.materials.back().baseColor={.28f,.38f,.18f,1};
    result.primitives.emplace_back();
    result.primitives.back().material=0;
    result.draws.emplace_back();
    auto& primitive=result.primitives.back();
    const auto triangle=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 outward) {
        auto normal=glm::cross(b-a,c-a);
        if (glm::dot(normal,normal)<1e-16f) return;
        if (glm::dot(normal,outward)<0) { std::swap(b,c); normal=-normal; }
        normal=glm::normalize(normal);
        for (const auto point : {a,b,c}) {
            primitive.indices.push_back(static_cast<std::uint32_t>(primitive.vertices.size()));
            primitive.vertices.push_back({point,normal,{},glm::vec4(1)});
        }
    };
    const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 outward) {
        triangle(a,b,c,outward); triangle(a,c,d,outward);
    };
    const auto point=[](glm::vec2 p,float y) { return glm::vec3(p.x,y,p.y); };
    const auto expanded=[](const std::vector<glm::vec2>& polygon,float thickness) {
        glm::vec2 center(0);
        for (const auto p:polygon) center+=p;
        center/=float(polygon.size());
        std::vector<glm::vec2> result;
        for (const auto p:polygon) result.push_back(p+glm::normalize(p-center)*thickness);
        return result;
    };
    constexpr float wall=.003f;
    const auto outer=expanded(config.footprint,wall), rim=expanded(config.opening,wall);
    const auto count=config.footprint.size();
    for (std::size_t i=0;i<count;++i) {
        const auto next=(i+1)%count;
        const auto edge=config.footprint[next]-config.footprint[i];
        const glm::vec3 outward(edge.y,0,-edge.x);
        quad(point(outer[i],config.bottom-wall),point(outer[next],config.bottom-wall),
             point(outer[next],config.top),point(outer[i],config.top),outward);
        quad(point(config.footprint[i],config.bottom),point(config.footprint[next],config.bottom),
             point(config.footprint[next],config.top),point(config.footprint[i],config.top),-outward);
        triangle(point(outer[0],config.bottom-wall),point(outer[i],config.bottom-wall),
                 point(outer[next],config.bottom-wall),{0,-1,0});
        triangle(point(config.footprint[0],config.bottom),point(config.footprint[i],config.bottom),
                 point(config.footprint[next],config.bottom),{0,1,0});
    }
    // Existing bottle profiles use matching convex polygon counts. Resample
    // their perimeter for the top shoulder when another aperture count is used.
    const auto sample=[](const std::vector<glm::vec2>& polygon,float fraction) {
        const float position=fraction*float(polygon.size());
        const auto index=static_cast<std::size_t>(position)%polygon.size();
        return glm::mix(polygon[index],polygon[(index+1)%polygon.size()],position-std::floor(position));
    };
    const auto segments=std::max(outer.size(),rim.size());
    for (std::size_t i=0;i<segments;++i) {
        const float begin=float(i)/float(segments),end=float(i+1)/float(segments);
        quad(point(sample(outer,begin),config.top),point(sample(outer,end),config.top),
             point(sample(rim,end),config.top),point(sample(rim,begin),config.top),{0,1,0});
    }
    for (std::size_t i=0;i<config.opening.size();++i) {
        const auto next=(i+1)%config.opening.size();
        const auto edge=config.opening[next]-config.opening[i];
        const glm::vec3 outward(edge.y,0,-edge.x);
        quad(point(rim[i],config.top),point(rim[next],config.top),
             point(rim[next],config.top+config.rimHeight),point(rim[i],config.top+config.rimHeight),outward);
        quad(point(config.opening[i],config.top-config.openingDepth),point(config.opening[next],config.top-config.openingDepth),
             point(config.opening[next],config.top+config.rimHeight),point(config.opening[i],config.top+config.rimHeight),-outward);
        quad(point(rim[i],config.top+config.rimHeight),point(rim[next],config.top+config.rimHeight),
             point(config.opening[next],config.top+config.rimHeight),point(config.opening[i],config.top+config.rimHeight),{0,1,0});
    }
    return result;
}
} // namespace

LiquidRenderer::LiquidRenderer(const std::filesystem::path& shaders) {
    const ParticleDrawState state;
    try {
        program_=createShaderProgram(shaders/"basic.vert",shaders/"basic.frag",
            "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define PROP_HIGHLIGHTS");
        uniforms_=BasicShaderUniforms(program_);
        glUseProgram(program_);
        glUniform1i(glGetUniformLocation(program_,"uPropHighlights"),GL_TRUE);
        // Standalone effects use the same daylight defaults as the scene.
        // Renderer replaces these with the complete current lighting each frame.
        const SunLighting sunlight;
        const auto direction=glm::normalize(sunlight.direction);
        glUniform3fv(uniforms_.sunDirectionLocation_,1,glm::value_ptr(direction));
        glUniform3fv(uniforms_.sunColorLocation_,1,glm::value_ptr(sunlight.color));
        glUniform3fv(uniforms_.skyAmbientLocation_,1,glm::value_ptr(sunlight.skyAmbient));
        glUniform3fv(uniforms_.groundAmbientLocation_,1,glm::value_ptr(sunlight.groundAmbient));
        glUniform1i(uniforms_.shadowMapLocation_,3);
        glUniform1i(uniforms_.flashlightShadowMapLocation_,4);
        glGenVertexArrays(1,&vao_); glGenBuffers(1,&vertices_);
        glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,vertices_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,normal)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,color)));
    } catch (...) { release(); throw; }
}
LiquidRenderer::~LiquidRenderer() { release(); }
void LiquidRenderer::release() noexcept {
    glDeleteBuffers(1,&vertices_); glDeleteVertexArrays(1,&vao_);
    if (program_) glDeleteProgram(program_);
}

void LiquidRenderer::draw(const Camera& camera,float aspect,const std::vector<GroundItemPose>& items,
                          const std::vector<LiquidDropPose>& drops,const std::vector<LiquidStain>& stains) {
    triangles_.clear(); scratch_.clear(); opaque_.clear();
    const Frustum frustum(camera.projection(aspect)*camera.view());
    const auto append=[&](Vertex a,Vertex b,Vertex c) {
        const auto center=(a.position+b.position+c.position)/3.f;
        triangles_.push_back({a,b,c,glm::dot(center-camera.position(),camera.direction())});
    };
    std::set<std::uint64_t> activeContents;
    for (const auto& pose:items) {
        const auto& item=pose.entry.item;
        const auto& config=item.inventory().liquidContainer;
        if (!config) continue;
        const auto half=glm::vec3(glm::length(pose.body.halfExtents));
        if (!frustum.intersects(pose.body.center-half,pose.body.center+half)) continue;
        const auto& model=item.inventory().model;
        const auto bounds=itemModelBounds(model);
        const auto center=(bounds.minimum+bounds.maximum)*.5f;
        const auto point=[&](glm::vec3 p) { return pose.body.center+pose.body.rotation*(p-center); };
        const auto key=item.prototype()+"\n"+itemModelGeometryKey(model);
        auto found=shellCache_.find(key);
        if (found==shellCache_.end()) {
            const auto shell=model.parts.empty() ? columnShell(*config) : buildItemModel(model);
            std::vector<Triangle> triangles;
            for (const auto& draw:shell.draws) {
                const auto& primitive=shell.primitives.at(draw.primitive);
                const auto tint=primitive.material<0 ? glm::vec4(1) : shell.materials.at(std::size_t(primitive.material)).baseColor;
                const auto normalMatrix=glm::inverseTranspose(glm::mat3(draw.transform));
                const auto vertex=[&](std::uint32_t index) {
                    const auto& source=primitive.vertices.at(index);
                    auto color=source.color*tint; color.a=.8f;
                    return Vertex{glm::vec3(draw.transform*glm::vec4(source.position,1)),glm::normalize(normalMatrix*source.normal),color};
                };
                for (std::size_t index=0;index+2<primitive.indices.size();index+=3)
                    triangles.push_back({vertex(primitive.indices[index]),vertex(primitive.indices[index+1]),vertex(primitive.indices[index+2]),0});
            }
            found=shellCache_.emplace(key,std::move(triangles)).first;
        }
        for (const auto& triangle:found->second) {
            const auto transform=[&](Vertex vertex) { vertex.position=point(vertex.position); vertex.normal=pose.body.rotation*vertex.normal; return vertex; };
            append(transform(triangle.a),transform(triangle.b),transform(triangle.c));
        }
        activeContents.insert(pose.entry.id);
        auto& contents=contentsCache_[pose.entry.id];
        if (contents.shape!=key || contents.fillLitres!=item.liquidFillLitres() || contents.rotation!=pose.body.rotation) {
            contents.shape=key; contents.fillLitres=item.liquidFillLitres(); contents.rotation=pose.body.rotation;
            contents.geometry=liquidGeometry(*config,contents.fillLitres,contents.rotation);
        }
        for (const auto& triangle:contents.geometry.triangles) {
            const auto normal=pose.body.rotation*triangle.normal;
            for (const auto local:{triangle.a,triangle.b,triangle.c})
                opaque_.push_back({point(local),normal,glm::vec4(liquidColor,1)});
        }
    }
    for (auto it=contentsCache_.begin();it!=contentsCache_.end();)
        if (!activeContents.count(it->first)) it=contentsCache_.erase(it); else ++it;
    for (const auto& drop:drops) {
        if (!frustum.intersects(drop.center-glm::vec3(drop.radius),drop.center+glm::vec3(drop.radius))) continue;
        const auto vertex=[&](int longitude,int latitude) {
            const float azimuth=2*pi*float(longitude)/12,elevation=pi*float(latitude)/8-pi*.5f;
            const glm::vec3 normal(std::cos(elevation)*std::cos(azimuth),std::sin(elevation),std::cos(elevation)*std::sin(azimuth));
            return Vertex{drop.center+normal*drop.radius,normal,glm::vec4(liquidColor,.3f)};
        };
        for (int latitude=0;latitude<8;++latitude) for (int longitude=0;longitude<12;++longitude) {
            const auto a=vertex(longitude,latitude),b=vertex(longitude+1,latitude),
                c=vertex(longitude+1,latitude+1),d=vertex(longitude,latitude+1);
            if (latitude>0) append(a,d,b);
            if (latitude<7) append(b,d,c);
        }
    }
    for (const auto& stain:stains) {
        if (stain.radius<=0 || stain.opacity<=0 || !frustum.intersects(stain.point-glm::vec3(stain.radius),stain.point+glm::vec3(stain.radius))) continue;
        const auto normal=glm::normalize(stain.normal);
        const auto tangent=glm::normalize(glm::cross(normal,std::abs(normal.y)>.9f ? glm::vec3(1,0,0) : glm::vec3(0,1,0)));
        const auto bitangent=glm::cross(normal,tangent);
        const auto center=stain.point+normal*.006f;
        const auto vertex=[&](int index) {
            const float angle=2*pi*float(index%24)/24;
            const float radius=stain.radius*(.87f+.08f*std::sin(3*angle+.7f)+.05f*std::cos(7*angle));
            return Vertex{center+radius*(tangent*std::cos(angle)+bitangent*std::sin(angle)),normal,glm::vec4(liquidColor,stain.opacity)};
        };
        for (int index=0;index<24;++index)
            append({center,normal,glm::vec4(liquidColor,stain.opacity)},vertex(index),vertex(index+1));
    }
    if (triangles_.empty() && opaque_.empty()) return;
    std::sort(triangles_.begin(),triangles_.end(),[](const auto& a,const auto& b) { return a.distance>b.distance; });
    scratch_.reserve(triangles_.size()*3);
    for (const auto& triangle:triangles_) { scratch_.push_back(triangle.a); scratch_.push_back(triangle.b); scratch_.push_back(triangle.c); }
    const LiquidDrawState state;
    glUseProgram(program_);
    const auto projection=sceneProjection(camera,aspect),view=camera.view();
    const glm::mat4 identity(1);
    const glm::mat3 normalIdentity(1);
    glUniformMatrix4fv(uniforms_.projectionLocation_,1,GL_FALSE,glm::value_ptr(projection));
    glUniformMatrix4fv(uniforms_.viewLocation_,1,GL_FALSE,glm::value_ptr(view));
    glUniformMatrix4fv(uniforms_.modelLocation_,1,GL_FALSE,glm::value_ptr(identity));
    glUniformMatrix3fv(uniforms_.normalLocation_,1,GL_FALSE,glm::value_ptr(normalIdentity));
    glUniform3fv(uniforms_.eyeLocation_,1,glm::value_ptr(camera.position()));
    glUniform4f(uniforms_.colorLocation_,1,1,1,1);
    glUniform1i(uniforms_.hasTextureLocation_,GL_FALSE);
    glUniform1i(uniforms_.unlitLocation_,GL_FALSE);
    glUniform1i(uniforms_.alphaLocation_,2);
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,vertices_);
    if (!opaque_.empty()) {
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(opaque_.size()*sizeof(Vertex)),opaque_.data(),GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES,0,GLsizei(opaque_.size()));
    }
    glDepthMask(GL_FALSE); glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
    if (!scratch_.empty()) {
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(scratch_.size()*sizeof(Vertex)),scratch_.data(),GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES,0,GLsizei(scratch_.size()));
    }
}
} // namespace viewer
