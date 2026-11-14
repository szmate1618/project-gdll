#include "procedural_race.hpp"
#include "procedural_race_terrain.hpp"
#include "procedural_race_track.hpp"
#include "procedural_race_surface.hpp"
#include "procedural_race_geometry.hpp"
#include "file_fingerprint.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
using namespace procedural_race_detail;
std::uint32_t hash(std::uint32_t value) {
    value ^= value>>16; value *= 0x7feb352du; value ^= value>>15; value *= 0x846ca68bu; return value^(value>>16);
}
Integer landscapeHeight(std::uint32_t seed, Point point) {
    return std::llround(procedural_race_detail::terrainHeight(seed,double(point.x)/unit,double(point.z)/unit)*unit);
}
struct Track {
    std::vector<Point> points;
    Integer width = 10*unit;
};
class TrackIndex {
public:
    explicit TrackIndex(const Track& track) : track_(track), buckets_(32*32) {
        const auto reach = track.width/2;
        for (std::size_t i = 0; i < track.points.size(); ++i) {
            const auto a = track.points[i], b = track.points[(i+1)%track.points.size()];
            for (int z = index(std::min(a.z,b.z)-reach); z <= index(std::max(a.z,b.z)+reach); ++z)
                for (int x = index(std::min(a.x,b.x)-reach); x <= index(std::max(a.x,b.x)+reach); ++x) buckets_[std::size_t(z*32+x)].push_back(i);
        }
    }
    Integer nearestDistanceSquared(Point point) const {
        auto result = std::numeric_limits<Integer>::max();
        for (const auto i : buckets_[std::size_t(index(point.z)*32+index(point.x))]) {
            const auto a = track_.points[i], delta = track_.points[(i+1)%track_.points.size()]-a;
            const auto denominator = dot(delta,delta);
            const auto t = std::clamp(divide(dot(point-a,delta)*fixed,denominator),Integer(0),fixed);
            const auto d = point-mix(a,a+delta,t); const auto distance = dot(d,d);
            result = std::min(result,distance);
        }
        return result;
    }
private:
    static int index(Integer value) { return int(std::clamp((value+512*unit)/(32*unit),Integer(0),Integer(31))); }
    const Track& track_;
    std::vector<std::vector<std::size_t>> buckets_;
};
Terrain makeTerrain(std::uint32_t seed) {
    Terrain terrain; terrain.heights.reserve(gridSide*gridSide);
    for (int z = 0; z < gridSide; ++z) for (int x = 0; x < gridSide; ++x) {
        terrain.heights.push_back(landscapeHeight(seed,terrain.point(x,z)));
    }
    return terrain;
}
void terrainMesh(Model& model, const Terrain& terrain, const Track& track, const TrackIndex& index, std::uint32_t seed) {
    ImageData image; image.width = image.height = imageSide; image.rgba.reserve(imageSide*imageSide*4);
    for (int z = 0; z < imageSide; ++z) for (int x = 0; x < imageSide; ++x) {
        const Point p{-halfExtent+Integer(x)*2*halfExtent/(imageSide-1),-halfExtent+Integer(z)*2*halfExtent/(imageSide-1)};
        const auto variation = int(hash(seed^std::uint32_t(x*991+z*7919))%15)-7;
        const auto elevation = terrain.sample(p)/unit;
        std::array<int,3> color{{83+variation+int(elevation/3),112+variation+int(elevation/4),58+variation+int(elevation/4)}};
        if (index.nearestDistanceSquared(p) <= (track.width/2)*(track.width/2)) color = {{47,49,48}};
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
RaceScenarioConfig raceConfig(const ProceduralRaceData& data, const ProceduralRaceOptions& options) {
    RaceScenarioConfig race;
    race.level = "generated-terrain.glb"; race.vehicle = options.vehicle.id; race.laps = options.laps;
    race.startFinish = data.startFinish; race.checkpoints = data.checkpoints; race.starts = data.starts;
    validateRaceScenarioConfig(race);
    return race;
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
    identity.integer(std::uint64_t(data.roadWidth));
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
        throw std::invalid_argument("Procedural race course must contain between 128 and 1536 points");
    if (data.roadWidth<10*unit || data.roadWidth>20*unit)
        throw std::invalid_argument("Procedural race road width is invalid");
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
    const auto validCoordinate = [](float value) {
        return std::isfinite(value) && std::abs(value)<=500 && value*1024==std::round(value*1024);
    };
    const auto validPoint = [&](glm::vec2 value) { return validCoordinate(value.x) && validCoordinate(value.y); };
    const auto validGate = [&](const RaceGate& value) { return validPoint(value.a) && validPoint(value.b); };
    if (!validGate(data.startFinish) || data.checkpoints.empty() || data.checkpoints.size()>proceduralRaceMaximumCheckpoints ||
        data.starts.empty() || data.starts.size()>raceMaximumPlayers)
        throw std::invalid_argument("Procedural race gates or starting grid are invalid");
    for (const auto& checkpoint : data.checkpoints)
        if (!validGate(checkpoint)) throw std::invalid_argument("Procedural race checkpoint exceeds its terrain bounds");
    for (const auto& start : data.starts)
        if (!validPoint(start.position) || !std::isfinite(start.yawDegrees) || std::abs(start.yawDegrees)>180 ||
            start.yawDegrees*1024!=std::round(start.yawDegrees*1024))
            throw std::invalid_argument("Procedural race starting pose must use finite canonical coordinates and heading");
    RaceScenarioConfig layout;
    layout.level="generated-terrain.glb"; layout.vehicle="prototype";
    layout.startFinish=data.startFinish; layout.checkpoints=data.checkpoints; layout.starts=data.starts;
    validateRaceScenarioConfig(layout);
}

ProceduralRaceData generateProceduralRaceData(const ProceduralRaceOptions& options) {
    validateOptions(options);
    const auto terrain = makeTerrain(options.seed);
    ProceduralRaceData data;
    data.heights.assign(terrain.heights.begin(),terrain.heights.end());
    const auto track = procedural_race_detail::generateContourRaceTrack(data.heights,options);
    data.course.reserve(track.points.size());
    for (const auto& point : track.points)
        data.course.push_back({point[0],point[1],static_cast<std::int32_t>(terrain.sample({point[0],point[1]}))});
    data.roadWidth=static_cast<std::int32_t>(std::max(10*unit,Integer(std::ceil(options.vehicle.dimensions.x*float(unit)))+4*unit));
    data.startFinish=track.startFinish; data.checkpoints=track.checkpoints; data.starts=track.starts;
    procedural_race_detail::smoothRaceRoadProfile(data);
    validateProceduralRaceData(data);
    return data;
}

ProceduralRace buildProceduralRace(const ProceduralRaceOptions& options, const ProceduralRaceData& data) {
    validateOptions(options); validateProceduralRaceData(data);
    Track track; track.width=data.roadWidth;
    if (data.starts.size()!=options.playerCount ||
        track.width<Integer(std::ceil(options.vehicle.dimensions.x*float(unit)))+4*unit)
        throw std::invalid_argument("Procedural race grid size or road width does not match the selected players and car");
    for (const auto& sample : data.course) track.points.push_back({sample.x,sample.z});
    Terrain terrain; terrain.heights.assign(data.heights.begin(),data.heights.end()); const TrackIndex index(track);
    ProceduralRace result; terrainMesh(result.model,terrain,track,index,options.seed);
    procedural_race_detail::gradeRaceRoadSurface(result.model,data);
    result.race = raceConfig(data,options); result.data=data; result.geometryFingerprint = fingerprint(result.model,result.race,data); return result;
}

ProceduralRace generateProceduralRace(const ProceduralRaceOptions& options) {
    return buildProceduralRace(options,generateProceduralRaceData(options));
}
} // namespace viewer
