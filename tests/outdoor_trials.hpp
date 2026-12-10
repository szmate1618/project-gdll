#pragma once

#include "renderer.hpp"
#include "terrain_horizon.hpp"

namespace viewer::trial {
struct OutdoorMode {
    const char* name;
    bool horizon, receivers, deferred;
    void apply(Renderer& renderer, TerrainHorizon& ridge) const {
        renderer.setTerrainHorizon(horizon ? &ridge : nullptr);
        renderer.setSunReceiverCulling(receivers);
        renderer.setDeferredTerrain(deferred);
    }
};
inline constexpr OutdoorMode outdoorModes[] = {
    {"off",false,false,false}, {"horizon",true,false,false}, {"sun",false,true,false},
    {"deferred",false,false,true}, {"both",true,true,false}, {"all",true,true,true}
};
// Across six rounds each treatment occupies each slot and follows every other once.
inline const OutdoorMode& outdoorMode(int round, int trial) {
    constexpr int order[]{0,1,5,2,4,3};
    return outdoorModes[(round+order[trial])%6];
}
} // namespace viewer::trial
