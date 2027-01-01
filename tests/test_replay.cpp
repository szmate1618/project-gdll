#include "replay/history.hpp"
#include "replay/ffmpeg.hpp"
#include "replay/movie.hpp"
#include <chrono>
#include <cstring>
#include <iostream>

namespace {
using namespace viewer::replay;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void libraryExport() {
    // No GL context, graphics driver, FFmpeg executable or display required.
    // Keep the compressed stream alive beyond the lifetime of its encoder.
    constexpr Format format{160,90,30};
    std::vector<Packet> packets;
    {
        VideoEncoder encoder(format,VideoEncoder::Input::Combined,
                             [&](Packet packet){ packets.push_back(std::move(packet)); });
        auto frame = allocateFrame();
        frame->width = format.width;
        frame->height = format.height;
        frame->format = AV_PIX_FMT_YUV420P;
        checkAv(av_frame_get_buffer(frame.get(),32),"Allocate fixture");
        for (int i=0;i<42;++i) {
            checkAv(av_frame_make_writable(frame.get()),"Prepare fixture");
            for (int plane=0;plane<3;++plane)
                std::memset(frame->data[plane],plane ? 128 : 30+i,
                            frame->linesize[plane]*(format.height >> (plane!=0)));
            encoder.encode(frame.get());
        }
        encoder.finish();
    }
    require(packets.size()==42 && packets.front().key() && packets.front().parameters->extradata_size>0,
            "Incomplete CPU encoder output");
    const auto path = std::filesystem::temp_directory_path() /
        ("replay library test " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(std::filesystem::create_directory(path),"Cannot create test folder");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(path,ignored); }
    } cleanup{path};
    for (auto mode : {Mode::Clean,Mode::Combined,Mode::Layers,Mode::Portable}) {
        int draws = 0;
        writeMovie(path,mode,format,packets,9,[&]{
            ++draws;
            return Bytes(format.width*format.height*4,128);
        });
        const bool direct = mode==Mode::Clean || mode==Mode::Portable;
        require(draws==(direct ? 0 : 33),"Wrong number of HUD frames after trimming");
        require(packets[0].picture->pts==0 && packets[41].picture->pts==41,"Muxer mutated the live history");
        const auto track = direct ? "gameplay.mp4" : mode==Mode::Combined ? "replay.mp4" : "hud.mov";
        require(std::filesystem::file_size(path/track)>100,"Empty output track");
    }
}

void rollingClip(int fps) {
    History history(fps);
    const int limit=60*fps;
    Clip saved;
    std::weak_ptr<const Overlay> oldest;
    for (int i=0;i<3*limit;++i) {
        auto overlay=std::make_shared<Overlay>();
        overlay->viewport.x=i;
        if (i==0) oldest=overlay;
        auto packet = allocatePacket();
        packet->pts = i;
        if (i%fps==0) packet->flags |= AV_PKT_FLAG_KEY;
        history.push({{std::move(packet),{}},overlay});
        if (i==2) require(history.snapshot(Mode::Layers).frames()==3,"Short clips must not be padded");
        if (i==limit+12) saved=history.snapshot(Mode::Combined);
        if (i==limit+fps) require(oldest.expired(),"Evicted HUD resources remained live");
    }
    require(saved.skip==13 && saved.frames()==std::size_t(limit) && saved.overlays.size()==saved.frames(),
            "Cut was rounded to a keyframe");
    for (std::size_t i=0;i<saved.frames();++i)
        require(saved.overlays[i]->viewport.x==int(i)+13 &&
                saved.video[i+saved.skip].picture->pts==int(i)+13,
                "Saved video and HUD lost alignment after wraparound");
    const auto clean=history.snapshot(Mode::Clean);
    require(!clean.skip && clean.frames()==std::size_t(limit) && clean.overlays.empty(),
            "Clean clip retained unnecessary frames or overlays");
}

void timingWindow() {
    Timings t;
    t.append({40,17},9,true,0,.4);
    t.append({41,15},9,false,0,0);
    t.append({42,90},12,true,10,75);
    t.append({43,16},12,false,10,.1);
    const auto saved = t.lastFrame();
    t.append({44,12},12,false,10,0); // Same video tick but after the save key.
    t.append({45,35},13,true,10,1);
    t.gpuTime(43,0);
    t.gpuTime(42,8.5);
    t.gpuTime(12,100); // Prior recording.
    const auto rows = t.snapshot(10,13,saved);
    require(rows.size()==3 && rows[0].cpu.frame==40 && rows[0].tick==0 && rows[0].pictures==2,
            "Lost the first visible repeats after trimming the source picture");
    require(rows[1].cpu.frame==42 && rows[1].cpu.duration==90 && rows[1].capture==75 &&
            rows[1].tick==2 && rows[1].pictures==1 &&
            rows[2].cpu.frame==43 && rows[2].tick==2 && !rows[2].pictures,
            "Extra renders changed the clip duration or leaked past the save");
    require(!rows[0].gpu && rows[1].gpu==8.5 && rows[2].gpu==0.,
            "Missing and delayed GPU results were not kept distinct");
    t.gpuTime(40,12.);
    require(!rows[0].gpu, "Snapshot changed after export began");
}
} // namespace

int main() try {
    libraryExport();
    rollingClip(30);
    rollingClip(60);
    timingWindow();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
