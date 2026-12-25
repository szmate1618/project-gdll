#pragma once
#include "opengl.hpp"

namespace viewer {
// RmlUi can compile geometry and create font atlases during Update/Render.
// Preserve bindings around the entire operation, including the first frame.
class UiGlState {
public:
    UiGlState() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &arrayTexture);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpackRowLength);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &unpackSkipPixels);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &unpackSkipRows);
        glGetIntegerv(GL_UNPACK_IMAGE_HEIGHT, &unpackImageHeight);
        glGetIntegerv(GL_UNPACK_SKIP_IMAGES, &unpackSkipImages);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
        glGetIntegerv(GL_BLEND_SRC_RGB, &sourceRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &destinationRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &sourceAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &destinationAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunction);
        glGetDoublev(GL_DEPTH_RANGE, depthRange);
        glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
        glGetIntegerv(GL_FRONT_FACE, &frontFace);
        glGetIntegerv(GL_CULL_FACE_MODE, &cullMode);
        depth = glIsEnabled(GL_DEPTH_TEST); blend = glIsEnabled(GL_BLEND);
        cull = glIsEnabled(GL_CULL_FACE); stencil = glIsEnabled(GL_STENCIL_TEST);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        multisample = glIsEnabled(GL_MULTISAMPLE);
        sampleCoverage = glIsEnabled(GL_SAMPLE_COVERAGE);
        alphaToCoverage = glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE);
        sampleMask = glIsEnabled(GL_SAMPLE_MASK);
    }
    ~UiGlState() {
        glUseProgram(program);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFramebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture); glBindTexture(GL_TEXTURE_2D_ARRAY, arrayTexture);
        glBindSampler(0, sampler);
        glActiveTexture(activeTexture);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, unpackRowLength);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpackSkipPixels);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, unpackSkipRows);
        glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, unpackImageHeight);
        glPixelStorei(GL_UNPACK_SKIP_IMAGES, unpackSkipImages);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
        glBlendFuncSeparate(sourceRgb, destinationRgb, sourceAlpha, destinationAlpha);
        glBlendEquationSeparate(equationRgb, equationAlpha);
        glDepthMask(depthWrite);
        glDepthFunc(depthFunction); glDepthRange(depthRange[0], depthRange[1]);
        glClearDepth(clearDepth);
        glFrontFace(frontFace); glCullFace(cullMode);
        enable(GL_DEPTH_TEST, depth); enable(GL_BLEND, blend);
        enable(GL_CULL_FACE, cull); enable(GL_STENCIL_TEST, stencil);
        enable(GL_SCISSOR_TEST, scissor);
        enable(GL_MULTISAMPLE, multisample); enable(GL_SAMPLE_COVERAGE, sampleCoverage);
        enable(GL_SAMPLE_ALPHA_TO_COVERAGE, alphaToCoverage); enable(GL_SAMPLE_MASK, sampleMask);
    }
private:
    static void enable(GLenum flag, GLboolean value) { if (value) glEnable(flag); else glDisable(flag); }
    GLint program{}, vao{}, arrayBuffer{}, activeTexture{}, texture{}, arrayTexture{}, sampler{};
    GLint drawFramebuffer{}, readFramebuffer{}, renderbuffer{};
    GLint unpackAlignment{}, unpackRowLength{}, unpackSkipPixels{}, unpackSkipRows{}, unpackBuffer{};
    GLint unpackImageHeight{}, unpackSkipImages{}, depthFunction{}, frontFace{}, cullMode{};
    GLdouble depthRange[2]{};
    GLdouble clearDepth{};
    GLint viewport[4]{}, scissorBox[4]{};
    GLint sourceRgb{}, destinationRgb{}, sourceAlpha{}, destinationAlpha{}, equationRgb{}, equationAlpha{};
    GLboolean depthWrite{}, depth{}, blend{}, cull{}, stencil{}, scissor{};
    GLboolean multisample{}, sampleCoverage{}, alphaToCoverage{}, sampleMask{};
};
} // namespace viewer
