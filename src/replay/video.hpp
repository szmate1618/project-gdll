#pragma once
#include <deque>
#include <memory>
#include <vector>

struct AVCodecParameters;
struct AVPacket;

namespace viewer::replay {
using Bytes = std::vector<unsigned char>;

struct Format {
    int width, height, fps;
};

// The encoder can close while an export still owns these compressed frames.
// Parameter sets are shared by all pictures in a recording.
struct Packet {
    std::shared_ptr<const AVPacket> picture;
    std::shared_ptr<const AVCodecParameters> parameters;
    bool key() const;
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
