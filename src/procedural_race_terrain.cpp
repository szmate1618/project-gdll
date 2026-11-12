#include "procedural_race_terrain.hpp"
#include <array>
#include <cmath>
#include <stdexcept>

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
    constexpr double scale = 250., height = 60., baseHeight = 0., persistence = .5, lacunarity = 2., warp = .35, ridgeMix = .15;
    constexpr double coordinateLimit = 0x1p28 / 32.; // lacunarity^(octaves-1), with six octaves.
    if (!std::isfinite(x) || !std::isfinite(z)) throw std::invalid_argument("Terrain coordinates must be finite");
    const double u = x/scale, v = z/scale;
    if (std::abs(u)>coordinateLimit || std::abs(v)>coordinateLimit)
        throw std::invalid_argument("Terrain coordinates exceed the noise lattice range");
    const double qx = u+warp*noise(u*.45+23.17,v*.45-41.73,seed^0xa511e9b3u);
    const double qz = v+warp*noise(u*.45-71.31,v*.45+17.89,seed^0x63d83595u);
    double octaveX = qx+13.37, octaveZ = qz-29.53, amplitude = 1, amplitudeSum = 0, sum = 0;
    for (std::uint32_t octave = 0; octave < 6; ++octave) {
        const auto octaveSeed = seed^((octave+1)*0x9e3779b9u);
        sum += amplitude*noise(octaveX,octaveZ,octaveSeed);
        amplitudeSum += amplitude; amplitude *= persistence;
        const double nextX = lacunarity*(.8*octaveX-.6*octaveZ)+19.19;
        const double nextZ = lacunarity*(.6*octaveX+.8*octaveZ)-7.73;
        octaveX = nextX; octaveZ = nextZ;
    }
    const double hills = sum/amplitudeSum;
    constexpr double ridgeEpsilon = .08;
    const double ridgeNormalizer = std::sqrt(1+ridgeEpsilon*ridgeEpsilon)-ridgeEpsilon;
    const double n = noise(qx*.7+51.71,qz*.7-83.23,seed^0xb5297a4du);
    const double smoothAbs = (std::sqrt(n*n+ridgeEpsilon*ridgeEpsilon)-ridgeEpsilon)/ridgeNormalizer;
    const double ridge = 1-smoothAbs;
    const double ridges = 2*ridge*ridge-1;
    return baseHeight+height*lerp(hills,ridges,ridgeMix);
}
} // namespace viewer::procedural_race_detail
