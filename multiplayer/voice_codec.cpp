#include "voice_codec.hpp"
#include <opus.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
struct VoiceEncoder::Impl {
    OpusEncoder* codec = nullptr;
    Impl() {
        int error = 0;
        codec = opus_encoder_create(voiceSampleRate, 1, OPUS_APPLICATION_VOIP, &error);
        if (!codec || error != OPUS_OK) throw std::runtime_error("Cannot create Opus voice encoder");
        opus_encoder_ctl(codec, OPUS_SET_BITRATE(24000));
        opus_encoder_ctl(codec, OPUS_SET_COMPLEXITY(5));
        opus_encoder_ctl(codec, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    }
    ~Impl() { opus_encoder_destroy(codec); }
};
VoiceEncoder::VoiceEncoder() : impl_(std::make_unique<Impl>()) {}
VoiceEncoder::~VoiceEncoder() = default;
void VoiceEncoder::reset() {
    preRoll_.clear(); remainingFrames_ = 0; active_ = false; levelDb_ = -96;
    opus_encoder_ctl(impl_->codec, OPUS_RESET_STATE);
}
std::vector<VoicePacket> VoiceEncoder::process(const VoicePcm& input, const viewer::VoiceSettings& settings, bool talkHeld) {
    VoicePcm samples;
    double energy = 0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto sample = std::clamp(double(input[i]) * settings.microphoneGain, -32768., 32767.);
        samples[i] = static_cast<std::int16_t>(sample);
        energy += sample * sample;
    }
    levelDb_ = static_cast<float>(std::max(-96., 10 * std::log10(std::max(1e-12, energy / samples.size() / (32768. * 32768.)))));
    const bool detected = settings.mode == viewer::VoiceMode::Activation && levelDb_ >= settings.thresholdDb;
    if (detected) remainingFrames_ = settings.releaseMs / 20;
    const bool transmit = settings.mode == viewer::VoiceMode::PushToTalk ? talkHeld :
        settings.mode == viewer::VoiceMode::Activation && (detected || remainingFrames_ > 0);
    if (!detected && remainingFrames_ > 0) --remainingFrames_;
    std::vector<VoicePacket> result;
    const auto encode = [&](const VoicePcm& frame) {
        VoicePacket packet; packet.sequence = sequence_++; packet.generation = generation_;
        packet.opus.resize(maxVoicePacketBytes);
        const int count = opus_encode(impl_->codec, frame.data(), voiceFrameSamples, packet.opus.data(), static_cast<int>(packet.opus.size()));
        if (count < 0) throw std::runtime_error("Cannot encode Opus voice frame");
        packet.opus.resize(static_cast<std::size_t>(count)); result.push_back(std::move(packet));
    };
    if (transmit) {
        if (!active_) {
            ++generation_;
            opus_encoder_ctl(impl_->codec, OPUS_RESET_STATE);
            // PTT must not send anything recorded before the key was pressed.
            if (settings.mode == viewer::VoiceMode::Activation)
                for (const auto& frame : preRoll_) encode(frame);
        }
        encode(samples);
    }
    active_ = transmit;
    if (transmit) preRoll_.clear();
    else {
        preRoll_.push_back(samples);
        if (preRoll_.size() > 3) preRoll_.pop_front();
    }
    return result;
}
struct VoiceDecoder::Impl {
    OpusDecoder* codec = nullptr;
    Impl() {
        int error = 0; codec = opus_decoder_create(voiceSampleRate, 1, &error);
        if (!codec || error != OPUS_OK) throw std::runtime_error("Cannot create Opus voice decoder");
    }
    ~Impl() { opus_decoder_destroy(codec); }
};
VoiceDecoder::VoiceDecoder() : impl_(std::make_unique<Impl>()) {}
VoiceDecoder::~VoiceDecoder() = default;
void VoiceDecoder::reset() {
    packets_.clear(); active_ = started_ = false; missing_ = 0; lastReceive_ = -1;
    opus_decoder_ctl(impl_->codec, OPUS_RESET_STATE);
}
bool VoiceDecoder::receive(const VoicePacket& packet, double now) {
    if (packet.opus.empty() || packet.opus.size() > maxVoicePacketBytes || !std::isfinite(now) ||
        opus_packet_get_nb_samples(packet.opus.data(), static_cast<opus_int32>(packet.opus.size()), voiceSampleRate) != voiceFrameSamples) return false;
    if (generation_ && packet.generation != *generation_) {
        if (packet.generation - *generation_ >= 0x80000000u) return false;
        reset();
    }
    generation_ = packet.generation;
    if (lastReceive_ >= 0 && now - lastReceive_ > .3) reset();
    if (!active_) { active_ = true; expected_ = packet.sequence; next_ = now + .06; }
    if (!started_ && expected_ - packet.sequence <= 3) expected_ = packet.sequence;
    const auto distance = packet.sequence - expected_;
    if (distance >= 0x80000000u || distance > 25) return false;
    for (const auto& queued : packets_) if (queued.sequence == packet.sequence) return false;
    const auto position = std::find_if(packets_.begin(), packets_.end(), [&](const auto& value) {
        return value.sequence - expected_ > distance;
    });
    packets_.insert(position, packet); lastReceive_ = now;
    if (packets_.size() > 10) {
        packets_.pop_front(); expected_ = packets_.front().sequence; next_ = now; started_ = true;
    }
    return true;
}
std::optional<VoicePcm> VoiceDecoder::pull(double now) {
    if (!active_ || now + (started_ ? .04 : 0) + 1e-6 < next_) return {};
    // A render stall must not replay an old conversation at increasing delay.
    if (now - next_ > .2) {
        if (packets_.empty()) { reset(); return {}; }
        while (packets_.size() > 3) packets_.pop_front();
        expected_ = packets_.front().sequence; next_ = now;
        opus_decoder_ctl(impl_->codec, OPUS_RESET_STATE);
    }
    const VoicePacket* packet = !packets_.empty() && packets_.front().sequence == expected_ ? &packets_.front() : nullptr;
    if (!packet && (++missing_ > 3 || !started_)) { reset(); return {}; }
    VoicePcm samples{};
    const int count = opus_decode(impl_->codec, packet ? packet->opus.data() : nullptr,
        packet ? static_cast<opus_int32>(packet->opus.size()) : 0, samples.data(), voiceFrameSamples, 0);
    if (packet) { packets_.pop_front(); missing_ = 0; }
    ++expected_; next_ += .02; started_ = true;
    if (count != voiceFrameSamples) return {};
    return samples;
}
}
