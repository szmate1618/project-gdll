#include "ffmpeg.hpp"
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
extern "C" {
#include <libavutil/opt.h>
}

namespace viewer::replay {
void checkAv(int status, const char* operation) {
    if (status >= 0) return;
    char error[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(status,error,sizeof(error));
    throw std::runtime_error(std::string(operation) + ": " + error);
}

FramePtr allocateFrame() {
    FramePtr frame(av_frame_alloc());
    if (!frame) throw std::bad_alloc();
    return frame;
}
PacketPtr allocatePacket() {
    PacketPtr packet(av_packet_alloc());
    if (!packet) throw std::bad_alloc();
    return packet;
}

bool Packet::key() const { return (picture->flags & AV_PKT_FLAG_KEY) != 0; }

namespace {
void setupVaapi(AVCodecContext& codec) {
    checkAv(av_hwdevice_ctx_create(&codec.hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, nullptr, nullptr, 0),
            "Create VAAPI device");
    codec.hw_frames_ctx = av_hwframe_ctx_alloc(codec.hw_device_ctx);
    if (!codec.hw_frames_ctx) throw std::bad_alloc();
    auto& pool = *reinterpret_cast<AVHWFramesContext*>(codec.hw_frames_ctx->data);
    pool.format = AV_PIX_FMT_VAAPI;
    pool.sw_format = AV_PIX_FMT_NV12;
    pool.width = codec.width;
    pool.height = codec.height;
    pool.initial_pool_size = 12;
    checkAv(av_hwframe_ctx_init(codec.hw_frames_ctx), "Create VAAPI upload pool");
}

CodecContext openEncoder(Format format, const char* name, AVPixelFormat pixelFormat) {
    const auto* encoder = avcodec_find_encoder_by_name(name);
    if (!encoder) throw std::runtime_error(std::string("Missing replay encoder ") + name);
    CodecContext ctx(avcodec_alloc_context3(encoder));
    if (!ctx) throw std::bad_alloc();
    ctx->width = format.width;
    ctx->height = format.height;
    ctx->time_base = {1, format.fps};
    ctx->framerate = {format.fps, 1};
    ctx->pix_fmt = pixelFormat;
    ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    ctx->gop_size = format.fps;
    ctx->max_b_frames = 0; // One packet in presentation order for each HUD snapshot.
    ctx->thread_count = 3;
    if (encoder->id == AV_CODEC_ID_H264) {
        ctx->bit_rate = 12000000;
        ctx->colorspace = AVCOL_SPC_BT709;
        ctx->color_range = AVCOL_RANGE_MPEG;
    }
    if (pixelFormat == AV_PIX_FMT_VAAPI) setupVaapi(*ctx);
    if (std::strcmp(name,"libopenh264")==0) ctx->profile = AV_PROFILE_H264_HIGH;
    if (std::strcmp(name,"h264_nvenc")==0)
        checkAv(av_opt_set_int(ctx->priv_data,"zerolatency",1,0),"Set NVENC latency");
    if (std::strcmp(name,"h264_mf")==0)
        checkAv(av_opt_set_int(ctx->priv_data,"hw_encoding",1,0),"Select hardware Media Foundation");
    checkAv(avcodec_open2(ctx.get(),encoder,nullptr), name);
    if (encoder->id == AV_CODEC_ID_H264 && !ctx->extradata_size)
        throw std::runtime_error(std::string(name) + " did not supply H.264 parameter sets");
    return ctx;
}

CodecContext selectEncoder(Format format, VideoEncoder::Input input) {
    if (input == VideoEncoder::Input::Layer) return openEncoder(format,"qtrle",AV_PIX_FMT_ARGB);
    // Keep hardware available for recording when a combined clip is exported.
    if (input == VideoEncoder::Input::Capture) {
        const auto tryHardware = [&](const char* name, AVPixelFormat pixels) -> CodecContext {
            try { return openEncoder(format,name,pixels); }
            catch (const std::runtime_error& e) {
                std::cerr << "Replay encoder unavailable: " << e.what() << '\n';
                return {};
            }
        };
#ifdef _WIN32
        if (auto codec = tryHardware("h264_nvenc", AV_PIX_FMT_NV12)) return codec;
        if (auto codec = tryHardware("h264_mf", AV_PIX_FMT_NV12)) return codec;
#else
        if (std::filesystem::exists("/dev/dri/renderD128"))
            if (auto codec = tryHardware("h264_vaapi", AV_PIX_FMT_VAAPI)) return codec;
        if (std::filesystem::exists("/dev/nvidia0"))
            if (auto codec = tryHardware("h264_nvenc", AV_PIX_FMT_NV12)) return codec;
#endif
    }
    return openEncoder(format,"libopenh264",AV_PIX_FMT_YUV420P);
}
} // namespace

VideoEncoder::VideoEncoder(Format format, Input input, Sink sink)
    : codec_(selectEncoder(format,input)), input_(allocateFrame()), sink_(std::move(sink)) {
    std::shared_ptr<AVCodecParameters> params(avcodec_parameters_alloc(),Release<avcodec_parameters_free>{});
    if (!params) throw std::bad_alloc();
    checkAv(avcodec_parameters_from_context(params.get(),codec_.get()),"Copy replay stream settings");
    parameters_ = std::move(params);
    if (input == Input::Capture) std::cout << "Replay encoder: " << codec_->codec->name << std::endl;
    if (input == Input::Combined || codec_->pix_fmt == AV_PIX_FMT_VAAPI) return;
    input_->format = codec_->pix_fmt;
    input_->width = format.width;
    input_->height = format.height;
    checkAv(av_frame_get_buffer(input_.get(),32),"Allocate replay input frame");
}

void VideoEncoder::capture(const Bytes& pixels) {
    const int width = codec_->width, height = codec_->height;
    if (pixels.size() != std::size_t(width*height*3/2)) throw std::runtime_error("Invalid replay NV12 size");
    const auto* uv = pixels.data() + width*height;
    if (codec_->pix_fmt == AV_PIX_FMT_VAAPI) {
        // The transfer reads directly from this queue entry, which remains
        // owned by the encoder thread until the upload has completed.
        AVFrame source{};
        source.width = width;
        source.height = height;
        source.format = AV_PIX_FMT_NV12;
        source.linesize[0] = source.linesize[1] = width;
        source.data[0] = const_cast<uint8_t*>(pixels.data());
        source.data[1] = const_cast<uint8_t*>(uv);
        av_frame_unref(input_.get());
        checkAv(av_hwframe_get_buffer(codec_->hw_frames_ctx,input_.get(),0),"Acquire VAAPI surface");
        checkAv(av_hwframe_transfer_data(input_.get(),&source,0),"Upload VAAPI frame");
    } else {
        checkAv(av_frame_make_writable(input_.get()),"Reuse replay frame");
        for (int y=0;y<height;++y)
            std::memcpy(input_->data[0]+y*input_->linesize[0],pixels.data()+y*width,width);
        for (int y=0;y<height/2;++y) {
            auto* u = input_->data[1]+y*input_->linesize[1];
            if (codec_->pix_fmt == AV_PIX_FMT_NV12) std::memcpy(u,uv+y*width,width);
            else {
                auto* v = input_->data[2]+y*input_->linesize[2];
                for (int x=0;x<width/2;++x) {
                    u[x] = uv[y*width+2*x];
                    v[x] = uv[y*width+2*x+1];
                }
            }
        }
    }
    encode(input_.get());
}

void VideoEncoder::layer(const Bytes& pixels) {
    const int width = codec_->width, height = codec_->height;
    if (pixels.size() != std::size_t(width*height*4)) throw std::runtime_error("Invalid replay RGBA size");
    checkAv(av_frame_make_writable(input_.get()),"Reuse HUD frame");
    for (int y=0;y<height;++y) {
        auto* dst = input_->data[0]+y*input_->linesize[0];
        const auto* src = pixels.data()+y*width*4;
        for (int i=0;i<width*4;i+=4) {
            dst[i]=src[i+3]; dst[i+1]=src[i]; dst[i+2]=src[i+1]; dst[i+3]=src[i+2];
        }
    }
    encode(input_.get());
}

void VideoEncoder::encode(AVFrame* frame) {
    if (frame) {
        frame->pts = submitted_++;
        // Decoded frames may carry picture decisions from the source encoder.
        frame->pict_type = AV_PICTURE_TYPE_NONE;
        frame->flags &= ~AV_FRAME_FLAG_KEY;
    }
    checkAv(avcodec_send_frame(codec_.get(),frame),"Submit replay frame");
    for (;;) {
        auto packet = allocatePacket();
        const auto result = avcodec_receive_packet(codec_.get(),packet.get());
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
        checkAv(result,"Encode replay frame");
        if (packet->pts != received_++) throw std::runtime_error("Replay encoder reordered or skipped a frame");
        sink_({std::move(packet),parameters_});
    }
}

void VideoEncoder::finish() {
    encode(nullptr);
    if (submitted_ != received_) throw std::runtime_error("Incomplete replay encoder output");
}
} // namespace viewer::replay
