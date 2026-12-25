#pragma once
#include "ffmpeg.hpp"
#include <deque>
#include <functional>
#include <memory>

namespace viewer::replay {
struct Format {
    int width, height, fps;
    std::string dimensions() const { return std::to_string(width)+"x"+std::to_string(height); }
};
struct Packet {
    std::shared_ptr<const Bytes> bytes;
    bool key = false;
};

// FFmpeg emits Annex B with access unit delimiters before each picture.
// Pipe reads can split any start code, even across three or four reads.
class Pictures {
public:
    using Sink = std::function<void(Packet)>;
    explicit Pictures(Sink sink) : sink_(std::move(sink)) {}
    void feed(const unsigned char* data, std::size_t count);
    void finish();
private:
    void emit();
    Sink sink_;
    Bytes picture_;
    std::size_t scan_ = 0;
    bool delimiter_ = false, slices_ = false, key_ = false, parameters_ = false;
};

class Encoder {
public:
    explicit Encoder(Format format);
    ~Encoder();
    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;
    // The writer repeats the previous image for missed sample times.
    bool submit(Bytes& pixels, int missing, bool wait);
    std::deque<Packet> collect();
    void close();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer::replay
