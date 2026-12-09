#pragma once
#include "file_fingerprint.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace streetlight_fixture {
// One flickering pool, with the part beyond x=3 clipped away by a building.
struct Lamp {
    std::filesystem::path directory = std::filesystem::current_path() /
        ("receiver-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path poles = directory / "poles.instances.json";
    Lamp() {
        std::filesystem::create_directories(directory);
        std::ofstream(poles) << "fixture";
        std::ofstream(directory / "streetlights.instances.json")
            << R"({"schema":"godollo.streetlights","version":1,"poles_sha256":")" << viewer::fileSha256(poles)
            << R"(","pool_radius":6,"lamps":[{"id":"lamp","bulb":[0,6,2],"center":[0,0],"phase":0,"flicker":true,
                "pool":[[-6,0,-6],[3,0,-6],[3,0,6],[-6,0,-6],[3,0,6],[-6,0,6]]}]})";
    }
    ~Lamp() { std::filesystem::remove_all(directory); }
};
} // namespace streetlight_fixture
