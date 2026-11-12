#include "procedural_race_terrain.hpp"
#include <array>
#include <cmath>

namespace viewer::procedural_race_detail {
namespace {
std::uint32_t hash(std::int64_t x, std::int64_t z, std::uint32_t salt) {
    auto value = salt ^ (std::uint32_t(x)*0x9e3779b1u) ^ (std::uint32_t(z)*0x85ebca77u);
    value ^= value>>16; value *= 0x7feb352du;
    value ^= value>>15; value *= 0x846ca68bu;
    return value^(value>>16);
}
double fade(double t) { return t*t*t*(t*(t*6-15)+10); }
double lerp(double a, double b, double t) { return a+t*(b-a); }
double noise(double x, double z, std::uint32_t salt) {
    constexpr double diagonal = 0x1.6a09e667f3bcdp-1;
    constexpr std::array<std::array<double,2>,8> gradients{{
        {{1,0}},{{-1,0}},{{0,1}},{{0,-1}},
        {{diagonal,diagonal}},{{-diagonal,diagonal}},{{diagonal,-diagonal}},{{-diagonal,-diagonal}}
    }};
    const auto ix = static_cast<std::int64_t>(std::floor(x)), iz = static_cast<std::int64_t>(std::floor(z));
    const double fx = x-double(ix), fz = z-double(iz);
    const auto dot = [&](int dx, int dz) {
        const auto& gradient = gradients[hash(ix+dx,iz+dz,salt)&7u];
        return gradient[0]*(fx-dx)+gradient[1]*(fz-dz);
    };
    const auto u = fade(fx), v = fade(fz);
    return std::tanh(1.6*lerp(lerp(dot(0,0),dot(1,0),u),lerp(dot(0,1),dot(1,1),u),v));
}
}

double terrainHeight(std::uint32_t seed, double x, double z) {
    constexpr double scale = 250., height = 60., persistence = .5, lacunarity = 2., warp = .35, ridgeMix = .15;
    const double px = x/scale, pz = z/scale;
    // The brief specifies two independent warp fields, but not their original
    // offsets or seed construction. These constants are part of our version.
    const double qx = px+warp*noise(px+17.17,pz-9.23,seed^0x68bc21ebu);
    const double qz = pz+warp*noise(px-31.41,pz+11.73,seed^0x02e5be93u);
    double octaveX = qx, octaveZ = qz, amplitude = 1, amplitudeSum = 0, sum = 0;
    for (std::uint32_t octave = 0; octave < 6; ++octave) {
        sum += amplitude*noise(octaveX,octaveZ,seed+octave*0x9e3779b9u);
        amplitudeSum += amplitude; amplitude *= persistence;
        const double nextX = lacunarity*(.8*octaveX-.6*octaveZ)+19.19;
        const double nextZ = lacunarity*(.6*octaveX+.8*octaveZ)-7.73;
        octaveX = nextX; octaveZ = nextZ;
    }
    // Smoothstep makes the absolute-value ridge's crest differentiable.
    const double ridge = 1-std::abs(noise(qx,qz,seed^0xb5297a4du));
    const double smoothRidge = ridge*ridge*(3-2*ridge);
    return height*lerp(sum/amplitudeSum,2*smoothRidge-1,ridgeMix);
}
} // namespace viewer::procedural_race_detail
