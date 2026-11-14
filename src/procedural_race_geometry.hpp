#pragma once

#include "procedural_race.hpp"
#include <algorithm>
#include <cmath>

// Shared fixed-point geometry keeps authority and client reconstruction identical.
namespace viewer::procedural_race_detail {
using Integer = std::int64_t;
constexpr Integer unit = proceduralRaceUnitsPerMeter, halfExtent = 500*unit, gridStep = 5*unit, fixed = 65536;
constexpr int gridSide = proceduralRaceGridSide, imageSide = 512;
// Four binary units lift rendering above its supporting triangles; collision
// uses the terrain mesh, including its graded road. Asphalt is also painted into its texture.
constexpr Integer roadLift = 4;
struct Point { Integer x = 0, z = 0; };
inline Point operator+(Point a, Point b) { return {a.x+b.x,a.z+b.z}; }
inline Point operator-(Point a, Point b) { return {a.x-b.x,a.z-b.z}; }
inline Integer dot(Point a, Point b) { return a.x*b.x+a.z*b.z; }
inline Integer cross(Point a, Point b) { return a.x*b.z-a.z*b.x; }
inline Integer divide(Integer numerator, Integer denominator) {
    if (denominator < 0) return divide(-numerator,-denominator);
    return numerator >= 0 ? (numerator+denominator/2)/denominator : -((-numerator+denominator/2)/denominator);
}
inline Point scale(Point point, Integer numerator, Integer denominator) { return {divide(point.x*numerator,denominator),divide(point.z*numerator,denominator)}; }
inline Point mix(Point a, Point b, Integer t) { return a+scale(b-a,t,fixed); }
inline std::uint64_t squareRoot(std::uint64_t value) {
    std::uint64_t result = 0, bit = std::uint64_t(1)<<62;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result+bit) { value -= result+bit; result = (result>>1)+bit; }
        else result >>= 1;
        bit >>= 2;
    }
    return result;
}
inline Integer length(Point point) { return static_cast<Integer>(squareRoot(static_cast<std::uint64_t>(dot(point,point)))); }
inline float meters(Integer coordinate) { return static_cast<float>(coordinate)/float(unit); }
struct Terrain {
    std::vector<Integer> heights;
    Integer at(int x, int z) const { return heights[std::size_t(z*gridSide+x)]; }
    Point point(int x, int z) const { return {-halfExtent+Integer(x)*gridStep,-halfExtent+Integer(z)*gridStep}; }
    Integer height(Point p, int x, int z, int triangle) const {
        const auto a = point(x,z); const auto u = p.x-a.x, v = p.z-a.z;
        if (triangle == 0) return at(x,z)+divide((at(x,z+1)-at(x,z))*v+(at(x+1,z+1)-at(x,z+1))*u,gridStep);
        return at(x,z)+divide((at(x+1,z)-at(x,z))*u+(at(x+1,z+1)-at(x+1,z))*v,gridStep);
    }
    Integer sample(Point p) const {
        p.x = std::clamp(p.x,-halfExtent,halfExtent); p.z = std::clamp(p.z,-halfExtent,halfExtent);
        const int x = std::min(gridSide-2,int((p.x+halfExtent)/gridStep)), z = std::min(gridSide-2,int((p.z+halfExtent)/gridStep));
        const auto a = point(x,z);
        return height(p,x,z,p.z-a.z >= p.x-a.x ? 0 : 1);
    }
};
inline glm::vec3 normal(Integer x, Integer y, Integer z) {
    // Clipping can leave tiny triangles; retain normalization precision there.
    auto largest=std::max({std::abs(x),std::abs(y),std::abs(z)});
    while (largest>0 && largest<(1<<20)) { x*=2; y*=2; z*=2; largest*=2; }
    const auto magnitude = Integer(squareRoot(std::uint64_t(x*x)+std::uint64_t(y*y)+std::uint64_t(z*z)));
    constexpr Integer precision = 32768;
    return {float(divide(x*precision,magnitude))/float(precision),float(divide(y*precision,magnitude))/float(precision),float(divide(z*precision,magnitude))/float(precision)};
}
inline glm::vec2 uv(Point point) {
    constexpr Integer precision = 1<<20;
    return {float(divide((point.x+halfExtent)*precision,2*halfExtent))/float(precision),float(divide((point.z+halfExtent)*precision,2*halfExtent))/float(precision)};
}
inline Vertex vertex(Point point, Integer height, glm::vec3 direction) {
    Vertex result; result.position = {meters(point.x),meters(height),meters(point.z)}; result.normal = direction; result.uv = uv(point); return result;
}
inline std::vector<Point> clip(std::vector<Point> polygon, Point a, Point b) {
    std::vector<Point> result;
    if (polygon.empty()) return result;
    auto previous = polygon.back(); auto before = cross(b-a,previous-a);
    for (const auto current : polygon) {
        const auto after = cross(b-a,current-a);
        if ((before >= 0) != (after >= 0)) result.push_back(previous+scale(current-previous,before,before-after));
        if (after >= 0) result.push_back(current);
        previous = current; before = after;
    }
    result.erase(std::unique(result.begin(),result.end(),[](Point p, Point q) { return p.x == q.x && p.z == q.z; }),result.end());
    if (result.size()>1 && result.front().x==result.back().x && result.front().z==result.back().z) result.pop_back();
    return result;
}
} // namespace viewer::procedural_race_detail
