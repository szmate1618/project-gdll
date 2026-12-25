#include "video.hpp"
#include <array>
#include <condition_variable>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace viewer::replay {
void Pictures::emit() {
    if (!delimiter_ || !slices_) throw std::runtime_error("Missing H.264 frame boundary");
    sink_({std::make_shared<const Bytes>(std::move(picture_)), key_ && parameters_});
    picture_.clear();
    slices_ = key_ = parameters_ = false;
}

void Pictures::feed(const unsigned char* data, std::size_t count) {
    picture_.insert(picture_.end(), data, data+count);
    while (scan_+3 < picture_.size()) {
        const auto i = scan_++;
        if (picture_[i] || picture_[i+1] || picture_[i+2] != 1) continue;
        const int type = picture_[i+3] & 31;
        if (type == 9) {
            // Some VAAPI drivers already supply their own delimiter. Multiple
            // delimiters before the first slice still describe one picture.
            if (slices_) {
                const auto start = i && !picture_[i-1] ? i-1 : i;
                Bytes tail(picture_.begin()+start, picture_.end());
                picture_.resize(start);
                emit();
                picture_ = std::move(tail);
                scan_ -= start;
            }
            delimiter_ = true;
        } else if (type == 1 || type == 5) {
            slices_ = true;
            if (type == 5) key_ = true;
        } else if (type == 7) parameters_ = true;
    }
    if (picture_.size() > 16*1024*1024) throw std::runtime_error("Invalid H.264 packet size");
}

void Pictures::finish() {
    if (!picture_.empty()) emit();
}

namespace {
Arguments encoding(Format format, const std::string& codec, bool probe) {
    Arguments args;
    const auto fps = std::to_string(format.fps);
    if (codec == "h264_vaapi") args = {"-vaapi_device", "/dev/dri/renderD128"};
    args.insert(args.end(), {"-f","rawvideo","-pix_fmt","nv12","-s",format.dimensions(),"-r",fps,"-i","pipe:0","-an"});
    if (codec == "h264_vaapi") args.insert(args.end(), {"-vf","hwupload"});
    args.insert(args.end(), {"-c:v",codec,"-b:v","12M","-g",fps,"-bf","0","-colorspace","bt709"});
    if (codec == "libx264")
        args.insert(args.end(), {"-preset","ultrafast","-tune","zerolatency","-threads","3"});
    if (probe) args.insert(args.end(), {"-frames:v","1","-f","null","-"});
    else args.insert(args.end(), {"-bsf:v","h264_metadata=aud=insert","-flush_packets","1","-f","h264","pipe:1"});
    return args;
}

Arguments selectCodec(Format format) {
    std::vector<std::string> candidates;
#ifdef _WIN32
    candidates = {"h264_nvenc", "h264_amf", "h264_qsv"};
#else
    if (std::filesystem::exists("/dev/dri/renderD128")) candidates.emplace_back("h264_vaapi");
    if (std::filesystem::exists("/dev/nvidia0")) candidates.emplace_back("h264_nvenc");
#endif
    // Compiled-in hardware encoders can be unusable on the current GPU.
    for (const auto& candidate : candidates) {
        Ffmpeg probe(encoding(format, candidate, true));
        try {
            probe.write(Bytes(format.width * format.height * 3 / 2));
            if (probe.finish()) {
                std::cout << "Replay encoder: " << candidate << '\n';
                return encoding(format, candidate, false);
            }
        } catch (const std::runtime_error&) { /* unavailable hardware */ }
    }
    std::cout << "Replay encoder: libx264 (CPU)\n";
    return encoding(format, "libx264", false);
}
} // namespace

struct Encoder::Impl {
    struct Input { Bytes pixels; int missing; };
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Input> incoming;
    std::deque<Packet> outgoing;
    bool closing = false;
    std::string error;
    std::thread worker;

    void fail(const char* message) {
        std::lock_guard<std::mutex> lock(mutex);
        if (error.empty()) error = message;
        ready.notify_all();
    }
    void receive(Ffmpeg& pipe) {
        std::array<unsigned char, 65536> buffer;
        try {
            Pictures pictures([&](Packet frame) {
                std::lock_guard<std::mutex> lock(mutex);
                outgoing.push_back(std::move(frame));
            });
            while (const auto bytes = pipe.read(buffer.data(), buffer.size()))
                pictures.feed(buffer.data(), bytes);
            pictures.finish();
        } catch (const std::exception& e) {
            fail(e.what());
            // Let any in-flight write complete before the subprocess exits.
            try { while (pipe.read(buffer.data(), buffer.size())) {} } catch (...) {}
        }
    }
    void run(Format format) {
        try {
            Ffmpeg pipe(selectCodec(format), true);
            std::thread reader([&] { receive(pipe); });
            try {
                Bytes previous;
                for (;;) {
                    std::unique_lock<std::mutex> lock(mutex);
                    ready.wait(lock, [&]{ return closing || !incoming.empty() || !error.empty(); });
                    if (incoming.empty() || !error.empty()) break;
                    auto frame = std::move(incoming.front());
                    incoming.pop_front();
                    lock.unlock();
                    ready.notify_all();
                    for (int i=0; i<frame.missing; ++i) pipe.write(previous);
                    pipe.write(frame.pixels);
                    previous = std::move(frame.pixels);
                }
            } catch (const std::exception& e) { fail(e.what()); }
            const bool ok = pipe.finish();
            reader.join();
            if (!ok) fail("FFmpeg encoder failed");
        } catch (const std::exception& e) { fail(e.what()); }
    }
};

Encoder::Encoder(Format format) : impl_(std::make_unique<Impl>()) {
    impl_->worker = std::thread([this,format]{ impl_->run(format); });
}
Encoder::~Encoder() { close(); }
void Encoder::close() {
    if (!impl_->worker.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->closing = true;
        impl_->ready.notify_one();
    }
    impl_->worker.join();
}
bool Encoder::submit(Bytes& pixels, int missing, bool wait) {
    std::unique_lock<std::mutex> lock(impl_->mutex);
    if (wait) impl_->ready.wait(lock,[&]{
        return impl_->incoming.size() < 4 || impl_->closing || !impl_->error.empty();
    });
    if (impl_->incoming.size() >= 4 || impl_->closing || !impl_->error.empty()) return false;
    impl_->incoming.push_back({std::move(pixels), missing});
    impl_->ready.notify_one();
    return true;
}
std::deque<Packet> Encoder::collect() {
    std::deque<Packet> packets;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->error.empty()) throw std::runtime_error(impl_->error);
    packets.swap(impl_->outgoing);
    return packets;
}
} // namespace viewer::replay
