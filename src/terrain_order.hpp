#pragma once

namespace viewer {

// In the live forward pass, terrain depth and shading can be separate draws.
enum class TreeCardOrder { Normal, BeforeDepth, BeforeShading };

struct BeforeTerrain {
    bool buildings = false, forestVolumes = false;
    TreeCardOrder cards = TreeCardOrder::Normal;
};

struct TerrainOrderMode {
    const char* name;
    BeforeTerrain order;
};

inline constexpr TerrainOrderMode terrainOrderModes[]{
    {"normal", {}},
    {"buildings", {true}},
    {"columns", {false,true}},
    {"trees", {false,false,TreeCardOrder::BeforeDepth}},
    {"forest", {false,true,TreeCardOrder::BeforeDepth}},
    {"both", {true,true,TreeCardOrder::BeforeDepth}},
    {"shading", {false,false,TreeCardOrder::BeforeShading}}
};

} // namespace viewer
