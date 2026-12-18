#include "window_save.hpp"
#include "file_fingerprint.hpp"
#include "window_layer.hpp"
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace viewer {
namespace {
constexpr auto version="gdll-windows-1";

std::vector<WindowState> read(const std::filesystem::path& path,const WindowLayer& layer,
                              const std::string& fingerprint) {
    std::ifstream input(path);
    std::string format, map;
    std::size_t count;
    if (!(input>>format>>map>>count) || format!=version || map!=fingerprint || count>layer.size()*2)
        throw std::runtime_error("Invalid window save or different map: "+path.u8string());
    std::unordered_set<std::uint32_t> seen;
    std::vector<WindowState> records;
    for (std::size_t i=0;i<count;++i) {
        WindowState state;
        unsigned u,v;
        if (!(input>>state.id>>state.angle>>state.breakAngle>>u>>v>>state.outward) ||
            u>255 || v>255 || !layer.present(state.id) || !seen.insert(state.id).second)
            throw std::runtime_error("Invalid window record: "+path.u8string());
        state.u=static_cast<std::uint8_t>(u);
        state.v=static_cast<std::uint8_t>(v);
        if (!state.valid()) throw std::runtime_error("Invalid window state: "+path.u8string());
        records.push_back(state);
    }
    input>>std::ws;
    if (input.bad() || !input.eof()) throw std::runtime_error("Invalid window save length: "+path.u8string());
    return records;
}
} // namespace

WindowSave::WindowSave(WindowLayer* layer,const std::filesystem::path& path,const std::filesystem::path& map)
    : layer_(layer),path_(path) {
    if (path_.empty()) return;
    if (!layer_) throw std::runtime_error("This map has no interactive windows to save");
    fingerprint_=fileSha256(map);
    if (std::filesystem::exists(path_)) {
        const auto records=read(path_,*layer_,fingerprint_);
        for (auto state:records) layer_->apply(state);
    }
    saved_=layer_->revision();
}

void WindowSave::update(double realSeconds) {
    if (path_.empty() || realSeconds<nextSave_) return;
    flush();
    nextSave_=realSeconds+5;
}

void WindowSave::flush() {
    if (path_.empty() || saved_==layer_->revision()) return;
    if (path_.has_parent_path()) std::filesystem::create_directories(path_.parent_path());
    const auto temp=std::filesystem::path(path_.u8string()+".tmp");
    std::vector<WindowState> records;
    for (const auto& change:layer_->changes()) {
        const auto state=layer_->state(change.second);
        if (state.broken() || state.angle) records.push_back(state);
    }
    std::ofstream out(temp,std::ios::trunc);
    out<<version<<' '<<fingerprint_<<' '<<records.size()<<'\n';
    for (auto s:records)
        out<<s.id<<' '<<s.angle<<' '<<s.breakAngle<<' '<<unsigned(s.u)<<' '<<unsigned(s.v)<<' '<<s.outward<<'\n';
    out.close();
    if (!out) throw std::runtime_error("Cannot write window save: "+temp.u8string());
    read(temp,*layer_,fingerprint_);
    std::filesystem::rename(temp,path_);
    saved_=layer_->revision();
}
} // namespace viewer
