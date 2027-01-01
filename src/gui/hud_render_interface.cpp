#include "ui_gl_state.hpp"
#include "hud_render_interface.hpp"
#include "hud_recording.hpp"
#include "minimap_road_renderer.hpp"
#include "minimap_roads.hpp"
#include "map_view.hpp"
#include "model.hpp"
#include "shader_program.hpp"
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Vertex.h>
#include <RmlUi/Core/Matrix4.h>
#include <cstddef>
#include <iostream>
#include <memory>
#include <array>
#include <algorithm>
#include <cmath>
#include <stb_image.h>

namespace viewer {
HudGeometry::~HudGeometry() {
    glDeleteBuffers(1, &indexBuffer);
    glDeleteBuffers(1, &vertexBuffer);
    glDeleteVertexArrays(1, &vao);
}
HudTexture::~HudTexture() { glDeleteTextures(1, &id); }

using GeometryHandle = std::shared_ptr<HudGeometry>;

HudRenderInterface::HudRenderInterface(const std::filesystem::path& directory) {
    UiGlState restore;
    program_ = createShaderProgram(directory / "hud.vert", directory / "hud.frag");
    viewportLocation_ = glGetUniformLocation(program_, "uViewport");
    translationLocation_ = glGetUniformLocation(program_, "uTranslation");
    transformLocation_ = glGetUniformLocation(program_, "uTransform");
    texturedLocation_ = glGetUniformLocation(program_, "uTextured");
    minimapLocation_ = glGetUniformLocation(program_, "uMinimap");
    minimapSizeLocation_ = glGetUniformLocation(program_, "uMinimapSize");
    minimapOriginLocation_ = glGetUniformLocation(program_, "uMinimapOrigin");
    minimapXLocation_ = glGetUniformLocation(program_, "uMinimapX");
    minimapYLocation_ = glGetUniformLocation(program_, "uMinimapY");
    roadsLocation_ = glGetUniformLocation(program_, "uMinimapRoads");
    centerLocation_ = glGetUniformLocation(program_, "uMinimapCenter");
    spanLocation_ = glGetUniformLocation(program_, "uMinimapSpan");
    roadOverlayLocation_ = glGetUniformLocation(program_, "uMinimapRoadOverlay");
    mapContrastLocation_ = glGetUniformLocation(program_, "uMapContrast");
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "uTexture"), 0);
    glGenSamplers(1, &minimapSampler_);
    glSamplerParameteri(minimapSampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(minimapSampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(minimapSampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(minimapSampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

HudRenderInterface::~HudRenderInterface() {
    if (minimapQuad_) ReleaseGeometry(minimapQuad_);
    glDeleteSamplers(1, &minimapSampler_);
    glDeleteProgram(program_);
}
void HudRenderInterface::renderExternal(const std::function<void()>& draw) { UiGlState restore; draw(); }

void HudRenderInterface::setMinimap(const MinimapSource& source, GLuint texture) {
    mapData_.reset();
    minimap_ = source;
    minimapTexture_ = texture;
}
void HudRenderInterface::setMinimapRoads(const Model& model) {
    UiGlState restore;
    auto roads = prepareMinimapRoads(model);
    roads_ = std::make_unique<MinimapRoadRenderer>(roads);
    // Both map views borrow the terrain texture. Keep one independent copy
    // of its source and reuse the exact triangles uploaded to the road VBO.
    auto data = std::make_shared<HudMapData>();
    data->uvFromWorld = minimap_.uvFromWorld;
    data->roads = std::move(roads.vertices);
    if (std::size_t(minimap_.texture) < model.textures.size()) {
        const auto image = std::size_t(model.textures[minimap_.texture].image);
        if (image < model.images.size()) data->satellite = std::make_shared<ImageData>(model.images[image]);
    }
    mapData_ = std::move(data);
    roadSize_ = {};
}
void HudRenderInterface::clearMinimap() {
    minimap_ = {};
    minimapTexture_ = 0;
    roads_.reset();
    mapData_.reset();
    roadSize_ = {};
}

void HudRenderInterface::drawSatelliteImage(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 origin,
                                            glm::vec2 x, glm::vec2 y, float contrast) {
    if (!minimapTexture_ || size.x <= 0 || size.y <= 0) return;
    if (!minimapQuad_) {
        const std::array<Rml::Vertex, 4> vertices{{
            {{0, 0}, {255, 255, 255, 255}, {0, 0}}, {{1, 0}, {255, 255, 255, 255}, {1, 0}},
            {{1, 1}, {255, 255, 255, 255}, {1, 1}}, {{0, 1}, {255, 255, 255, 255}, {0, 1}}}};
        const std::array<int, 6> indices{{0, 1, 2, 0, 2, 3}};
        minimapQuad_ = CompileGeometry({vertices.data(), vertices.size()}, {indices.data(), indices.size()});
    }
    glUniform1i(minimapLocation_, 1);
    glUniform2f(minimapSizeLocation_, size.x, size.y);
    glUniform2f(minimapOriginLocation_, origin.x, origin.y);
    glUniform2f(minimapXLocation_, x.x, x.y);
    glUniform2f(minimapYLocation_, y.x, y.y);
    glUniform1f(mapContrastLocation_, contrast);
    glBindSampler(0, minimapSampler_);
    RenderGeometry(minimapQuad_, offset, minimapTexture_);
    glBindSampler(0, 0);
    glUniform1i(minimapLocation_, 0);
}

void HudRenderInterface::drawSatelliteMap(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 origin, glm::vec2 extent) {
    if (!minimapTexture_ || size.x <= 0 || size.y <= 0) return;
    if (recording_) recordMap(false, offset, size, origin, extent);
    drawSatelliteImage(offset, size, origin, {extent.x, 0}, {0, extent.y}, 1.f);
}

void HudRenderInterface::drawMinimap(Rml::Vector2f offset, Rml::Vector2f size, bool cacheRoads) {
    if (!minimapTexture_ || size.x <= 0 || size.y <= 0) return;
    drawMinimapAt(offset, size, minimapPosition_, cacheRoads, nullptr);
    if (recording_) recordMap(true, offset, size, minimapPosition_, {}, cacheRoads);
}

void HudRenderInterface::drawMinimapAt(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 position,
                                       bool cacheRoads, const glm::vec2* recordedCenter) {
    // Top of the control is north (-Z). World coverage is independent of HUD
    // resolution; only uniforms change as the player moves.
    constexpr double spanMeters = minimapSpanMeters;
    const auto x = glm::vec2(minimap_.uvFromWorld * glm::dvec3(spanMeters, 0, 0));
    const auto y = glm::vec2(minimap_.uvFromWorld * glm::dvec3(0, spanMeters, 0));
    const auto center = glm::vec2(minimap_.uvFromWorld * glm::dvec3(position, 1));
    drawSatelliteImage(offset, size, center - (x + y) * .5f, x, y, 1.15f);
    if (roads_) {
        // Keep a margin around the north-up road image. Satellite imagery
        // and markers still use the exact current position on every frame.
        const float scale = cacheRoads ? 1.25f : 1.f;
        const glm::ivec2 targetSize{int(std::ceil(size.x * scale)), int(std::ceil(size.y * scale))};
        const auto delta = glm::abs(position - roadCenter_);
        const bool moved = recordedCenter ? *recordedCenter != roadCenter_ :
                                           std::max(delta.x,delta.y) > spanMeters * .1f;
        if (!cacheRoads || targetSize != roadSize_ || moved) {
            roadCenter_ = recordedCenter ? *recordedCenter : position;
            roadSize_ = cacheRoads ? targetSize : glm::ivec2(0);
            glUniform1i(roadsLocation_, 1);
            glUniform2f(centerLocation_, roadCenter_.x, roadCenter_.y);
            glUniform1f(spanLocation_, float(spanMeters) * scale);
            glUniform2f(viewportLocation_, float(targetSize.x), float(targetSize.y));
            glUniform2f(minimapSizeLocation_, float(targetSize.x), float(targetSize.y));
            glUniform2f(translationLocation_, 0, 0);
            roadOverlay_ = roads_->render(roadCenter_, float(spanMeters) * scale, targetSize);
            if (roadOverlay_) {
                glBindTexture(GL_TEXTURE_2D, roadOverlay_);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, cacheRoads ? GL_LINEAR : GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, cacheRoads ? GL_LINEAR : GL_NEAREST);
            }
            glUniform1i(roadsLocation_, 0);
            glUniform2f(viewportLocation_, float(width_), float(height_));
            glUniform2f(minimapSizeLocation_, size.x, size.y);
        }
        if (roadOverlay_) {
            const auto origin = (position - roadCenter_) / (float(spanMeters) * scale) + .5f * (1.f - 1.f/scale);
            glUniform2f(minimapOriginLocation_, origin.x, origin.y);
            glUniform2f(minimapXLocation_, 1.f/scale, 0);
            glUniform2f(minimapYLocation_, 0, 1.f/scale);
            glUniform1i(minimapLocation_, 1);
            glUniform1i(roadOverlayLocation_, 1);
            RenderGeometry(minimapQuad_, offset, roadOverlay_);
            glUniform1i(roadOverlayLocation_, 0);
            glUniform1i(minimapLocation_, 0);
        }
    }
}

void HudRenderInterface::setup(int width, int height) {
    clipping_ = false;
    if (recording_) {
        recording_->width = width;
        recording_->height = height;
        recording_->draws.reserve(96);
    }
    width_ = width;
    height_ = height;
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glDisable(GL_SCISSOR_TEST);
    glEnable(GL_MULTISAMPLE);
    glDisable(GL_SAMPLE_COVERAGE); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); glDisable(GL_SAMPLE_MASK);
    glEnable(GL_BLEND);
    // RmlUi vertex colours and font atlases both use premultiplied alpha.
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glBindSampler(0, 0);
    glUseProgram(program_);
    glUniform2f(viewportLocation_, float(width), float(height));
    SetTransform(nullptr);
    glUniform1i(minimapLocation_, 0);
    glUniform1i(roadsLocation_, 0);
    glUniform1i(roadOverlayLocation_, 0);
}

void HudRenderInterface::recordMap(bool mini, Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 origin,
                                   glm::vec2 extent, bool cachedRoads) {
    recording_->mapData = mapData_;
    recording_->draws.push_back({{}, {}, {offset.x,offset.y}, clipping_ ? clip_ : std::array<int,4>{0,0,-1,0},
                                 recording_->transforms.size()-1, recording_->maps.size(), {}});
    recording_->maps.push_back({mini, {size.x,size.y}, origin, extent, cachedRoads, roadCenter_});
}

void HudRenderInterface::replay(const HudRecording& state, HudBackdrop* backdrop) {
    UiGlState restore;
    const auto liveWidth = width_, liveHeight = height_;
    setup(state.width, state.height);
    if (backdrop && state.backdrop.opacity) {
        backdrop->replay(state.backdrop, width_, height_);
        glUseProgram(program_);
    }
    for (const auto& draw : state.draws) {
        if (draw.clip[2] < 0) glDisable(GL_SCISSOR_TEST);
        else {
            glEnable(GL_SCISSOR_TEST);
            glScissor(draw.clip[0], draw.clip[1], draw.clip[2], draw.clip[3]);
        }
        glUniformMatrix4fv(transformLocation_, 1, GL_FALSE, state.transforms[draw.transform].data());
        const Rml::Vector2f offset{draw.translation.x, draw.translation.y};
        if (draw.geometry) {
            glUniform2f(translationLocation_, offset.x, offset.y);
            glUniform1i(texturedLocation_, draw.texture ? 1 : 0);
            glBindTexture(GL_TEXTURE_2D, draw.texture ? draw.texture->id : 0);
            glBindVertexArray(draw.geometry->vao);
            glDrawElements(GL_TRIANGLES, draw.geometry->count, GL_UNSIGNED_INT, nullptr);
        } else {
            const auto& map = state.maps[draw.map];
            const Rml::Vector2f size{map.size.x, map.size.y};
            if (map.minimap) {
                drawMinimapAt(offset, size, map.origin, map.cachedRoads, &map.roadCenter);
            } else drawSatelliteMap(offset, size, map.origin, map.extent);
        }
    }
    width_ = liveWidth;
    height_ = liveHeight;
}

void HudRenderInterface::render(Rml::Context& context, int width, int height, const std::function<void()>& afterLayout,
                                const std::function<void()>& underlay) {
    UiGlState restore;
    setup(width, height);
    context.Update();
    // Hit testing needs current layout. Keep interaction-triggered geometry
    // updates inside the same GL state guard as normal RmlUi rendering.
    if (afterLayout) { afterLayout(); context.Update(); }
    if (underlay) renderExternal(underlay);
    context.Render();
}

Rml::CompiledGeometryHandle HudRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                               Rml::Span<const int> indices) {
    auto geometry = std::make_shared<HudGeometry>();
    geometry->vertices.reserve(vertices.size());
    for (const auto& v : vertices)
        geometry->vertices.push_back({{v.position.x,v.position.y}, {v.tex_coord.x,v.tex_coord.y},
                                      {v.colour.red,v.colour.green,v.colour.blue,v.colour.alpha}});
    geometry->indices.assign(indices.begin(),indices.end());
    geometry->count = static_cast<GLsizei>(indices.size());
    glGenVertexArrays(1, &geometry->vao);
    glGenBuffers(1, &geometry->vertexBuffer);
    glGenBuffers(1, &geometry->indexBuffer);
    glBindVertexArray(geometry->vao);
    glBindBuffer(GL_ARRAY_BUFFER, geometry->vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Rml::Vertex), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, geometry->indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(int), indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Rml::Vertex), reinterpret_cast<void*>(offsetof(Rml::Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Rml::Vertex), reinterpret_cast<void*>(offsetof(Rml::Vertex, colour)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Rml::Vertex), reinterpret_cast<void*>(offsetof(Rml::Vertex, tex_coord)));
    return reinterpret_cast<Rml::CompiledGeometryHandle>(new GeometryHandle(std::move(geometry)));
}

void HudRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
                                      Rml::TextureHandle texture) {
    const auto& retained = *reinterpret_cast<const GeometryHandle*>(handle);
    const auto& geometry = *retained;
    // Satellite and road passes use borrowed, mutable textures. Their source
    // coordinates are recorded by drawMinimap/drawSatelliteMap instead.
    if (recording_ && handle != minimapQuad_) {
        const auto image = textures_.find(static_cast<GLuint>(texture));
        auto owned = image == textures_.end() ? nullptr : image->second;
        recording_->draws.push_back({retained, owned,
            {translation.x, translation.y}, clipping_ ? clip_ : std::array<int,4>{0,0,-1,0},
            recording_->transforms.size()-1, 0, owned ? owned->image : nullptr});
    }
    glUniform2f(translationLocation_, translation.x, translation.y);
    glUniform1i(texturedLocation_, texture ? 1 : 0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
    glBindVertexArray(geometry.vao);
    glDrawElements(GL_TRIANGLES, geometry.count, GL_UNSIGNED_INT, nullptr);
}

void HudRenderInterface::SetTransform(const Rml::Matrix4f* transform) {
    const auto matrix = transform ? Rml::ColumnMajorMatrix4f(*transform) : Rml::ColumnMajorMatrix4f::Identity();
    if (recording_) {
        auto& transformState = recording_->transforms.emplace_back();
        std::copy_n(matrix.data(), 16, transformState.begin());
    }
    glUniformMatrix4fv(transformLocation_,1,GL_FALSE,matrix.data());
}

void HudRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle handle) {
    delete reinterpret_cast<GeometryHandle*>(handle);
}

Rml::TextureHandle HudRenderInterface::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) {
    dimensions = {};
    constexpr std::string_view previewScheme = "item-preview://";
    if (source.compare(0,previewScheme.size(),previewScheme) == 0) {
        const auto* image = previewImage_ ? previewImage_(source.substr(previewScheme.size())) : nullptr;
        if (!image) return 0;
        auto pixels = image->rgba;
        for (std::size_t i = 0; i < pixels.size(); i += 4)
            for (int channel = 0; channel < 3; ++channel) pixels[i+channel] = (pixels[i+channel]*pixels[i+3]+127)/255;
        dimensions = {image->width,image->height};
        return GenerateTexture({pixels.data(),pixels.size()},dimensions);
    }
    int width = 0, height = 0, channels = 0;
    if (!stbi_info(source.c_str(), &width, &height, &channels) ||
        width < 1 || height < 1 || width > 4096 || height > 4096) {
        std::cerr << "Cannot read HUD image: " << source << '\n';
        return 0;
    }
    const std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load(source.c_str(), &width, &height, &channels, 4), stbi_image_free);
    if (!pixels) {
        std::cerr << "Cannot decode HUD image: " << source << '\n';
        return 0;
    }
    const auto size = static_cast<std::size_t>(width) * height * 4;
    // Disk PNGs use straight alpha. Font atlases already arrive premultiplied
    // through GenerateTexture, so apply this conversion only to file images.
    for (std::size_t i = 0; i < size; i += 4)
        for (std::size_t channel = 0; channel < 3; ++channel)
            pixels.get()[i + channel] = static_cast<unsigned char>((pixels.get()[i + channel] * pixels.get()[i + 3] + 127) / 255);
    dimensions = {width, height};
    return GenerateTexture({pixels.get(), size}, dimensions);
}

namespace {
void retainPixels(HudTexture& texture, Rml::Span<const Rml::byte> pixels, Rml::Vector2i dimensions) {
    // Keep an old revision immutable until every recording referencing it
    // expires. Unrecorded video updates can reuse the same allocation.
    auto& image = texture.image;
    if (!image || image.use_count() > 1) image = std::make_shared<ImageData>();
    image->width = dimensions.x;
    image->height = dimensions.y;
    image->rgba.assign(pixels.begin(),pixels.end());
}

void prepareTextureUpload(GLuint texture) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
}
}

void HudRenderInterface::updateTexture(Rml::TextureHandle texture, Rml::Span<const Rml::byte> pixels, Rml::Vector2i dimensions) {
    retainPixels(*textures_.at(static_cast<GLuint>(texture)),pixels,dimensions);
    prepareTextureUpload(static_cast<GLuint>(texture));
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, dimensions.x, dimensions.y, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}

Rml::TextureHandle HudRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> pixels, Rml::Vector2i dimensions) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    prepareTextureUpload(texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, dimensions.x, dimensions.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    auto retained = std::make_shared<HudTexture>();
    retained->id = texture;
    retainPixels(*retained,pixels,dimensions);
    textures_.emplace(texture, std::move(retained));
    return texture;
}

void HudRenderInterface::ReleaseTexture(Rml::TextureHandle texture) {
    textures_.erase(static_cast<GLuint>(texture));
}

void HudRenderInterface::EnableScissorRegion(bool enable) {
    clipping_ = enable;
    if (enable) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
}

void HudRenderInterface::SetScissorRegion(Rml::Rectanglei region) {
    clip_ = {region.Left(), height_ - region.Bottom(), region.Width(), region.Height()};
    glScissor(region.Left(), height_ - region.Bottom(), region.Width(), region.Height());
}
} // namespace viewer
