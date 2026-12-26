#pragma once
#include "video.hpp"
#include <functional>
#include <stdexcept>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
}

namespace viewer::replay {
void checkAv(int status, const char* operation);

template<auto Free>
struct Release {
    template<class T> void operator()(T* object) const { Free(&object); }
};
using CodecContext = std::unique_ptr<AVCodecContext,Release<avcodec_free_context>>;
using FramePtr = std::unique_ptr<AVFrame,Release<av_frame_free>>;
using PacketPtr = std::unique_ptr<AVPacket,Release<av_packet_free>>;
FramePtr allocateFrame();
PacketPtr allocatePacket();

// Each instance belongs to one worker. Capture accepts top-down NV12 from
// the GPU. Export accepts straight RGBA for qtrle or decoded I420 for H.264.
class VideoEncoder {
public:
    enum class Input { Capture, Combined, Layer };
    using Sink = std::function<void(Packet)>;
    VideoEncoder(Format format, Input input, Sink sink);
    void capture(const Bytes& pixels);
    void layer(const Bytes& pixels);
    void encode(AVFrame* frame);
    void finish();
private:
    CodecContext codec_;
    std::shared_ptr<const AVCodecParameters> parameters_;
    FramePtr input_;
    Sink sink_;
    int64_t submitted_ = 0, received_ = 0;
};
} // namespace viewer::replay
