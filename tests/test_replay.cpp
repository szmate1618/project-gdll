#include "replay/history.hpp"
#include <iostream>

namespace {
using namespace viewer::replay;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void packetBoundaries() {
    // Duplicate delimiters from VAAPI, two slices, then a predictive frame.
    const Bytes first{0,0,0,1,9,16, 0,0,1,9,16, 0,0,0,1,7,17, 0,0,1,8,1,
                      0,0,1,5,21, 0,0,1,5,23};
    const Bytes second{0,0,0,1,9,48, 0,0,1,1,31};
    Bytes stream = first;
    stream.insert(stream.end(),second.begin(),second.end());
    for (std::size_t step=1;step<=stream.size();++step) {
        std::vector<Packet> packets;
        Pictures parser([&](Packet frame){ packets.push_back(std::move(frame)); });
        for (std::size_t start=0; start<stream.size(); start+=step)
            parser.feed(stream.data()+start,std::min(step,stream.size()-start));
        parser.finish();
        require(packets.size()==2 && packets[0].key && !packets[1].key,
                "H.264 picture or keyframe count depends on pipe chunking");
        require(*packets[0].bytes==first && *packets[1].bytes==second, "Split a start code or lost a slice");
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
        history.push({{std::make_shared<Bytes>(1,static_cast<unsigned char>(i)),i%fps==0},overlay});
        if (i==2) require(history.snapshot(Mode::Layers).frames()==3,"Short clips must not be padded");
        if (i==limit+12) saved=history.snapshot(Mode::Combined);
        if (i==limit+fps) require(oldest.expired(),"Evicted HUD resources remained live");
    }
    require(saved.skip==13 && saved.frames()==std::size_t(limit) && saved.overlays.size()==saved.frames(),
            "Cut was rounded to a keyframe");
    for (std::size_t i=0;i<saved.frames();++i)
        require(saved.overlays[i]->viewport.x==int(i)+13 &&
                saved.video[i+saved.skip]->at(0)==static_cast<unsigned char>(i+13),
                "Saved video and HUD lost alignment after wraparound");
    const auto clean=history.snapshot(Mode::Clean);
    require(!clean.skip && clean.frames()==std::size_t(limit) && clean.overlays.empty(),
            "Clean clip retained unnecessary frames or overlays");
}
} // namespace

int main() try {
    packetBoundaries();
    rollingClip(30);
    rollingClip(60);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
