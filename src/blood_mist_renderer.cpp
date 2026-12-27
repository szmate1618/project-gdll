#include "scene_depth.hpp"
#include "blood_mist_renderer.hpp"
#include "water_world.hpp"
#include "shader_program.hpp"
#include "visibility.hpp"
#include "particle_draw_state.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {


// One texture, four independent masks for mist, puddles, drag streaks and wall splashes.
std::array<std::uint8_t,128*128*4> mistTexture() {
    std::array<std::uint8_t,128*128*4> pixels{};
    const std::array<glm::vec3,7> lobes{{{-.35f,.15f,8},{.22f,.28f,10},{.4f,-.22f,12},
        {-.2f,-.32f,12},{0,0,5},{-.55f,-.15f,24},{.1f,.55f,28}}};
    for (int y=0;y<128;++y) for (int x=0;x<128;++x) {
        const glm::vec2 p((x+.5f)/64-1,(y+.5f)/64-1);
        float cloud=0;
        for (const auto& lobe : lobes) {
            const auto d=p-glm::vec2(lobe);
            cloud+=std::exp(-glm::dot(d,d)*lobe.z);
        }
        const float rim=std::max(0.0f,1-glm::dot(p,p));
        const float wisps=.78f+.22f*std::sin(17*p.x+4*std::sin(13*p.y))*std::cos(19*p.y);
        auto* pixel = &pixels[std::size_t(y*128+x)*4];
        pixel[0]=std::uint8_t(255*std::clamp(cloud*.38f*rim*rim*wisps,0.0f,1.0f));
        const float noise = .07f*std::sin(12*p.x + 5*p.y) + .045f*std::sin(24*p.y - 7*p.x)
                          + .023f*std::cos(37*p.x + 27*p.y);
        const float radius = glm::length(p);
        pixel[1] = std::uint8_t(255*glm::smoothstep(.0f,.065f,.78f + noise - radius) *
            (.78f + .2f*glm::smoothstep(.52f,.76f,radius-noise)));
        // Two broad pressure patches with intermittent thinner tracks along
        // their edges. Vary their widths independently along the drag.
        const float across = p.y + .048f*std::sin(5*p.x) + .31f*noise;
        const float broad = .36f + .075f*std::sin(6*p.x) + noise - std::abs(across + .18f);
        const float narrow = .17f + .09f*std::cos(5*p.x) - noise - std::abs(across - .34f);
        float smear = .83f*glm::smoothstep(-.06f,.12f,std::max(broad,narrow));
        for (float center : {-.71f,-.58f,-.11f,.17f,.56f,.68f}) {
            const float width = .034f + .027f*std::sin(6*p.x+21*center) + .17f*noise;
            smear = std::max(smear, .71f*glm::smoothstep(-.016f,.029f,width-std::abs(across-center)));
        }
        const float taper = glm::smoothstep(.0f,.26f,1.f-std::abs(p.x)+.1f*std::sin(27*p.y));
        pixel[2] = std::uint8_t(255*smear*taper*(.9f + .1f*std::sin(41*across+noise*6)));
        const auto q = p - glm::vec2(.02f,.16f);
        const float angle = std::atan2(q.y,q.x);
        const float rays = std::pow(std::abs(std::cos(angle*8 + 1.6f*std::sin(5*angle))), 8.f);
        const float reach = .11f + .10f*std::sin(angle*7) + .045f*std::cos(angle*13);
        float splash = glm::smoothstep(0.f,.045f,.32f + noise + reach*rays - glm::length(q));
        for (int i=0; i<5; ++i) {
            const float dx = q.x - (i-2)*.108f + .012f*std::sin(10*q.y+i);
            const float dy = .65f + .32f*std::cos(i*4.3f);
            if (q.y < 0 && q.y > -dy)
                splash = std::max(splash,1.f-glm::smoothstep(.008f,.026f,std::abs(dx)));
        }
        pixel[3] = std::uint8_t(255*splash);
    }
    for (int i=0; i<43; ++i) {
        const float angle = i*2.39996f, r = 28.f + float(i*13%25);
        const int cx = 64 + int(r*std::cos(angle)), cy = 69 + int(r*std::sin(angle));
        for (int y=-3; y<=3; ++y) for (int x=-3; x<=3; ++x)
            if (x*x+y*y <= 1 + (i*3)%8) pixels[((cy+y)*128+cx+x)*4+3]=235;
    }
    return pixels;
}
}
BloodMistRenderer::BloodMistRenderer(const std::filesystem::path& shaders) {
    const ParticleDrawState state;
    try {
        program_=createShaderProgram(shaders/"blood_mist.vert",shaders/"blood_mist.frag");
        view_=glGetUniformLocation(program_,"uView"); projection_=glGetUniformLocation(program_,"uProjection");
        textureLocation_=glGetUniformLocation(program_,"uBloodMask"); color_=glGetUniformLocation(program_,"uColor");
        glGenVertexArrays(1,&vao_); glGenBuffers(1,&instances_);
        glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,instances_);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(capacity*sizeof(Instance)),nullptr,GL_STREAM_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(Instance),nullptr);
        glVertexAttribDivisor(0,1);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(Instance),reinterpret_cast<const void*>(offsetof(Instance,rotationOpacity)));
        glVertexAttribDivisor(1,1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(Instance),reinterpret_cast<const void*>(offsetof(Instance,velocityAge)));
        glVertexAttribDivisor(2,1);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(Instance),reinterpret_cast<const void*>(offsetof(Instance,normalKind)));
        glVertexAttribDivisor(3,1);
        glGenTextures(1,&texture_); glBindTexture(GL_TEXTURE_2D,texture_);
        const auto pixels=mistTexture();
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,128,128,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    } catch (...) { release(); throw; }
}
BloodMistRenderer::~BloodMistRenderer() { release(); }
void BloodMistRenderer::release() noexcept {
    glDeleteTextures(1,&texture_); glDeleteBuffers(1,&instances_); glDeleteVertexArrays(1,&vao_);
    if (program_) glDeleteProgram(program_);
}
void BloodMistRenderer::draw(const Camera& camera, float aspect, const std::vector<BloodMistBurst>& bursts, glm::vec3 ambient,
                             const BloodParticles* particles, double seconds, const WaterWorld* water,
                             const WaterSplashes* splashes, double waterSeconds) {
    const auto view=camera.view(), projection=camera.projection(aspect);
    const Frustum frustum(projection*view);
    const auto eye=camera.position();
    std::size_t count = 0;
    const auto append = [&](glm::vec3 point, float size, glm::vec2 appearance, glm::vec4 motion,
                            glm::vec4 normalKind, glm::vec3 current) {
        if (count==capacity || !frustum.intersects(current-glm::vec3(size*2),current+glm::vec3(size*2))) return;
        scratch_[count++] = {glm::vec4(point,size),appearance,motion,normalKind,glm::dot(current-eye,current-eye)};
    };
    for (const auto& burst : bursts) {
        if (burst.age<0 || burst.age>=BloodMist::cloudSeconds) continue;
        const float width=burst.size==BloodMistSize::small ? .36f : burst.size==BloodMistSize::medium ? .70f : 1.10f;
        const float angle=float((burst.id*2654435761u)%65536)*(6.28318530718f/65536);
        const auto surface = water ? water->surface(burst.position.x,burst.position.z) : std::nullopt;
        if (surface && surface->height > burst.position.y) {
            // Suspended blood diffuses as the current carries it downstream.
            const float t = burst.age/BloodMist::cloudSeconds;
            const float size = width*(.55f+1.6f*std::sqrt(t));
            const auto center = burst.position + burst.age*glm::vec3(surface->current.x,.085f,surface->current.y);
            for (int i=0; i<3; ++i) {
                const float phase = angle + 2.0944f*i + t;
                auto p = center + size*.18f*glm::vec3(std::cos(phase),std::sin(phase*2),std::sin(phase));
                const auto local = water->surface(p.x,p.z);
                if (!local) continue;
                p.y = std::min(p.y, local->height-.04f);
                append(p,size,{phase,.55f*(1-t)},glm::vec4(0),glm::vec4(0),p);
            }
        } else if (burst.age < BloodMist::duration) {
            const float t = burst.age/BloodMist::duration;
            const float size = width*(.7f+.45f*t);
            append(burst.position,size,{angle,.85f*(1-t)*(1-t)},glm::vec4(0),glm::vec4(0),burst.position);
        }
    }
    if (splashes && water) for (const auto& splash : splashes->entries) {
        const float age = float(waterSeconds-splash.born);
        if (!splash.scale || age < 0 || age >= WaterSplashes::duration) continue;
        const auto surface = water->surface(splash.point.x,splash.point.z);
        if (!surface || std::abs(surface->height-splash.point.y) > .25f) continue;
        const float fade = 1-age/float(WaterSplashes::duration);
        const glm::vec3 start{splash.point.x,surface->height+.012f,splash.point.z};
        const glm::vec3 current{surface->current.x,0,surface->current.y};
        const auto ring = start + age*current;
        append(ring,splash.scale*(.2f+age*2.4f),{0,.62f*fade},{},{0,1,0,-2},ring);
        for (int i=0; i<12; ++i) {
            const float a = i*2.4f + float(std::fmod(splash.born,6.28));
            const float speed = (.42f+.11f*(i*7%11))*splash.scale;
            const auto velocity = current + glm::vec3(speed*std::cos(a), (1.1f+.14f*i)*splash.scale, speed*std::sin(a));
            const auto point = start + velocity*age - glm::vec3(0,4.905f*age*age,0);
            if (point.y < surface->height) continue;
            append(start,.05f*splash.scale,{0,.85f*fade},{velocity,age},{0,0,0,-1},point);
        }
    }
    if (particles) {
        for (const auto& p : particles->particles()) {
            const float age = float(seconds-p.born);
            if (p.lifetime<=0 || age<0 || age>=p.lifetime) continue;
            // Current centre is used only for sorting/culling; the GPU derives
            // every vertex from immutable launch data rather than a CPU pose.
            const auto point = p.start+p.velocity*age-glm::vec3(0,.5f*BloodParticles::gravity*age*age,0);
            const float fade = std::min(1.0f,(p.lifetime-age)*10);
            append(p.start,p.size,{p.angle,fade},glm::vec4(p.velocity,age),{0,0,0,1},point);
        }
        for (const auto& s : particles->stains()) {
            const float age = float(seconds-s.born);
            if (s.size<=0 || age<0 || age>=BloodParticles::stainDuration) continue;
            const float fade = .85f*std::min(1.0f,(BloodParticles::stainDuration-age)/3);
            append(s.point,s.size,{s.angle,fade},glm::vec4(0),glm::vec4(s.normal,2),s.point);
        }
        for (const auto& m : particles->marks()) {
            const float age = float(seconds - m.born);
            if (m.length <= 0 || age < 0 || age >= BloodParticles::markDuration) continue;
            const auto offset = m.point - eye;
            const float distance2 = glm::dot(offset,offset);
            if (distance2 >= 40*40) continue;
            const float grow = m.kind == BloodMarkKind::pool ?
                .22f + .78f*glm::smoothstep(0.f, 10.f, age) : 1.f;
            const float opacity = std::min(1.f,(BloodParticles::markDuration-age)/8.f) *
                (1.f-glm::smoothstep(35.f*35.f,40.f*40.f,distance2));
            append(m.point, m.length*grow, {m.angle,opacity},
                {m.width*grow,0,0,glm::smoothstep(5.f,70.f,age)},
                glm::vec4(m.normal,3.f + float(m.kind)),m.point);
        }
    }
    if (!count) return;
    std::sort(scratch_.begin(),scratch_.begin()+count,[](const auto& a,const auto& b) { return a.distance>b.distance; });
    const ParticleDrawState state;
    glUseProgram(program_);
    glUniformMatrix4fv(view_,1,GL_FALSE,glm::value_ptr(view));
    const auto gpuProjection = sceneProjection(camera, aspect);
    glUniformMatrix4fv(projection_,1,GL_FALSE,glm::value_ptr(gpuProjection));
    const auto color=glm::vec3(.235f,.006f,.021f)*glm::clamp(ambient,glm::vec3(.15f),glm::vec3(1));
    glUniform3fv(color_,1,glm::value_ptr(color)); glUniform1i(textureLocation_,0);
    glBindTexture(GL_TEXTURE_2D,texture_);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER,instances_);
    glBufferSubData(GL_ARRAY_BUFFER,0,GLsizeiptr(count*sizeof(Instance)),scratch_.data());
    glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,GLsizei(count));
}
} // namespace viewer
