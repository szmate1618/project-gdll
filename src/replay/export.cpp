#include "export.hpp"
#include "hud_archive.hpp"
#include "movie.hpp"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace viewer::replay {
namespace fs = std::filesystem;
namespace {
std::string clipName() {
    const auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local,&now);
#else
    localtime_r(&now,&local);
#endif
    std::ostringstream name;
    name << "Replay-" << std::put_time(&local,"%Y%m%d-%H%M%S");
    return name.str();
}
} // namespace

Export::Export(Clip clip, Mode mode, Format format, const fs::path& shaders, fs::path directory)
    : clip_(std::move(clip)), mode_(mode), format_(format), directory_(std::move(directory)) {
    if (!clip_.frames() || (mode_ != Mode::Clean && clip_.overlays.size() != clip_.frames()))
        throw std::runtime_error("Incomplete replay snapshot");
    if (mode_ == Mode::Layers || mode_ == Mode::Combined)
        renderer_ = std::make_unique<Capture>(shaders,format,true);
    worker_ = std::thread([this] { run(); });
}

Export::~Export() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled_ = true;
        ready_.notify_one();
    }
    worker_.join();
}

int Export::progress() const {
    return renderer_ ? int(100 * next_ / clip_.overlays.size()) : 0;
}

std::string Export::update(Hud& hud, ReticleOverlay& reticle) {
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (failed_) throw std::runtime_error(result_);
            if (!result_.empty() || !renderer_ || queue_.size() >= 3) return result_;
        }
        auto sample = renderer_->poll();
        if (!sample) break;
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.push_back(std::move(sample->pixels));
        ready_.notify_one();
    }
    // Limit additional GPU work in any one live frame.
    for (int i=0; i<2 && !renderer_->full() && next_ < clip_.overlays.size(); ++i)
        renderer_->overlay(*clip_.overlays[next_++],hud,reticle);
    return {};
}

void Export::run() {
    std::string message;
    bool failed = false;
    fs::path staging;
    try {
        fs::create_directories(directory_);
        const auto base = clipName();
        fs::path final;
        for (unsigned i=0;;++i) {
            final = directory_ / (i ? base + "-" + std::to_string(i) : base);
            auto candidate = final;
            candidate += ".partial";
            if (!fs::exists(final) && fs::create_directory(candidate)) {
                staging = candidate;
                break;
            }
        }
        writeMovie(staging,mode_,format_,clip_.video,clip_.skip,[this]{ return nextOverlay(); });
        if (mode_ == Mode::Portable) writeHudArchive(staging/"hud.zst",format_,clip_.overlays);
        writeTimings(staging/"performance.csv",clip_.timings,format_.fps);
        fs::rename(staging,final);
        std::cout << "Saved replay (" << clip_.frames() << " frames): " << final << std::endl;
        message = "Saved " + final.filename().string();
    } catch (const std::exception& e) {
        failed = true;
        std::cerr << "Replay export: " << e.what() << '\n';
        message = "Replay save failed. Check disk space and the game log.";
        if (!staging.empty()) {
            std::error_code ignored;
            fs::remove_all(staging,ignored);
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    failed_ = failed;
    result_ = std::move(message);
}

Bytes Export::nextOverlay() {
    std::unique_lock<std::mutex> lock(mutex_);
    ready_.wait(lock,[&]{return cancelled_ || !queue_.empty();});
    if (cancelled_) throw std::runtime_error("Replay cancelled");
    auto data = std::move(queue_.front());
    queue_.pop_front();
    return data;
}
} // namespace viewer::replay
