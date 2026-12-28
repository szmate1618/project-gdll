#include "audio.hpp"
#include "audio_wave.hpp"
#include "impact_audio.hpp"
#include <AL/al.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
double distance(const std::vector<std::int16_t>& a,const std::vector<std::int16_t>& b) {
    double value=0;
    for(std::size_t i=0;i<std::min(a.size(),b.size());++i) value+=std::abs(double(a[i])-b[i]);
    return value;
}
double energy(const std::vector<std::int16_t>& pcm,std::size_t start=0) {
    double sum=0;
    for (auto i=start;i<pcm.size();++i) sum+=double(pcm[i])*pcm[i];
    return sum;
}
// First differences emphasize treble. Compare at equal energy so turning
// the whole sample down cannot pass the test for a muffled attack.
double treble(const std::vector<std::int16_t>& pcm) {
    double sum=0;
    for (std::size_t i=1;i<pcm.size();++i) {
        const double change=double(pcm[i])-pcm[i-1];
        sum+=change*change;
    }
    return sum/energy(pcm);
}
void checkSurfaceResonance() {
    // Use the same short impulse on both surfaces. After the initial click,
    // the only signal left is the object's synthesized resonance.
    constexpr int rate=48000;
    const std::vector<std::int16_t> click{16000};
    viewer::ImpactSound sound;
    sound.sharpness=.6f;
    sound.hollowness=.7f;
    for (auto material : {viewer::AcousticMaterial::glass,viewer::AcousticMaterial::metal}) {
        sound.material=material;
        sound.hardSurface=false;
        const auto soft=viewer::synthesizeImpact(click,rate,sound);
        sound.hardSurface=true;
        const auto hard=viewer::synthesizeImpact(click,rate,sound);
        require(std::abs(soft.front()-hard.front())<.05*hard.front(),
                "Surface damping should preserve the initial contact");
        const auto softRing=energy(soft,rate/200), hardRing=energy(hard,rate/200);
        require(softRing>0 && softRing<.25*hardRing,
                "A soft landing should excite a weaker ring");
        // Compare the fraction remaining after 60 ms independently of level.
        require(energy(soft,rate*60/1000)/softRing < .5*energy(hard,rate*60/1000)/hardRing,
                "A soft landing should also make the ring decay faster");
    }
}
void checkMaterials(const std::filesystem::path& directory) {
    viewer::ImpactSound sound;
    sound.hardSurface=true;
    sound.sharpness=.5f;
    sound.material=viewer::AcousticMaterial::soft;
    viewer::AudioWave carton(directory/"impact_soft_hard.wav");
    const auto recording=carton.read(carton.frames());
    const auto muffled=viewer::synthesizeImpact(recording,carton.sampleRate(),sound);
    require(energy(muffled)>.1*energy(recording) && treble(muffled)<.4*treble(recording),
            "A solid soft item should retain the thump and muffle the carton's snap");
    // At equal attack and pitch a full container should lose the recorded
    // rattle as well as the synthesized resonance.
    viewer::AudioWave jug(directory/"impact_plastic_hard.wav");
    const auto plastic=jug.read(jug.frames());
    sound.material=viewer::AcousticMaterial::plastic;
    const auto full=viewer::synthesizeImpact(plastic,jug.sampleRate(),sound);
    sound.hollowness=.6f;
    const auto empty=viewer::synthesizeImpact(plastic,jug.sampleRate(),sound);
    const auto tail=jug.sampleRate()/10;
    require(energy(full)>0 && energy(empty,tail)>0 &&
            energy(full,tail)/energy(full)<.2*energy(empty,tail)/energy(empty),
            "A full jug should leave much less rattle after the strike");
    sound.hollowness=0;
    sound.material=viewer::AcousticMaterial::metal;
    for (bool hard : {false,true}) {
        sound.hardSurface=hard;
        viewer::AudioWave metal(directory/(hard ? "impact_metal_hard.wav" : "impact_metal_soft.wav"));
        const auto ring=metal.read(metal.frames());
        const auto solid=viewer::synthesizeImpact(ring,metal.sampleRate(),sound);
        const auto afterStrike=metal.sampleRate()/10;
        require(energy(solid)>.1*energy(ring) && energy(solid,afterStrike)<.1*energy(ring,afterStrike),
                "A solid metal tool should keep the contact without the long recorded ring");
    }
}
}
int main(int argc,char** argv) {
    try {
        require(argc==2,"Expected prepared audio directory");
        viewer::AudioOptions options; options.directory=argv[1]; options.ambience=false; options.hrtf=false;
        checkSurfaceResonance();
        checkMaterials(options.directory);
        viewer::AudioWave wave(options.directory/"impact_metal_hard.wav");
        const auto source=wave.read(static_cast<std::size_t>(wave.frames()));
        viewer::ImpactSound s; s.material=viewer::AcousticMaterial::metal; s.hardSurface=true;
        s.sharpness=.5f; s.hollowness=.5f;
        const auto normal=viewer::synthesizeImpact(source,48000,s);
        auto changed=s; changed.sharpness=1;
        require(distance(normal,viewer::synthesizeImpact(source,48000,changed))>10000,"Sharpness did not change the waveform");
        changed=s; changed.hollowness=0;
        require(distance(normal,viewer::synthesizeImpact(source,48000,changed))>10000,"Hollowness did not change resonance");
        changed=s; changed.size=4;
        require(viewer::synthesizeImpact(source,48000,changed).size()>normal.size(),"Larger acoustic size must lower pitch and lengthen playback");
        viewer::AudioSystem audio(options);
        require(audio.enabled(),"Null backend must initialize");
        audio.setListener({}, {0,0,-1});
        audio.impact(s);
        s.gain=.2f; audio.impact(s);
        require(audio.stats().impactGenerations==1 && audio.stats().impactCacheHits==1,
                "Gain must stay outside the synthesis cache key");
        require(audio.stats().effects==2,"Overlapping impacts must use independent voices");
        auto far=s; far.position={1000,0,0}; far.hollowness=1;
        audio.impact(far);
        require(audio.stats().impactGenerations==1,"Inaudible impacts must not trigger sample generation");
        auto pane = s;
        pane.material = viewer::AcousticMaterial::glass;
        pane.shatter = true;
        audio.impact(pane);
        require(audio.stats().effects == 3 && audio.stats().impactGenerations == 1,
                "A broken pane must play its own effect without synthesizing a glass drop");
        pane.shatter = false;
        audio.impact(pane);
        require(audio.stats().impactGenerations == 2, "Unbroken glass must retain its normal impact sound");
        // Exercise actual buffer attachments while churning a bounded cache.
        viewer::ImpactAudio cache(options.directory);
        const auto pinned=cache.buffer(s,{});
        ALuint voice=0; alGenSources(1,&voice);
        alSourcei(voice,AL_BUFFER,static_cast<ALint>(pinned));
        for(unsigned i=0;i<180;++i) {
            cache.service();
            auto v=s;
            v.material=static_cast<viewer::AcousticMaterial>(i%viewer::acousticMaterialCount);
            const auto variant=i/viewer::acousticMaterialCount;
            v.hardSurface=variant%2; v.sharpness=((variant/2)%8)/7.f;
            v.hollowness=((variant/16)%8)/7.f;
            require(cache.buffer(v,{pinned})!=0,"Missing material or surface recording");
        }
        require(cache.stats().cached==128 && alIsBuffer(pinned),"Cache eviction must remain bounded and preserve attached buffers");
        alDeleteSources(1,&voice);
        cache.service();
        for(unsigned i=0;i<4;++i) { auto v=s; v.size=.25f*std::exp2(i*.25f); cache.buffer(v,{}); }
        require(cache.stats().fallbacks>=2,"A burst must fall back immediately after its generation budget");
        require(alGetError()==AL_NO_ERROR,"Cache eviction or playback produced an OpenAL error");
        std::cout << "Impact cache: " << cache.stats().cached << " buffers; max synchronous generation/upload "
                  << cache.stats().maxGenerationMs << " ms\n";
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
