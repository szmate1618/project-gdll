#include "hud_archive.hpp"
#include "map_view.hpp"
#include "model.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <unordered_map>
#include <zstd.h>

namespace viewer::replay {
namespace {
// One checksummed stream, with bounded scratch space even for a minute of
// changing text. Wire fields are little-endian, independent of GLM alignment.
class Stream {
    std::ofstream file_;
    std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> context_{ZSTD_createCCtx(),ZSTD_freeCCtx};
    Bytes input_ = Bytes(ZSTD_CStreamInSize()), output_ = Bytes(ZSTD_CStreamOutSize());
    std::size_t used_ = 0;

    static std::size_t check(std::size_t code) {
        if (ZSTD_isError(code)) throw std::runtime_error(ZSTD_getErrorName(code));
        return code;
    }
    void flush(ZSTD_EndDirective mode) {
        ZSTD_inBuffer in{input_.data(),used_,0};
        std::size_t left;
        do {
            ZSTD_outBuffer out{output_.data(),output_.size(),0};
            left = check(ZSTD_compressStream2(context_.get(),&out,&in,mode));
            file_.write(reinterpret_cast<const char*>(output_.data()),std::streamsize(out.pos));
        } while (in.pos < in.size || (mode == ZSTD_e_end && left));
        used_ = 0;
    }
public:
    explicit Stream(const std::filesystem::path& path) {
        file_.exceptions(std::ios::badbit | std::ios::failbit);
        file_.open(path,std::ios::binary);
        if (!context_) throw std::bad_alloc();
        check(ZSTD_CCtx_setParameter(context_.get(),ZSTD_c_compressionLevel,1));
        check(ZSTD_CCtx_setParameter(context_.get(),ZSTD_c_checksumFlag,1));
    }
    void close() {
        flush(ZSTD_e_end);
        file_.close();
    }
    void bytes(const std::uint8_t* src, std::size_t size) {
        while (size) {
            if (used_ == input_.size()) flush(ZSTD_e_continue);
            const auto part = std::min(size,input_.size()-used_);
            std::memcpy(input_.data()+used_,src,part);
            used_ += part;
            src += part;
            size -= part;
        }
    }
    void u32(std::uint32_t value) {
        if (input_.size()-used_ < 4) flush(ZSTD_e_continue);
        for (int i=0; i<4; ++i) input_[used_++] = std::uint8_t(value >> (8*i));
    }
    void count(std::size_t size) {
        if (size > UINT32_MAX) throw std::runtime_error("HUD resource exceeds archive limit");
        u32(std::uint32_t(size));
    }
    void real(float value) {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        std::uint32_t bits;
        std::memcpy(&bits,&value,sizeof(bits));
        u32(bits);
    }
    void real64(double value) {
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
        std::uint64_t bits;
        std::memcpy(&bits,&value,sizeof(bits));
        u32(std::uint32_t(bits));
        u32(std::uint32_t(bits >> 32));
    }
    void vec(glm::vec2 v) { real(v.x); real(v.y); }
};

// Each table assigns dense IDs in draw order. Only the first use of an ID
// carries its definition. The pinned clip prevents reuse of pointer keys.
template<class T> struct Resources {
    std::unordered_map<const T*,std::size_t> ids;
    bool define(Stream& out, const T* resource) {
        if (!resource) { out.u32(0); return false; }
        auto [it,first] = ids.try_emplace(resource,ids.size()+1);
        out.count(it->second);
        return first;
    }
};

struct Archive {
    Stream out;
    Resources<HudGeometry> meshes;
    Resources<ImageData> images;
    Resources<HudMapData> maps;

    explicit Archive(const std::filesystem::path& path) : out(path) {}

    void image(const ImageData* data) {
        if (!images.define(out,data)) return;
        if (data->width <= 0 || data->height <= 0 ||
            data->rgba.size() != std::size_t(data->width)*data->height*4)
            throw std::runtime_error("Invalid HUD image");
        out.u32(data->width);
        out.u32(data->height);
        out.bytes(data->rgba.data(),data->rgba.size());
    }

    void map(const HudMapData* data, const HudRecording::Map& view) {
        if (!data || !data->satellite) throw std::runtime_error("Missing replay map source");
        if (maps.define(out,data)) {
            image(data->satellite.get());
            for (int c=0; c<3; ++c)
                for (int r=0; r<3; ++r) out.real64(data->uvFromWorld[c][r]);
            out.real(float(minimapSpanMeters));
            out.count(data->roads.size());
            for (const auto& p : data->roads) out.vec(p);
        }
        out.u32(view.minimap);
        out.vec(view.size);
        out.vec(view.origin);
        out.vec(view.extent);
        out.u32(view.cachedRoads);
        out.vec(view.roadCenter);
    }

    void draw(const HudRecording& hud, const HudRecording::Draw& d) {
        out.vec(d.translation);
        for (auto v : d.clip) out.u32(std::uint32_t(v));
        out.count(d.transform);
        const auto* mesh = d.geometry.get();
        if (meshes.define(out,mesh)) {
            out.count(mesh->vertices.size());
            for (const auto& vertex : mesh->vertices) {
                out.vec(vertex.position);
                out.vec(vertex.uv);
                out.bytes(vertex.color.data(),4);
            }
            out.count(mesh->indices.size());
            for (auto index : mesh->indices) out.u32(index);
        }
        if (mesh) image(d.image.get());
        else map(hud.mapData.get(),hud.maps.at(d.map));
    }

    void frame(const Overlay& frame, std::size_t ticks) {
        out.count(ticks);
        const auto& v = frame.viewport;
        for (int value : {v.x,v.y,v.width,v.height,v.targetWidth,v.targetHeight}) out.u32(value);
        if (frame.reticle) {
            const auto& r = *frame.reticle;
            out.u32(r.mode == Camera::ViewMode::original ? 1 : r.mode == Camera::ViewMode::zoom10 ? 2 : 3);
            out.real(r.spread);
            out.vec(r.center);
        } else out.u32(0);
        const auto& hud = frame.hud;
        out.u32(hud.width);
        out.u32(hud.height);
        const auto& backdrop = hud.backdrop;
        out.count(backdrop.opacity ? backdrop.bounds.size() : 0);
        if (backdrop.opacity) {
            for (int i=0; i<3; ++i) out.real(backdrop.color[i]);
            for (std::size_t i=0; i<backdrop.bounds.size(); ++i) {
                for (int j=0; j<4; ++j) out.real(backdrop.bounds[i][j]);
                out.u32(frame.opacity[i]);
            }
        }
        out.count(hud.transforms.size());
        for (const auto& transform : hud.transforms)
            for (auto value : transform) out.real(value);
        out.count(hud.draws.size());
        for (const auto& d : hud.draws) draw(hud,d);
    }
};
} // namespace

void writeHudArchive(const std::filesystem::path& path, Format format,
                     const std::vector<std::shared_ptr<const Overlay>>& frames) {
    Archive archive(path);
    auto& out = archive.out;
    out.bytes(reinterpret_cast<const std::uint8_t*>("GDHUD001"),8);
    out.u32(format.width);
    out.u32(format.height);
    out.u32(format.fps);
    out.count(frames.size());
    for (std::size_t i=0; i<frames.size();) {
        if (!frames[i]) throw std::runtime_error("Missing replay HUD frame");
        auto end = i+1;
        while (end < frames.size() && frames[end] == frames[i]) ++end;
        archive.frame(*frames[i],end-i);
        i = end;
    }
    out.close();
}
} // namespace viewer::replay
