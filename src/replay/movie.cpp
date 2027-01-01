#include "movie.hpp"
#include "ffmpeg.hpp"
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

namespace viewer::replay {
namespace {
struct CloseOutput {
    void operator()(AVFormatContext* context) const {
        if (context->pb) avio_closep(&context->pb);
        avformat_free_context(context);
    }
};

// One video track per file. Negative timestamps put the decoding lead-in
// in the MP4 edit list without re-encoding or displaying those pictures.
class Movie {
public:
    Movie(const std::filesystem::path& path, int fps, std::size_t skip = 0)
        : timeBase_{1,fps}, next_(-static_cast<int64_t>(skip)) {
        const auto filename = path.u8string();
        AVFormatContext* context = nullptr;
        checkAv(avformat_alloc_output_context2(&context,nullptr,nullptr,filename.c_str()),"Create movie");
        output_.reset(context);
        context->avoid_negative_ts = AVFMT_AVOID_NEG_TS_DISABLED;
        checkAv(av_opt_set_int(context->priv_data,"use_editlist",1,0),"Enable movie edit list");
        checkAv(av_opt_set_int(context->priv_data,"movie_timescale",fps*1000,0),"Set movie time base");
        checkAv(avio_open(&context->pb,filename.c_str(),AVIO_FLAG_WRITE),"Open replay file");
    }
    void write(const Packet& packet) {
        if (!stream_) {
            stream_ = avformat_new_stream(output_.get(),nullptr);
            if (!stream_) throw std::bad_alloc();
            checkAv(avcodec_parameters_copy(stream_->codecpar,packet.parameters.get()),"Set movie codec");
            stream_->time_base = timeBase_;
            stream_->avg_frame_rate = av_inv_q(timeBase_);
            checkAv(avformat_write_header(output_.get(),nullptr),"Write movie header");
        }
        // Clone the reference, not the payload. Live history keeps its own timestamps.
        PacketPtr copy(av_packet_clone(packet.picture.get()));
        if (!copy) throw std::bad_alloc();
        copy->stream_index = stream_->index;
        copy->pts = copy->dts = next_++;
        copy->duration = 1;
        av_packet_rescale_ts(copy.get(),timeBase_,stream_->time_base);
        checkAv(av_write_frame(output_.get(),copy.get()),"Write replay packet");
    }
    void finish() {
        if (!stream_) throw std::runtime_error("No replay frames to write");
        checkAv(av_write_trailer(output_.get()),"Finish replay file");
        checkAv(avio_closep(&output_->pb),"Close replay file");
    }
private:
    std::unique_ptr<AVFormatContext,CloseOutput> output_;
    AVStream* stream_ = nullptr;
    AVRational timeBase_;
    int64_t next_;
};

// Blend straight RGB into the same limited-range BT.709 space used by the
// capture shader. Each 2x2 block shares chroma, so weight all four samples
// by their own alpha. Fully transparent blocks leave the decoder data intact.
void composite(AVFrame& frame, const Bytes& hud) {
    if (frame.format != AV_PIX_FMT_YUV420P || hud.size() != std::size_t(frame.width*frame.height*4))
        throw std::runtime_error("Unexpected replay frame format");
    checkAv(av_frame_make_writable(&frame),"Copy decoder reference frame");
    for (int y=0;y<frame.height;y+=2) {
        auto* u = frame.data[1] + (y/2)*frame.linesize[1];
        auto* v = frame.data[2] + (y/2)*frame.linesize[2];
        for (int x=0;x<frame.width;x+=2) {
            float du = 0, dv = 0;
            for (int row=0; row<2; ++row) {
                auto* luma = frame.data[0] + (y+row)*frame.linesize[0] + x;
                const auto* pixel = hud.data() + ((y+row)*frame.width+x)*4;
                for (int col=0;col<2;++col,pixel+=4) {
                    if (!pixel[3]) continue;
                    const float alpha = pixel[3]/255.f;
                    const float light = .2126f*pixel[0] + .7152f*pixel[1] + .0722f*pixel[2];
                    const float target = 16 + (219.f/255.f)*light;
                    luma[col] = uint8_t(luma[col]+alpha*(target-luma[col])+.5f);
                    du += alpha*(128 + (224.f/255.f)*(pixel[2]-light)/1.8556f - u[x/2]);
                    dv += alpha*(128 + (224.f/255.f)*(pixel[0]-light)/1.5748f - v[x/2]);
                }
            }
            u[x/2] = uint8_t(u[x/2]+du*.25f+.5f);
            v[x/2] = uint8_t(v[x/2]+dv*.25f+.5f);
        }
    }
}

void combine(VideoEncoder& encoder, const std::vector<Packet>& video, std::size_t skip,
             const std::function<Bytes()>& nextOverlay) {
    const auto* h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!h264) throw std::runtime_error("Missing H.264 decoder");
    CodecContext decoder(avcodec_alloc_context3(h264));
    if (!decoder) throw std::bad_alloc();
    checkAv(avcodec_parameters_to_context(decoder.get(),video.front().parameters.get()),"Set replay decoder format");
    decoder->thread_count = 2;
    checkAv(avcodec_open2(decoder.get(),h264,nullptr),"Open replay decoder");
    auto frame = allocateFrame();
    std::size_t count = 0;
    for (std::size_t i=0;i<=video.size();++i) {
        checkAv(avcodec_send_packet(decoder.get(),i==video.size() ? nullptr : video[i].picture.get()),
                "Submit replay packet");
        for (;;) {
            const auto result = avcodec_receive_frame(decoder.get(),frame.get());
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) break;
            checkAv(result,"Decode replay frame");
            if (count >= video.size()) throw std::runtime_error("Unexpected extra replay frame");
            if (count++ < skip) continue;
            composite(*frame,nextOverlay());
            encoder.encode(frame.get());
        }
    }
    if (count != video.size()) throw std::runtime_error("Incomplete replay decode");
}
} // namespace

void writeMovie(const std::filesystem::path& directory, Mode mode, Format format,
                const std::vector<Packet>& video, std::size_t skip, const std::function<Bytes()>& nextOverlay) {
    if (video.size() <= skip) throw std::runtime_error("Empty replay");
    if (mode != Mode::Combined) {
        Movie game(directory/"gameplay.mp4",format.fps,skip);
        for (const auto& packet : video) game.write(packet);
        game.finish();
        if (mode != Mode::Layers) return;
    }
    const bool layer = mode == Mode::Layers;
    Movie movie(directory/(layer ? "hud.mov" : "replay.mp4"),format.fps);
    VideoEncoder encoder(format,layer ? VideoEncoder::Input::Layer : VideoEncoder::Input::Combined,
                         [&](const Packet& packet){ movie.write(packet); });
    if (layer) {
        for (std::size_t i=skip;i<video.size();++i) encoder.layer(nextOverlay());
    } else combine(encoder,video,skip,nextOverlay);
    encoder.finish();
    movie.finish();
}
} // namespace viewer::replay
