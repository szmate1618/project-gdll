#pragma once

#include "protocol.hpp"
#include <memory>

namespace viewer { struct AnimatedModel; }

namespace multiplayer {
// Quantize parent-relative motion around the authored bone basis. Fixed scale,
// reflection and shear are retained; unsupported changing bases use raw poses.
std::optional<CompactRagdollPose> compactRagdollPose(const viewer::AnimatedModel& asset,
                                                  const CorpsePose& pose);
// Reconstruct a complete palette before ordinary playback/prediction. Throws
// for mismatched rigs or malformed offsets. Clears the wire-only compact data.
void expandRagdollPose(const viewer::AnimatedModel& asset, CorpsePose& pose);

// One encoder per server scene. Skeleton data is immutable for the session.
// Only peers requesting the same authoritative pose on the same tick share
// bytes. Selection, transport, acknowledgements and retries stay per peer.
class RagdollPosePackets {
public:
    explicit RagdollPosePackets(const std::vector<viewer::AnimatedModel>& assets);
    ~RagdollPosePackets();
    // Consume the bytes before the next call. The pose version must advance
    // whenever the authoritative transforms or bone palette change.
    const std::vector<std::uint8_t>& packet(const CorpsePose& pose);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace multiplayer
