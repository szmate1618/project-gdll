#pragma once

#include "zombie_trace.hpp"
#if GD_CAMPAIGN_TRACE
#include <map>
#include <memory>

namespace multiplayer {
struct Scene;
struct ServerPlayer;

struct CampaignTrace : viewer::ZombieTrace {
    // Borrows the host's players and scene on the simulation thread only.
    static std::unique_ptr<CampaignTrace> open(const Scene&, const std::map<std::uint32_t, ServerPlayer>&) noexcept;
    virtual void step(std::uint64_t tick, double seconds, double hour, std::uint32_t mission, std::uint32_t attempt) = 0;
};
} // namespace multiplayer
#endif
