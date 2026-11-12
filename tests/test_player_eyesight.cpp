#include "player_eyesight.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool close(float a, float b) { return std::abs(a-b) <= .0001f * std::max(1.f, std::abs(b)); }
}

int main() {
    try {
        viewer::PlayerAttributes player;
        const float normalProjection = std::sqrt(3.f);
        auto sight = viewer::eyesightRenderSettings(player, normalProjection);
        require(close(sight.opaqueDistance,100) && close(sight.invisibleDistance,200) && sight.saturation == 1,
                "Normal eyesight must use the 100/200 m baseline");
        require(sight.opacity(0) == 1 && sight.opacity(100) == 1 && close(sight.opacity(150),.5f) &&
                sight.opacity(200) == 0 && sight.opacity(1000) == 0,
                "Opacity must fade linearly between the two limits");
        for (const float eyesight : {.25f,.5f,.75f,1.f,1.5f,2.f}) {
            player.setEyesight(eyesight);
            sight = viewer::eyesightRenderSettings(player, normalProjection);
            const float scale = std::min(eyesight,1.f);
            require(close(sight.opaqueDistance,100*scale) && close(sight.invisibleDistance,200*scale) &&
                    sight.saturation == eyesight,
                    "Poor eyesight must reduce range; above-normal eyesight must retain the range cap");
            require(close(sight.opacity(150*scale),.5f), "Every eyesight range must retain a linear midpoint");
            const float expectedFog = eyesight <= 1.f ? 1.f : (3.f - eyesight) / 2.f;
            require(close(sight.fogScale,expectedFog),
                    "Fog must stay unchanged through 1.0 eyesight and fall linearly to half at 2.0");
        }
        player.setEyesight(.5f);
        constexpr float pi = 3.14159265358979323846f;
        for (const float fov : {10.f,1.f}) {
            const float projection = 1.f / std::tan(fov*pi/360.f);
            sight = viewer::eyesightRenderSettings(player, projection);
            const float zoom = std::tan(pi/6) / std::tan(fov*pi/360.f);
            require(close(sight.opaqueDistance,50*zoom) && close(sight.invisibleDistance,100*zoom),
                    "Scopes must extend both limits in proportion to apparent magnification");
            require(close(sight.opacity(75*zoom),.5f) && sight.saturation == .5f &&
                    sight.fogScale == 1.f && player.eyesight() == .5f,
                    "Scopes must preserve the player's saturation and attributes");
        }
        player.setEyesight(2.f);
        require(eyesightRenderSettings(player,1.f/std::tan(pi/360.f)).fogScale == .5f,
                "Scope magnification must not change fog attenuation");
        for (const float invalid : {0.f,-1.f,std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity()})
            require(viewer::eyesightMagnification(invalid) == 1,
                    "Invalid projection scales must fall back to ordinary viewing");
        require(std::isfinite(viewer::eyesightRenderSettings(player,std::numeric_limits<float>::max()).invisibleDistance),
                "Even extreme finite projection values must not overflow sight distances");
        std::cout << "Eyesight saturation, range, fade, fog and scope policy passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
