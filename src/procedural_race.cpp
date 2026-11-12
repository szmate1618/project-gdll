#include "procedural_race.hpp"
#include "procedural_race_terrain.hpp"
#include "file_fingerprint.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
using Integer = std::int64_t;
constexpr Integer unit = proceduralRaceUnitsPerMeter, halfExtent = 500*unit, gridStep = 5*unit, fixed = 65536;
constexpr int gridSide = proceduralRaceGridSide, imageSide = 512;
// Four binary units lift rendering above its supporting triangles; collision
// uses the original terrain alone. Asphalt is also painted into its texture.
constexpr Integer roadLift = 4;
struct Point { Integer x = 0, z = 0; };
Point operator+(Point a, Point b) { return {a.x+b.x,a.z+b.z}; }
Point operator-(Point a, Point b) { return {a.x-b.x,a.z-b.z}; }
Integer dot(Point a, Point b) { return a.x*b.x+a.z*b.z; }
Integer cross(Point a, Point b) { return a.x*b.z-a.z*b.x; }
Integer divide(Integer numerator, Integer denominator) {
    if (denominator < 0) return divide(-numerator,-denominator);
    return numerator >= 0 ? (numerator+denominator/2)/denominator : -((-numerator+denominator/2)/denominator);
}
Point scale(Point point, Integer numerator, Integer denominator) { return {divide(point.x*numerator,denominator),divide(point.z*numerator,denominator)}; }
Point mix(Point a, Point b, Integer t) { return a+scale(b-a,t,fixed); }
std::uint64_t squareRoot(std::uint64_t value) {
    std::uint64_t result = 0, bit = std::uint64_t(1)<<62;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result+bit) { value -= result+bit; result = (result>>1)+bit; }
        else result >>= 1;
        bit >>= 2;
    }
    return result;
}
Integer length(Point point) { return static_cast<Integer>(squareRoot(static_cast<std::uint64_t>(dot(point,point)))); }
float meters(Integer coordinate) { return static_cast<float>(coordinate)/float(unit); }
glm::vec2 world(Point point) { return {meters(point.x),meters(point.z)}; }
std::uint32_t hash(std::uint32_t value) {
    value ^= value>>16; value *= 0x7feb352du; value ^= value>>15; value *= 0x846ca68bu; return value^(value>>16);
}
class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed) {}
    std::uint32_t next() { state_ += 0x9e3779b9u; return hash(state_); }
private: std::uint32_t state_;
};
Integer smooth(Integer t) { return divide(t*t*(3*fixed-2*t),fixed*fixed); }
Integer landscapeHeight(std::uint32_t seed, Point point) {
    return std::llround(procedural_race_detail::terrainHeight(seed,double(point.x)/unit,double(point.z)/unit)*unit);
}
Point circle(Integer phase) {
    // Rational circle parameterization avoids platform trig/rounding differences.
    constexpr Integer quarter = 65536, precision = 1<<20;
    const auto quadrant = (phase/quarter)%4, t = phase%quarter;
    const auto denominator = quarter*quarter+t*t;
    const Point p{divide((quarter*quarter-t*t)*precision,denominator),divide(2*quarter*t*precision,denominator)};
    switch (quadrant) { case 0:return p; case 1:return {-p.z,p.x}; case 2:return {-p.x,-p.z}; default:return {p.z,-p.x}; }
}
Point rotate(Point point, unsigned quarter) {
    switch (quarter%4) { case 0:return point; case 1:return {-point.z,point.x}; case 2:return {-point.x,-point.z}; default:return {point.z,-point.x}; }
}
Point bezier(const std::array<Point,4>& points, Integer t) {
    const auto a = mix(points[0],points[1],t), b = mix(points[1],points[2],t), c = mix(points[2],points[3],t);
    return mix(mix(a,b,t),mix(b,c,t),t);
}
struct Track {
    std::vector<Point> points;
    std::vector<Integer> heights;
    std::vector<Integer> lengths;
    Point straightA, straightB;
    Integer width = 10*unit;
    unsigned quarter = 0;
};
Track makeTrack(const ProceduralRaceOptions& options) {
    Random random(options.seed ^ 0xa0c69f37u);
    const std::size_t count = 8+random.next()%5;
    constexpr Integer fullCircle = 4*65536, precision = 1<<20;
    const Integer interval = fullCircle/Integer(count), jitter = interval/10;
    std::vector<Integer> phases;
    for (std::size_t i = 0; i < count; ++i)
        phases.push_back((Integer(i)*fullCircle/Integer(count)+Integer(random.next()%std::uint32_t(2*jitter+1))-jitter+fullCircle)%fullCircle);
    std::sort(phases.begin(),phases.end());
    std::vector<Point> anchors;
    for (const auto phase : phases) anchors.push_back(scale(circle(phase),Integer(300+random.next()%61)*unit,precision));
    const auto forward = anchors[1]-anchors[0]; const auto forwardLength = length(forward);
    for (auto& point : anchors) point = {divide(dot(point,forward),forwardLength),divide(cross(forward,point),forwardLength)};
    anchors[1].z = anchors[0].z;
    const auto spacing = Integer(std::ceil(options.vehicle.dimensions.z*float(unit)))+2*unit;
    anchors[1].x = std::max(anchors[1].x,anchors[0].x+spacing*Integer(options.playerCount)+35*unit);
    const Point offset{(Integer(random.next()%61)-30)*unit,(Integer(random.next()%61)-30)*unit};
    Track track; track.quarter = random.next()%4;
    track.width = std::max(10*unit,Integer(std::ceil(options.vehicle.dimensions.x*float(unit)))+4*unit);
    for (auto& point : anchors) point = rotate(point,track.quarter)+offset;
    track.straightA = anchors[0]; track.straightB = anchors[1];
    const auto straight = anchors[1]-anchors[0];
    constexpr int samples = 64;
    for (std::size_t i = 0; i < count; ++i) {
        const auto before = anchors[(i+count-1)%count], a = anchors[i], b = anchors[(i+1)%count], after = anchors[(i+2)%count];
        std::array<Point,4> controls{{a,a+scale(b-before,1,6),b-scale(after-a,1,6),b}};
        if (i == 0) { controls[1] = a+scale(straight,1,3); controls[2] = a+scale(straight,2,3); }
        if (i == 1) controls[1] = a+scale(straight,1,6);
        if (i+1 == count) controls[2] = b-scale(straight,1,6);
        for (int sample = 0; sample < samples; ++sample) {
            const auto point = bezier(controls,Integer(sample)*fixed/samples);
            if (std::abs(point.x)+track.width > halfExtent-25*unit || std::abs(point.z)+track.width > halfExtent-25*unit)
                throw std::runtime_error("Procedural circuit exceeds its landscape bounds");
            track.points.push_back(point);
        }
    }
    for (std::size_t i = 0; i < track.points.size(); ++i) track.lengths.push_back(length(track.points[(i+1)%track.points.size()]-track.points[i]));
    const auto flatHeight = landscapeHeight(options.seed,mix(track.straightA,track.straightB,fixed/2));
    for (std::size_t i = 0; i < track.points.size(); ++i) track.heights.push_back(i <= samples ? flatHeight : landscapeHeight(options.seed,track.points[i]));
    // Circular Lipschitz grading, anchored by the level starting straight.
    // Six-percent longitudinal grades leave room for interpolation across the grid.
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = samples; i < track.points.size(); ++i) {
            const auto next = (i+1)%track.points.size();
            const auto limit = std::max(Integer(1),track.lengths[i]*6/100);
            if (next > samples) track.heights[next] = std::clamp(track.heights[next],track.heights[i]-limit,track.heights[i]+limit);
        }
        for (std::size_t i = track.points.size(); i-- > samples+1;) {
            const auto next = (i+1)%track.points.size();
            const auto limit = std::max(Integer(1),track.lengths[i]*6/100);
            track.heights[i] = std::clamp(track.heights[i],track.heights[next]-limit,track.heights[next]+limit);
        }
    }
    return track;
}
struct Nearest { Integer distanceSquared = std::numeric_limits<Integer>::max(), height = 0; };
class TrackIndex {
public:
    explicit TrackIndex(const Track& track) : track_(track), buckets_(32*32) {
        constexpr Integer reach = 64*unit;
        for (std::size_t i = 0; i < track.points.size(); ++i) {
            const auto a = track.points[i], b = track.points[(i+1)%track.points.size()];
            for (int z = index(std::min(a.z,b.z)-reach); z <= index(std::max(a.z,b.z)+reach); ++z)
                for (int x = index(std::min(a.x,b.x)-reach); x <= index(std::max(a.x,b.x)+reach); ++x) buckets_[std::size_t(z*32+x)].push_back(i);
        }
    }
    Nearest nearest(Point point) const {
        Nearest result;
        for (const auto i : buckets_[std::size_t(index(point.z)*32+index(point.x))]) {
            const auto a = track_.points[i], delta = track_.points[(i+1)%track_.points.size()]-a;
            const auto denominator = dot(delta,delta);
            const auto t = std::clamp(divide(dot(point-a,delta)*fixed,denominator),Integer(0),fixed);
            const auto d = point-mix(a,a+delta,t); const auto distance = dot(d,d);
            if (distance < result.distanceSquared) result = {distance,track_.heights[i]+divide((track_.heights[(i+1)%track_.points.size()]-track_.heights[i])*t,fixed)};
        }
        return result;
    }
private:
    static int index(Integer value) { return int(std::clamp((value+512*unit)/(32*unit),Integer(0),Integer(31))); }
    const Track& track_;
    std::vector<std::vector<std::size_t>> buckets_;
};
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
Terrain makeTerrain(std::uint32_t seed, const Track& track, const TrackIndex& index) {
    Terrain terrain; terrain.heights.reserve(gridSide*gridSide);
    const auto flatRadius = track.width/2+8*unit, blendRadius = flatRadius+40*unit;
    for (int z = 0; z < gridSide; ++z) for (int x = 0; x < gridSide; ++x) {
        const auto point = terrain.point(x,z); auto height = landscapeHeight(seed,point);
        const auto nearest = index.nearest(point);
        if (nearest.distanceSquared < blendRadius*blendRadius) {
            const auto distance = Integer(squareRoot(std::uint64_t(nearest.distanceSquared)));
            const auto t = smooth(std::clamp((distance-flatRadius)*fixed/(blendRadius-flatRadius),Integer(0),fixed));
            height = nearest.height+divide((height-nearest.height)*t,fixed);
        }
        terrain.heights.push_back(height);
    }
    return terrain;
}
glm::vec3 normal(Integer x, Integer y, Integer z) {
    const auto magnitude = Integer(squareRoot(std::uint64_t(x*x)+std::uint64_t(y*y)+std::uint64_t(z*z)));
    constexpr Integer precision = 32768;
    return {float(divide(x*precision,magnitude))/float(precision),float(divide(y*precision,magnitude))/float(precision),float(divide(z*precision,magnitude))/float(precision)};
}
glm::vec2 uv(Point point) {
    constexpr Integer precision = 1<<20;
    return {float(divide((point.x+halfExtent)*precision,2*halfExtent))/float(precision),float(divide((point.z+halfExtent)*precision,2*halfExtent))/float(precision)};
}
Vertex vertex(Point point, Integer height, glm::vec3 direction) {
    Vertex result; result.position = {meters(point.x),meters(height),meters(point.z)}; result.normal = direction; result.uv = uv(point); return result;
}
void terrainMesh(Model& model, const Terrain& terrain, const Track& track, const TrackIndex& index, std::uint32_t seed) {
    ImageData image; image.width = image.height = imageSide; image.rgba.reserve(imageSide*imageSide*4);
    for (int z = 0; z < imageSide; ++z) for (int x = 0; x < imageSide; ++x) {
        const Point p{-halfExtent+Integer(x)*2*halfExtent/(imageSide-1),-halfExtent+Integer(z)*2*halfExtent/(imageSide-1)};
        const auto variation = int(hash(seed^std::uint32_t(x*991+z*7919))%15)-7;
        const auto elevation = terrain.sample(p)/unit;
        std::array<int,3> color{{83+variation+int(elevation/3),112+variation+int(elevation/4),58+variation+int(elevation/4)}};
        if (index.nearest(p).distanceSquared <= (track.width/2)*(track.width/2)) color = {{47,49,48}};
        for (const auto channel : color) image.rgba.push_back(static_cast<std::uint8_t>(std::clamp(channel,0,255)));
        image.rgba.push_back(255);
    }
    model.images.push_back(std::move(image));
    Texture texture; texture.image = 0; texture.minFilter = texture.magFilter = 9729; texture.wrapS = texture.wrapT = 33071;
    model.textures.push_back(texture);
    Material material; material.baseColorTexture = 0; model.materials.push_back(material);
    Material asphalt; asphalt.baseColor = {47.f/255,49.f/255,48.f/255,1}; model.materials.push_back(asphalt);
    Primitive mesh; mesh.material = 0; mesh.vertices.reserve(gridSide*gridSide);
    for (int z = 0; z < gridSide; ++z) for (int x = 0; x < gridSide; ++x) {
        const int left = std::max(0,x-1), right = std::min(gridSide-1,x+1), before = std::max(0,z-1), after = std::min(gridSide-1,z+1);
        const auto dx = Integer(right-left)*gridStep, dz = Integer(after-before)*gridStep;
        mesh.vertices.push_back(vertex(terrain.point(x,z),terrain.at(x,z),normal(-(terrain.at(right,z)-terrain.at(left,z))*dz,dx*dz,-(terrain.at(x,after)-terrain.at(x,before))*dx)));
    }
    mesh.indices.reserve((gridSide-1)*(gridSide-1)*6);
    for (int z = 0; z+1 < gridSide; ++z) for (int x = 0; x+1 < gridSide; ++x) {
        const auto a = std::uint32_t(z*gridSide+x), b = a+gridSide, c = b+1, d = a+1;
        mesh.indices.insert(mesh.indices.end(),{a,b,c,a,c,d});
    }
    model.primitives.push_back(std::move(mesh)); model.draws.push_back({0,glm::mat4(1),"terrain"});
    const auto bounds = std::minmax_element(terrain.heights.begin(),terrain.heights.end());
    model.boundsMin = {-meters(halfExtent),meters(*bounds.first),-meters(halfExtent)};
    model.boundsMax = {meters(halfExtent),meters(*bounds.second+roadLift),meters(halfExtent)};
}
std::vector<Point> clip(std::vector<Point> polygon, Point a, Point b) {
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
void roadMesh(Model& model, const Terrain& terrain, const Track& track) {
    std::vector<Point> left, right; left.reserve(track.points.size()); right.reserve(track.points.size());
    for (std::size_t i = 0; i < track.points.size(); ++i) {
        const auto tangent = track.points[(i+1)%track.points.size()]-track.points[(i+track.points.size()-1)%track.points.size()];
        const auto side = scale(Point{-tangent.z,tangent.x},track.width/2,length(tangent));
        left.push_back(track.points[i]+side); right.push_back(track.points[i]-side);
    }
    Primitive mesh; mesh.material = 1;
    for (std::size_t i = 0; i < track.points.size(); ++i) {
        const auto next = (i+1)%track.points.size();
        // Positive X/Z winding for clipping; reverse the rendered triangles for Y up.
        const std::array<Point,4> quad{{right[i],right[next],left[next],left[i]}};
        Integer minimumX = quad[0].x, maximumX = minimumX, minimumZ = quad[0].z, maximumZ = minimumZ;
        for (const auto p : quad) { minimumX=std::min(minimumX,p.x); maximumX=std::max(maximumX,p.x); minimumZ=std::min(minimumZ,p.z); maximumZ=std::max(maximumZ,p.z); }
        const int x0 = int((minimumX+halfExtent)/gridStep), x1 = int((maximumX+halfExtent)/gridStep);
        const int z0 = int((minimumZ+halfExtent)/gridStep), z1 = int((maximumZ+halfExtent)/gridStep);
        for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) for (int triangle = 0; triangle < 2; ++triangle) {
            if (x<0 || z<0 || x+1>=gridSide || z+1>=gridSide) continue;
            const auto a = terrain.point(x,z), b = terrain.point(x,z+1), c = terrain.point(x+1,z+1), d = terrain.point(x+1,z);
            const std::array<Point,3> face = triangle == 0 ? std::array<Point,3>{{a,c,b}} : std::array<Point,3>{{a,d,c}};
            std::vector<Point> polygon(quad.begin(),quad.end());
            for (std::size_t edge = 0; edge < 3; ++edge) polygon = clip(std::move(polygon),face[edge],face[(edge+1)%3]);
            if (polygon.size()<3) continue;
            const auto direction = normal(-(terrain.at(x+1,z+1-triangle)-terrain.at(x,z+1-triangle))*gridStep,gridStep*gridStep,
                -(terrain.at(x+triangle,z+1)-terrain.at(x+triangle,z))*gridStep);
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const auto p : polygon) mesh.vertices.push_back(vertex(p,terrain.height(p,x,z,triangle)+roadLift,direction));
            for (std::size_t corner = 1; corner+1 < polygon.size(); ++corner) {
                if (cross(polygon[corner]-polygon[0],polygon[corner+1]-polygon[0]) <= 2) continue;
                mesh.indices.insert(mesh.indices.end(),{first,first+std::uint32_t(corner+1),first+std::uint32_t(corner)});
            }
        }
    }
    if (mesh.indices.empty()) throw std::runtime_error("Procedural road clipping produced no surface");
    for (const auto& value : mesh.vertices) {
        model.boundsMin = glm::min(model.boundsMin,value.position); model.boundsMax = glm::max(model.boundsMax,value.position);
    }
    model.primitives.push_back(std::move(mesh));
    DrawInstance draw{1,glm::mat4(1),"roads_procedural_asphalt"}; draw.terrainOverlay = true; model.draws.push_back(draw);
}
RaceGate gate(Point center, Point forward, Integer halfWidth) {
    const auto side = scale(Point{forward.z,-forward.x},halfWidth,length(forward));
    return {world(center-side),world(center+side)};
}
RaceScenarioConfig raceConfig(const Track& track, const ProceduralRaceOptions& options) {
    RaceScenarioConfig race; race.level = "generated-terrain.glb"; race.vehicle = options.vehicle.id; race.laps = options.laps;
    const auto straight = track.straightB-track.straightA, direction = scale(straight,unit,length(straight));
    const auto finish = track.straightB-scale(direction,15*unit,unit);
    race.startFinish = gate(finish,straight,track.width/2);
    const auto spacing = Integer(std::ceil(options.vehicle.dimensions.z*float(unit)))+2*unit;
    const std::array<float,4> headings{{0,90,180,-90}};
    for (std::size_t i = 0; i < options.playerCount; ++i)
        race.starts.push_back({world(finish-scale(direction,spacing*Integer(i+1),unit)),headings[track.quarter]});
    // The straight's grid is intentionally beyond the final checkpoint: the
    // first finish crossing after spawn never awards a free lap.
    for (std::size_t i = 80; i < track.points.size(); i += 20) {
        const auto tangent = track.points[(i+1)%track.points.size()]-track.points[i-1];
        race.checkpoints.push_back(gate(track.points[i],tangent,track.width/2));
    }
    validateRaceScenarioConfig(race); return race;
}
class Identity {
public:
    void integer(std::uint64_t value) { for (int byte = 0; byte < 8; ++byte) data_.push_back(char((value>>(byte*8))&255)); }
    void text(const std::string& value) { integer(value.size()); data_.append(value); }
    void number(float value) { std::uint32_t bits; std::memcpy(&bits,&value,sizeof(bits)); integer(bits); }
    void vector(glm::vec2 value) { number(value.x); number(value.y); }
    void vector(glm::vec3 value) { number(value.x); number(value.y); number(value.z); }
    void vector(glm::vec4 value) { number(value.x); number(value.y); number(value.z); number(value.w); }
    void bytes(const std::vector<std::uint8_t>& value) { integer(value.size()); data_.append(reinterpret_cast<const char*>(value.data()),value.size()); }
    std::string finish() const { return dataSha256(data_); }
private: std::string data_;
};
std::string fingerprint(const Model& model, const RaceScenarioConfig& race, const ProceduralRaceData& data) {
    Identity identity; identity.text("procedural-race"); identity.integer(proceduralRaceVersion);
    identity.vector(model.boundsMin); identity.vector(model.boundsMax);
    identity.integer(model.primitives.size());
    for (const auto& mesh : model.primitives) {
        identity.integer(std::uint64_t(mesh.material)); identity.integer(mesh.vertices.size()); identity.integer(mesh.indices.size());
        for (const auto& vertex : mesh.vertices) { identity.vector(vertex.position); identity.vector(vertex.normal); identity.vector(vertex.uv); identity.vector(vertex.color); }
        for (const auto index : mesh.indices) identity.integer(index);
    }
    identity.integer(model.draws.size());
    for (const auto& draw : model.draws) {
        identity.text(draw.name); identity.integer(draw.primitive); identity.integer(draw.terrainOverlay);
        for (int column = 0; column < 4; ++column) identity.vector(draw.transform[column]);
    }
    identity.integer(model.materials.size());
    for (const auto& material : model.materials) {
        identity.vector(material.baseColor); identity.integer(std::uint64_t(material.baseColorTexture));
        identity.integer(material.doubleSided); identity.text(material.alphaMode); identity.number(material.alphaCutoff); identity.integer(material.unlit); identity.number(material.minifiedAlphaCutoff);
    }
    identity.integer(model.textures.size());
    for (const auto& texture : model.textures) { identity.integer(std::uint64_t(texture.image)); identity.integer(std::uint64_t(texture.minFilter)); identity.integer(std::uint64_t(texture.magFilter)); identity.integer(std::uint64_t(texture.wrapS)); identity.integer(std::uint64_t(texture.wrapT)); }
    identity.integer(model.images.size());
    for (const auto& image : model.images) { identity.integer(std::uint64_t(image.width)); identity.integer(std::uint64_t(image.height)); identity.bytes(image.rgba); }
    identity.text(race.level.generic_string()); identity.text(race.vehicle); identity.integer(race.laps);
    identity.vector(race.startFinish.a); identity.vector(race.startFinish.b); identity.integer(race.checkpoints.size());
    for (const auto& checkpoint : race.checkpoints) { identity.vector(checkpoint.a); identity.vector(checkpoint.b); }
    identity.integer(race.starts.size()); for (const auto& start : race.starts) { identity.vector(start.position); identity.number(start.yawDegrees); }
    identity.integer(data.heights.size()); for (const auto height : data.heights) identity.integer(std::uint64_t(height));
    identity.integer(data.course.size());
    for (const auto& sample : data.course) { identity.integer(std::uint64_t(sample.x)); identity.integer(std::uint64_t(sample.z)); identity.integer(std::uint64_t(sample.height)); }
    for (const auto value : data.straightA) identity.integer(std::uint64_t(value));
    for (const auto value : data.straightB) identity.integer(std::uint64_t(value));
    identity.integer(std::uint64_t(data.roadWidth)); identity.integer(data.quarter);
    return identity.finish();
}
void validateOptions(const ProceduralRaceOptions& options) {
    validateVehicleConfig(options.vehicle);
    if (!options.playerCount || options.playerCount > raceMaximumPlayers) throw std::invalid_argument("Procedural race player count must be between 1 and 8");
    if (!options.laps || options.laps > 1000) throw std::invalid_argument("Procedural race laps must be between 1 and 1000");
}
}

void validateProceduralRaceData(const ProceduralRaceData& data) {
    constexpr Integer heightLimit = 128*unit;
    if (data.heights.size() != std::size_t(gridSide*gridSide)) throw std::invalid_argument("Procedural race height grid must contain 201 by 201 samples");
    for (const auto height : data.heights)
        if (Integer(height)<-heightLimit || Integer(height)>heightLimit) throw std::invalid_argument("Procedural race terrain height exceeds 128 meters");
    if (data.course.size()<proceduralRaceMinimumCoursePoints || data.course.size()>proceduralRaceMaximumCoursePoints)
        throw std::invalid_argument("Procedural race course must contain between 128 and 1024 points");
    if (data.roadWidth<10*unit || data.roadWidth>20*unit || data.quarter>3)
        throw std::invalid_argument("Procedural race road width or starting heading is invalid");
    const auto point = [&](std::size_t i) { return Point{data.course[i].x,data.course[i].z}; };
    const auto coordinateLimit = halfExtent-data.roadWidth-25*unit;
    for (std::size_t i=0;i<data.course.size();++i) {
        const auto value=point(i);
        if (std::abs(value.x)>coordinateLimit || std::abs(value.z)>coordinateLimit ||
            Integer(data.course[i].height)<-heightLimit || Integer(data.course[i].height)>heightLimit)
            throw std::invalid_argument("Procedural race course sample exceeds its landscape bounds");
    }
    for (std::size_t i=0;i<data.course.size();++i) {
        const auto value=point(i), next=point((i+1)%data.course.size()), before=point((i+data.course.size()-1)%data.course.size());
        const auto edge=next-value, tangent=next-before;
        if (!dot(edge,edge) || dot(edge,edge)>25*unit*25*unit || !dot(tangent,tangent))
            throw std::invalid_argument("Procedural race course has a degenerate or excessively long segment");
    }
    const Point a{data.straightA[0],data.straightA[1]}, b{data.straightB[0],data.straightB[1]};
    if (a.x!=point(0).x || a.z!=point(0).z || b.x!=point(64).x || b.z!=point(64).z)
        throw std::invalid_argument("Procedural race straight must match its first course span");
    const auto direction=rotate({1,0},data.quarter), straight=b-a;
    const auto distance=dot(straight,direction);
    if (cross(straight,direction) || distance<32*unit)
        throw std::invalid_argument("Procedural race starting straight has an invalid direction or length");
    Integer previous=0;
    for (std::size_t i=0;i<=64;++i) {
        const auto offset=point(i)-a;
        const auto along=dot(offset,direction);
        if (cross(offset,direction) || (i && along<=previous) || along>distance || data.course[i].height!=data.course[0].height)
            throw std::invalid_argument("Procedural race starting span must be a level, ordered straight");
        previous=along;
    }
}

ProceduralRaceData generateProceduralRaceData(const ProceduralRaceOptions& options) {
    validateOptions(options);
    const auto track = makeTrack(options); const TrackIndex index(track); const auto terrain = makeTerrain(options.seed,track,index);
    ProceduralRaceData data;
    data.heights.reserve(terrain.heights.size());
    for (const auto height : terrain.heights) data.heights.push_back(static_cast<std::int32_t>(height));
    data.course.reserve(track.points.size());
    for (std::size_t i=0;i<track.points.size();++i)
        data.course.push_back({static_cast<std::int32_t>(track.points[i].x),static_cast<std::int32_t>(track.points[i].z),static_cast<std::int32_t>(track.heights[i])});
    data.straightA={static_cast<std::int32_t>(track.straightA.x),static_cast<std::int32_t>(track.straightA.z)};
    data.straightB={static_cast<std::int32_t>(track.straightB.x),static_cast<std::int32_t>(track.straightB.z)};
    data.roadWidth=static_cast<std::int32_t>(track.width); data.quarter=track.quarter;
    validateProceduralRaceData(data); return data;
}

ProceduralRace buildProceduralRace(const ProceduralRaceOptions& options, const ProceduralRaceData& data) {
    validateOptions(options); validateProceduralRaceData(data);
    Track track; track.width=data.roadWidth; track.quarter=data.quarter;
    track.straightA={data.straightA[0],data.straightA[1]}; track.straightB={data.straightB[0],data.straightB[1]};
    const auto spacing=Integer(std::ceil(options.vehicle.dimensions.z*float(unit)))+2*unit;
    if (length(track.straightB-track.straightA)<spacing*Integer(options.playerCount)+35*unit ||
        track.width<Integer(std::ceil(options.vehicle.dimensions.x*float(unit)))+4*unit)
        throw std::invalid_argument("Procedural race starting straight or road is too small for the selected car grid");
    for (const auto& sample : data.course) { track.points.push_back({sample.x,sample.z}); track.heights.push_back(sample.height); }
    Terrain terrain; terrain.heights.assign(data.heights.begin(),data.heights.end()); const TrackIndex index(track);
    ProceduralRace result; terrainMesh(result.model,terrain,track,index,options.seed); roadMesh(result.model,terrain,track);
    result.race = raceConfig(track,options); result.data=data; result.geometryFingerprint = fingerprint(result.model,result.race,data); return result;
}

ProceduralRace generateProceduralRace(const ProceduralRaceOptions& options) {
    return buildProceduralRace(options,generateProceduralRaceData(options));
}
} // namespace viewer
