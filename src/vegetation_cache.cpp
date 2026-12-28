#include "vegetation_cache.hpp"
#include "ambient_occlusion.hpp"
#include "renderer.hpp"
#include "frame_stage_profile.hpp"
#include <stdexcept>

namespace viewer {
VegetationCache::~VegetationCache() {
    glDeleteRenderbuffers(1,&color_);
    glDeleteRenderbuffers(1,&depth_);
    glDeleteRenderbuffers(1,&foliage_);
    glDeleteFramebuffers(1,&framebuffer_);
}

void Renderer::setVegetationCacheDistance(int metres) {
    if (metres!=0 && metres!=10 && metres!=15 && metres!=20)
        throw std::invalid_argument("Vegetation cache distance must be 0, 10, 15 or 20 metres");
    if (metres) vegetationCache_ = std::make_unique<VegetationCache>(metres,ambientOcclusionEnabled());
    else vegetationCache_.reset();
}

void Renderer::invalidateVegetationCache() {
    if (vegetationCache_) vegetationCache_->invalidate();
}

bool Renderer::keepVegetationBounds(const VisibilityBounds& bounds) const {
    if (!vegetationStats_.active) return keepStaticBounds(bounds);
    if (!keepStaticBounds(bounds)) return false;
    return capturingVegetation_ == DistantSceneCache::distant(bounds,treeViewEye_,vegetationCache_->distance);
}

void Renderer::drawCachedVegetation(const glm::mat4& projectionView, bool reuseSelection) {
    frame_stage_profile::Timer timer(frame_stage_profile::Stage::vegetation);
    if (vegetationStats_.refreshed) {
        capturingVegetation_ = true;
        const auto before = cropStats_.drawCalls;
        {
            AmbientOcclusion::FoliagePass cards(ambientOcclusion_.get());
            if (cropsEnabled_) drawCropColumns(projectionView,nullptr);
            drawTrees(projectionView,TreePass::Camera,nullptr,reuseSelection);
        }
        drawForests(projectionView,false,cameraVisibility_.forests);
        vegetationStats_.drawCalls = cropStats_.drawCalls-before + treeStats_.drawCalls + forestStats_.drawCalls;
        forestStats_.volumes = forestStats_.drawCalls = 0;
        capturingVegetation_ = false;
        selectBasicShader();
    }
    vegetationCache_->transfer(framebuffer_,vegetationStats_.refreshed);
    liveVegetation_ = HorizontalVisibilityRange{{treeViewEye_.x,treeViewEye_.z},vegetationCache_->distance};
}

VegetationCache::Action VegetationCache::update(const glm::mat4& projectionView, glm::vec4 background,
        int width, int height, SceneDepthMode mode, double seconds, std::size_t previousTrees, bool windy) {
    if (width_!=width || height_!=height || mode_!=mode) {
        width_ = width;
        height_ = height;
        mode_ = mode;
        needsStorage_ = true;
        invalidate();
    }
    if (!stable_ || projectionView!=projectionView_ || background!=background_) {
        projectionView_ = projectionView;
        background_ = background;
        stable_ = true;
        ready_ = false;
        return Action::Live;
    }
    // Measure density on the first live frame only. After capture, the
    // renderer reports just the trees left in the foreground.
    if (!ready_ && previousTrees<2000) return Action::Live;
    const double age = seconds-capturedAt_;
    const double interval = windy ? 1./15. : 1./5.;
    if (ready_ && age>=0 && age<interval-1e-9) return Action::Reuse;
    if (needsStorage_) {
        if (!framebuffer_) {
            glGenFramebuffers(1,&framebuffer_);
            glGenRenderbuffers(1,&color_);
            glGenRenderbuffers(1,&depth_);
            if (foliageDepth_) glGenRenderbuffers(1,&foliage_);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,framebuffer_);
        glBindRenderbuffer(GL_RENDERBUFFER,color_);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color_);
        glBindRenderbuffer(GL_RENDERBUFFER,depth_);
        const auto format = mode==SceneDepthMode::Conventional24 ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT32F;
        glRenderbufferStorage(GL_RENDERBUFFER,format,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth_);
        if (foliage_) {
            glBindRenderbuffer(GL_RENDERBUFFER,foliage_);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_R32F,width,height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_RENDERBUFFER,foliage_);
        }
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete vegetation framebuffer");
        glBindRenderbuffer(GL_RENDERBUFFER,0);
        needsStorage_ = false;
    }
    ready_ = true;
    capturedAt_ = seconds;
    return Action::Capture;
}

void VegetationCache::transfer(GLuint scene, bool capture) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,capture ? scene : framebuffer_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,capture ? framebuffer_ : scene);
    glBlitFramebuffer(0,0,width_,height_,0,0,width_,height_,GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT,GL_NEAREST);
    // Restore the foliage tag with the exact depths it identifies.
    if (foliage_) {
        glReadBuffer(GL_COLOR_ATTACHMENT1);
        glDrawBuffer(GL_COLOR_ATTACHMENT1);
        glBlitFramebuffer(0,0,width_,height_,0,0,width_,height_,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER,scene);
}
} // namespace viewer
