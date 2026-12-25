#include "export.hpp"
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

void check(Ffmpeg& pipe) {
    if (!pipe.finish()) throw std::runtime_error("FFmpeg export failed");
}
} // namespace

Export::Export(Clip clip, Mode mode, Format format, const fs::path& shaders, fs::path directory)
    : clip_(std::move(clip)), mode_(mode), format_(format), directory_(std::move(directory)) {
    if (!clip_.frames() || (mode_ != Mode::Clean && clip_.overlays.size() != clip_.frames()))
        throw std::runtime_error("Incomplete replay snapshot");
    if (mode_ != Mode::Clean) renderer_ = std::make_unique<Capture>(shaders,format,true);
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
    return clip_.overlays.empty() ? 0 : int(100 * next_ / clip_.overlays.size());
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
        save(staging);
        fs::rename(staging,final);
        std::cout << "Saved replay (" << clip_.frames() << " frames): " << final << std::endl;
        message = "Saved " + final.filename().string();
    } catch (const std::exception& e) {
        failed = true;
        std::cerr << "Replay export: " << e.what() << '\n';
        message = "Replay save failed. Check FFmpeg and disk space.";
        if (!staging.empty()) {
            std::error_code ignored;
            fs::remove_all(staging,ignored);
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    failed_ = failed;
    result_ = std::move(message);
}

void Export::save(const fs::path& path) {
    const auto game = path / "gameplay.mp4";
    const auto source = clip_.skip ? path / "lead-in.mp4" : game;
    Ffmpeg mux({"-r", std::to_string(format_.fps), "-f","h264","-i","pipe:0","-c:v","copy",source.u8string()});
    for (const auto& packet : clip_.video) mux.write(*packet);
    check(mux);
    if (clip_.skip) {
        // Input seeking with stream copy retains the decoding keyframe in
        // the MP4 edit list but presents exactly the requested first frame.
        const auto offset = std::to_string(double(clip_.skip)/format_.fps);
        Ffmpeg cut({"-ss",offset,"-i",source.u8string(),"-c:v","copy",game.u8string()});
        check(cut);
        fs::remove(source);
    }
    if (mode_ != Mode::Clean) writeOverlay(path);
    if (mode_ == Mode::Combined) fs::remove(game);
}

void Export::writeOverlay(const fs::path& path) {
    Arguments args;
    if (mode_ == Mode::Combined) args = {"-i",(path/"gameplay.mp4").u8string()};
    args.insert(args.end(), {"-f","rawvideo","-pix_fmt","rgba","-s",format_.dimensions(),
                             "-r",std::to_string(format_.fps),"-i","pipe:0"});
    if (mode_ == Mode::Layers)
        args.insert(args.end(), {"-c:v","qtrle","-pix_fmt","argb","-g",std::to_string(format_.fps),
                                 (path/"hud.mov").u8string()});
    else
        args.insert(args.end(), {"-filter_complex_threads","2","-filter_complex",
            "[0:v][1:v]overlay=shortest=1:alpha=straight", "-c:v","libx264","-threads","3",
            "-preset","veryfast","-crf","17","-pix_fmt","yuv420p",(path/"replay.mp4").u8string()});
    Ffmpeg encode(std::move(args));
    for (std::size_t i=0;i<clip_.frames();++i) {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock,[&]{return cancelled_ || !queue_.empty();});
        if (cancelled_) throw std::runtime_error("Replay cancelled");
        auto data = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        encode.write(data);
    }
    check(encode);
}
} // namespace viewer::replay
