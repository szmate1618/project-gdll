#include "impact_synthesis.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
ImpactKey impactKey(const ImpactSound& s) {
    if (!validImpactSound(s)) throw std::invalid_argument("Invalid impact synthesis parameters");
    return {static_cast<unsigned>(s.material), s.hardSurface ? 1u : 0u,
            static_cast<unsigned>(std::lround(s.sharpness*7)), static_cast<unsigned>(std::lround(s.hollowness*7)),
            static_cast<unsigned>(std::lround((std::log2(s.size)+2)*4))};
}
ImpactSound quantizedImpact(const ImpactSound& s) {
    const auto key = impactKey(s);
    auto result = s;
    result.sharpness = key[2]/7.f;
    result.hollowness = key[3]/7.f;
    result.size = std::exp2(key[4]/4.f-2);
    return result;
}
std::vector<std::int16_t> synthesizeImpact(const std::vector<std::int16_t>& source, int rate, const ImpactSound& s) {
    if (!validImpactSound(s) || rate < 8000 || rate > 96000 || source.empty() || source.size() > std::size_t(rate)*2)
        throw std::invalid_argument("Impact synthesis requires bounded mono PCM and valid parameters");
    constexpr double pi = 3.14159265358979323846;
    const float pitch = 1/std::sqrt(s.size);
    const auto dryFrames = static_cast<std::size_t>(std::ceil(source.size()/pitch));
    const auto frames = dryFrames + static_cast<std::size_t>(rate * (.03f+.3f*s.hollowness));
    std::vector<float> samples(frames);
    struct Resonator { float a, b, gain, y1 = 0, y2 = 0; };
    // Keep each material's pitch and decay together in AcousticMaterial order.
    struct Resonance { float frequencyHz, decaySeconds; };
    constexpr Resonance resonances[]{
        {1100, .045f}, // metal
        {390,  .030f}, // wood
        {1650, .040f}, // glass
        {650,  .040f}, // rock
        {220,  .025f}, // soft
        {150,  .015f}, // fabric
        {2600, .025f}, // brass
        {590,  .026f}, // plastic
        {310,  .032f}, // electronics
        {185,  .050f}, // appliance
        {120,  .012f}, // padded
        {1230, .037f}, // ceramic
        {1820, .035f}, // blade
        {520,  .031f}, // tool
        {360,  .024f}, // mechanical
        {820,  .017f}, // rattle
    };
    static_assert(std::size(resonances)==acousticMaterialCount);
    std::array<Resonator,3> modes{};
    const auto resonance = resonances[static_cast<unsigned>(s.material)];
    // A yielding surface excites the object's modes less and absorbs their
    // vibration faster. Keep the recorded contact independent of this mix.
    const float excitation = s.hardSurface ? .20f : .11f;
    const float rolloffHz = s.hardSurface ? 800.f : 360.f;
    const float lifetime = resonance.decaySeconds*(.5f+1.5f*s.hollowness)*(s.hardSurface ? 1.f : .4f);
    const float r = std::exp(-1/(rate*lifetime));
    for (std::size_t i = 0; i < modes.size(); ++i) {
        const float f = std::min(rate*.4f, resonance.frequencyHz*pitch*(1+1.37f*i));
        const float angle = static_cast<float>(2*pi*f/rate);
        // The first difference driving the modes emphasizes high frequencies.
        // Roll off that boost so a high overtone cannot swamp the strike.
        const float strength = excitation*std::min(1.f, rolloffHz/f);
        modes[i] = {2*r*std::cos(angle), -r*r, strength*std::sin(angle)/float(i+1)};
    }
    // The soft-on-hard recording is a carton. Muffle its crisp attack for
    // padded objects, retaining more of it for hollow packaging.
    const bool soft = s.material == AcousticMaterial::soft;
    const float cutoff = soft ? 350 + 400*s.sharpness + 1050*s.hollowness : 1800;
    const float lowPass = 1-std::exp(static_cast<float>(-2*pi*cutoff/rate));
    const float treble = (.4f+s.sharpness) * (soft ? s.hollowness : 1.f);
    // Keep the first strike. Shorten recorded ringing for solid metal and
    // the hollow jug rattle for plastic containers as they fill up.
    const auto attackFrames = std::size_t(rate*.012f);
    float damping = 1;
    if (s.material == AcousticMaterial::metal) {
        const float metalDecay = s.hardSurface ? .065f : .045f;
        damping = std::exp(-pitch*(1-s.hollowness)/(metalDecay*rate));
    } else if (s.material == AcousticMaterial::plastic) {
        damping = std::exp(-pitch/(rate*(.043f + .70f*s.hollowness)));
    }
    float envelope = 1;
    float low = 0, previous = 0, peak = .85f;
    for (std::size_t i = 0; i < frames; ++i) {
        float dry = 0;
        const double read = double(i)*pitch;
        if (read < source.size()) {
            const auto a = static_cast<std::size_t>(read);
            const auto b = std::min(a+1, source.size()-1);
            dry = (source[a]+float(read-a)*(source[b]-float(source[a])))/32768.f;
        }
        if (i >= attackFrames) envelope *= damping;
        dry *= envelope;
        low += lowPass*(dry-low);
        float value = low + treble*(dry-low);
        if (i < attackFrames) value *= 1+.35f*s.sharpness;
        float ringing = 0;
        for (auto& mode : modes) {
            const float y = mode.a*mode.y1+mode.b*mode.y2+mode.gain*(dry-previous);
            mode.y2=mode.y1; mode.y1=y;
            ringing += y;
        }
        previous=dry;
        value += s.hollowness*ringing;
        const float fade = std::min(1.f, float(frames-1-i)/std::max(1.f, rate*.01f));
        samples[i]=value*fade;
        peak=std::max(peak,std::abs(samples[i]));
    }
    std::vector<std::int16_t> result(frames);
    const float headroom = .85f/peak;
    for (std::size_t i=0; i<frames; ++i) result[i]=static_cast<std::int16_t>(std::lround(samples[i]*headroom*32767));
    return result;
}
} // namespace viewer
