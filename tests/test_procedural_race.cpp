#include "procedural_race.hpp"
#include "procedural_race_terrain.hpp"
#include "procedural_race_track.hpp"
#include "procedural_race_surface.hpp"
#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_precision.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Function> void rejects(Function function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void simpleCircuit(const std::vector<viewer::ProceduralRaceSample>& course) {
    const auto point = [&](std::size_t i) { return glm::i64vec2(course[i].x,course[i].z); };
    const auto side = [](glm::i64vec2 a, glm::i64vec2 b, glm::i64vec2 p) {
        const auto edge=b-a, offset=p-a; return edge.x*offset.y-edge.y*offset.x;
    };
    const auto between = [](glm::i64vec2 a, glm::i64vec2 b, glm::i64vec2 p) {
        return p.x>=std::min(a.x,b.x) && p.x<=std::max(a.x,b.x) && p.y>=std::min(a.y,b.y) && p.y<=std::max(a.y,b.y);
    };
    const auto opposite = [](std::int64_t a, std::int64_t b) { return (a<0 && b>0) || (a>0 && b<0); };
    for (std::size_t i=0;i<course.size();++i) for (std::size_t j=i+2;j<course.size();++j) {
        if (i==0 && j+1==course.size()) continue;
        const auto a=point(i),b=point((i+1)%course.size()),c=point(j),d=point((j+1)%course.size());
        const auto ac=side(a,b,c),ad=side(a,b,d),ca=side(c,d,a),cb=side(c,d,b);
        require(!(opposite(ac,ad) && opposite(ca,cb)) && !(ac==0 && between(a,b,c)) &&
                !(ad==0 && between(a,b,d)) && !(ca==0 && between(c,d,a)) && !(cb==0 && between(c,d,b)),
                "The dense Bezier course must form a closed circuit without crossings or self-touching");
    }
}
void unmodifiedTerrain(const viewer::ProceduralRaceData& data, std::uint32_t seed) {
    constexpr int unit=viewer::proceduralRaceUnitsPerMeter, side=viewer::proceduralRaceGridSide;
    require(data.heights.size()==std::size_t(side*side),"The complete canonical terrain grid must be retained");
    for (int z=0;z<side;++z) for (int x=0;x<side;++x) {
        const double worldX=-500+x*5, worldZ=-500+z*5;
        const auto expected=std::llround(viewer::procedural_race_detail::terrainHeight(seed,worldX,worldZ)*unit);
        require(data.heights[std::size_t(z*side+x)]==expected,
                "Canonical landscape samples must retain the original terrain heights for reconstruction outside the road corridor");
    }
}
double rawHeight(const viewer::ProceduralRaceData& data,double x,double z) {
    const double gx=(x+500)/5,gz=(z+500)/5;
    const int ix=std::min(199,int(gx)),iz=std::min(199,int(gz)),side=viewer::proceduralRaceGridSide;
    const auto at=[&](int dx,int dz) { return double(data.heights[std::size_t((iz+dz)*side+ix+dx)])/1024; };
    const double u=gx-ix,v=gz-iz;
    return v>=u?at(0,0)+(at(0,1)-at(0,0))*v+(at(1,1)-at(0,1))*u:
                at(0,0)+(at(1,0)-at(0,0))*u+(at(1,1)-at(1,0))*v;
}
void preservedLandscape(const viewer::ProceduralRace& generated) {
    const viewer::CollisionWorld collision(generated.model);
    const auto& data=generated.data;
    std::size_t samples=0;
    for (double z=-487.3;z<490;z+=25) for (double x=-486.7;x<490;x+=25) {
        const glm::dvec2 point{x,z}; double nearest=1e12;
        for (std::size_t i=0;i<data.course.size();++i) {
            const auto& p=data.course[i]; const auto& q=data.course[(i+1)%data.course.size()];
            const glm::dvec2 a=glm::dvec2(p.x,p.z)/1024.,b=glm::dvec2(q.x,q.z)/1024.,edge=b-a;
            nearest=std::min(nearest,glm::length(point-a-edge*std::clamp(glm::dot(point-a,edge)/glm::dot(edge,edge),0.,1.)));
        }
        if (nearest<double(data.roadWidth)/2048+3) continue;
        const auto hit=collision.groundAt(float(x),float(z),generated.model.boundsMin.y-1,generated.model.boundsMax.y+1,true);
        require(hit && std::abs(hit->height-rawHeight(data,x,z))<.0011,
                "Hillside geometry outside the road and its two-meter shoulders must stay unchanged");
        ++samples;
    }
    require(samples>1000,"Landscape preservation must cover the surrounding mountains across the map");
}
void smoothProfile() {
    viewer::ProceduralRaceData data;
    for (int i=0;i<256;++i) {
        const double angle=i*2*3.14159265358979323846/256;
        data.course.push_back({std::int32_t(std::llround(80*std::cos(angle)*1024)),
                               std::int32_t(std::llround(80*std::sin(angle)*1024)),
                               std::int32_t(std::llround((5*std::sin(angle)+.8*std::sin(16*angle))*1024))});
    }
    const auto original=data.course;
    viewer::procedural_race_detail::smoothRaceRoadProfile(data);
    double rawRoughness=0,gradedRoughness=0;
    int minimum=INT32_MAX,maximum=INT32_MIN;
    for (std::size_t i=0;i<data.course.size();++i) {
        const auto before=(i+data.course.size()-1)%data.course.size(),next=(i+1)%data.course.size();
        rawRoughness+=std::abs(original[before].height-2*original[i].height+original[next].height);
        gradedRoughness+=std::abs(data.course[before].height-2*data.course[i].height+data.course[next].height);
        minimum=std::min(minimum,data.course[i].height); maximum=std::max(maximum,data.course[i].height);
    }
    require(gradedRoughness<rawRoughness*.1,"Road smoothing must remove short bumps all the way around the closed loop");
    require(maximum-minimum>8*1024,"Road smoothing must retain gradual climbs and descents");
}
std::vector<std::array<std::int32_t,2>> contourControls(const viewer::ProceduralRace& generated,
                                                     const viewer::ProceduralRaceOptions& options) {
    const auto track=viewer::procedural_race_detail::generateContourRaceTrack(generated.data.heights,options);
    require(track.controls.size()==20,"Default must choose exactly twenty contour control points");
    const auto repeated=viewer::procedural_race_detail::generateContourRaceTrack(generated.data.heights,options);
    require(track.controls==repeated.controls && track.points==repeated.points,
            "The same terrain, car and seed must reproduce the control selection and Bezier course");
    require(track.points.size()==generated.data.course.size(),"The published course must retain the selected Bezier samples");
    for (std::size_t i=0;i<track.points.size();++i)
        require(track.points[i][0]==generated.data.course[i].x && track.points[i][1]==generated.data.course[i].z,
                "The published course differs from the authority's selected Bezier track");
    const auto [minimum,maximum]=std::minmax_element(generated.data.heights.begin(),generated.data.heights.end());
    const double plane=(double(*minimum)+double(*maximum))/(2*viewer::proceduralRaceUnitsPerMeter);
    for (const auto& control:track.controls)
        require(std::abs(rawHeight(generated.data,double(control[0])/1024,double(control[1])/1024)-plane)<.0021,
                "Controls must be chosen on the original landscape contour before local road grading");
    return track.controls;
}
void orderedLayout(const viewer::ProceduralRaceData& data, const viewer::RaceScenarioConfig& race,
                   const viewer::VehicleConfig& vehicle) {
    std::vector<glm::dvec2> points;
    std::vector<double> distances{0};
    for (const auto& sample:data.course)
        points.push_back(glm::dvec2(sample.x,sample.z)/double(viewer::proceduralRaceUnitsPerMeter));
    for (std::size_t i=0;i<points.size();++i)
        distances.push_back(distances.back()+glm::length(points[(i+1)%points.size()]-points[i]));
    struct Projection { double distance=0; glm::dvec2 forward{0}; };
    const auto project=[&](glm::dvec2 position) {
        Projection closest;
        double best=std::numeric_limits<double>::max();
        for (std::size_t i=0;i<points.size();++i) {
            const auto edge=points[(i+1)%points.size()]-points[i];
            const auto fraction=std::clamp(glm::dot(position-points[i],edge)/glm::dot(edge,edge),0.,1.);
            const auto offset=position-(points[i]+edge*fraction);
            const auto square=glm::dot(offset,offset);
            if (square<best) {
                best=square;
                closest={distances[i]+fraction*glm::length(edge),glm::normalize(edge)};
            }
        }
        return closest;
    };
    const auto gateLocation=[&](const viewer::RaceGate& gate) {
        const auto location=project((glm::dvec2(gate.a)+glm::dvec2(gate.b))*.5);
        const auto edge=glm::dvec2(gate.b)-glm::dvec2(gate.a);
        require(edge.x*location.forward.y-edge.y*location.forward.x>0,
                "Gate endpoint order must count forward travel along the actual dense course");
        return location.distance;
    };
    const auto finish=gateLocation(race.startFinish), length=distances.back();
    double previous=0;
    for (const auto& gate:race.checkpoints) {
        const auto distance=std::fmod(gateLocation(gate)-finish+length,length);
        require(distance>previous && distance<length,"Checkpoints must follow course order before the finish");
        previous=distance;
    }
    previous=0;
    for (const auto& start:race.starts) {
        const auto location=project(glm::dvec2(start.position));
        const auto behind=std::fmod(finish-location.distance+length,length);
        require(behind>previous+vehicle.dimensions.z*.5 && behind<length*.5,
                "Starting slots must follow the curved approach behind the finish in stable grid order");
        const auto yaw=glm::radians(double(start.yawDegrees));
        require(glm::dot(location.forward,glm::dvec2(std::cos(yaw),std::sin(yaw)))>.95,
                "Each starting car must face forward along its local course tangent");
        previous=behind;
    }
}
void geometry(const viewer::ProceduralRace& generated, const viewer::VehicleConfig& vehicle, std::uint32_t seed) {
    const auto& model = generated.model; const auto& race = generated.race;
    unmodifiedTerrain(generated.data,seed);
    preservedLandscape(generated);
    simpleCircuit(generated.data.course);
    orderedLayout(generated.data,race,vehicle);
    require(model.boundsMax.x-model.boundsMin.x == 1000 && model.boundsMax.z-model.boundsMin.z == 1000,
            "Procedural landscape must cover its full kilometer-square level");
    require(model.boundsMax.y-model.boundsMin.y > 25, "The warped gradient terrain needs substantial elevation variation");
    require(model.draws.size() >= 2 && model.draws[0].name == "terrain" && model.draws[1].name.rfind("roads_",0) == 0 && model.draws[1].terrainOverlay,
            "Terrain and fitted road draws must preserve collision/minimap classification");
    require(model.images.size()==1 && model.images[0].width>=2 && model.images[0].height>=2 &&
            model.images[0].rgba.size()==std::size_t(model.images[0].width*model.images[0].height*4) &&
            model.materials.at(std::size_t(model.primitives[0].material)).baseColorTexture>=0,
            "The generated terrain needs embedded whole-map imagery");
    double roadArea = 0;
    for (std::size_t primitive = 0; primitive < model.primitives.size(); ++primitive) {
        const auto& mesh = model.primitives[primitive];
        require(mesh.indices.size()%3==0,"Generated surfaces must contain triangles");
        for (const auto& vertex : mesh.vertices) {
            for (int axis = 0; axis < 3; ++axis)
                require(std::isfinite(vertex.position[axis]) && vertex.position[axis]*1024 == std::round(vertex.position[axis]*1024) &&
                        vertex.position[axis]>=model.boundsMin[axis] && vertex.position[axis]<=model.boundsMax[axis],
                        "Generated positions must be finite binary-quantized coordinates within actual model bounds");
            require(std::isfinite(vertex.normal.x) && std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
                    std::abs(glm::length(vertex.normal)-1)<.0001f,"Generated lighting normals are invalid");
            require(vertex.uv.x>=0 && vertex.uv.x<=1 && vertex.uv.y>=0 && vertex.uv.y<=1,
                    "Whole-map texture coordinates must stay inside the image");
        }
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto a = mesh.vertices.at(mesh.indices[i]).position, b = mesh.vertices.at(mesh.indices[i+1]).position,
                       c = mesh.vertices.at(mesh.indices[i+2]).position;
            const auto face = glm::cross(b-a,c-a);
            require(face.y>0,"Generated ground triangles must have consistent upward winding");
            if (primitive) roadArea += double(face.y)*.5;
        }
    }
    require(roadArea>10000 && roadArea<60000,"The closed track needs a finite, usable road width");
    const viewer::CollisionWorld collision(model);
    auto roadModel = model; roadModel.draws.erase(roadModel.draws.begin());
    const viewer::CollisionWorld roadCollision(roadModel,{},nullptr,true);
    const auto ground = [&](float x, float z) {
        const auto value = collision.groundAt(x,z,model.boundsMin.y-1,model.boundsMax.y+1,true);
        require(value.has_value(),"Generated road/grid positions lost terrain support"); return *value;
    };
    for (std::size_t i=0;i<generated.data.course.size();++i) {
        const auto& point=generated.data.course[i];
        const auto hit=ground(float(point.x)/1024,float(point.z)/1024);
        require(std::abs(float(point.height)/1024-hit.height)<.0011f,
                "Smoothed course heights must agree with the actual drivable collision surface");
        const auto& before=generated.data.course[(i+generated.data.course.size()-1)%generated.data.course.size()];
        const auto& next=generated.data.course[(i+1)%generated.data.course.size()];
        const glm::vec2 forward=glm::normalize(glm::vec2(float(next.x)-before.x,float(next.z)-before.z));
        const glm::vec2 side(-forward.y,forward.x);
        for (const float offset:{-.45f, .45f}) {
            const auto position=glm::vec2(float(point.x)/1024,float(point.z)/1024)+side*(offset*float(generated.data.roadWidth)/1024);
            const auto crossHeight=ground(position.x,position.y).height;
            require(std::abs(crossHeight-float(point.height)/1024)<.004f,
                    "Every road cross-section must stay level across its width, including at the loop seam");
        }
        const auto distance=std::hypot(double(next.x)-point.x,double(next.z)-point.z);
        require(std::abs(double(next.height)-point.height)<=.08*distance+1.01,
                "The smoothed road profile must limit climbs and descents to eight percent");
    }
    for (const auto& vertex : model.primitives[1].vertices) {
        const auto hit = ground(vertex.position.x,vertex.position.z);
        require(std::abs(vertex.position.y-hit.height-4.f/1024)<.0007f,
                "The rendered asphalt and graded collision surface must agree, including both road edges");
    }
    require(race.starts.size()==8 && race.checkpoints.size()>=3,"Procedural races need the full starting grid and ordered gates");
    float minimumStartHeight=std::numeric_limits<float>::max(), maximumStartHeight=std::numeric_limits<float>::lowest();
    for (std::size_t i = 0; i < race.starts.size(); ++i) {
        const auto& start = race.starts[i]; const auto hit = ground(start.position.x,start.position.y);
        minimumStartHeight=std::min(minimumStartHeight,hit.height); maximumStartHeight=std::max(maximumStartHeight,hit.height);
        const auto rotation = glm::angleAxis(glm::radians(-90.f-start.yawDegrees),glm::vec3(0,1,0));
        const int across=std::max(1,int(std::ceil(vehicle.dimensions.x/.25f))), along=std::max(1,int(std::ceil(vehicle.dimensions.z/.25f)));
        for (int column=0;column<=across;++column)
            for (int row=0;row<=along;++row) {
                const float x=vehicle.dimensions.x*(float(column)/across-.5f), z=vehicle.dimensions.z*(float(row)/along-.5f);
                const auto point = glm::vec3(start.position.x,0,start.position.y)+rotation*glm::vec3(x,0,z);
                const auto supported = ground(point.x,point.z);
                const auto road = roadCollision.groundAt(point.x,point.z,model.boundsMin.y-1,model.boundsMax.y+1,true);
                require(road && std::abs(road->height-supported.height-4.f/1024)<.0007f,
                        "The complete selected-car footprint must stay on the graded road surface at every grid slot");
            }
    }
    if (seed==42) {
        std::cout << "smoothed seed42 starting height range: " << maximumStartHeight-minimumStartHeight << " m\n";
    }
}
viewer::ProceduralRaceData canonicalFixture() {
    constexpr int unit=viewer::proceduralRaceUnitsPerMeter;
    viewer::ProceduralRaceData data;
    data.heights.assign(viewer::proceduralRaceGridSide*viewer::proceduralRaceGridSide,0);
    data.roadWidth=10*unit;
    for (int i=0;i<32;++i) data.course.push_back({-80*unit+5*unit*i,-80*unit,0});
    for (int i=0;i<32;++i) data.course.push_back({80*unit,-80*unit+5*unit*i,0});
    for (int i=0;i<32;++i) data.course.push_back({80*unit-5*unit*i,80*unit,0});
    for (int i=0;i<32;++i) data.course.push_back({-80*unit,80*unit-5*unit*i,0});
    data.startFinish={{75,-80},{85,-80}};
    data.checkpoints={{{75,0},{85,0}},{{0,75},{0,85}},{{-75,0},{-85,0}},{{0,-75},{0,-85}}};
    for (int i=0;i<8;++i) data.starts.push_back({{60.f-8*i,-80},0});
    return data;
}
void canonicalChecks() {
    constexpr int unit=viewer::proceduralRaceUnitsPerMeter, side=viewer::proceduralRaceGridSide;
    const viewer::ProceduralRaceOptions options;
    const auto data=canonicalFixture(); viewer::validateProceduralRaceData(data);
    const auto original=viewer::buildProceduralRace(options,data);
    require(original.geometryFingerprint=="141141971917387441d255d79aba5be27835b03b5c9559c941fe61695106b6d5",
            "Canonical reconstruction changed or differs across platforms");
    require(original.data.heights==data.heights && original.data.course.size()==data.course.size(),
            "Reconstruction must retain the authoritative canonical samples");
    require(viewer::buildProceduralRace(options,data).geometryFingerprint==original.geometryFingerprint,
            "Reconstructing canonical data must produce identical complete content");
    std::cout << "canonical reconstruction: " << original.geometryFingerprint << '\n';
    auto changed=data; changed.heights.front()=1;
    const auto modified=viewer::buildProceduralRace(options,changed);
    require(modified.geometryFingerprint!=original.geometryFingerprint &&
            modified.model.primitives.front().vertices.front().position.y==1.f/unit,
            "Changing an authoritative height must change emitted geometry and its hash");
    changed=data; changed.course[100].x+=1;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Changing an authoritative course sample must change its complete content identity");
    changed=data; changed.course[100].height+=1;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Canonical course metadata must be covered by the complete content identity");
    changed=data; changed.course[1].height=1;
    viewer::validateProceduralRaceData(changed);
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Canonical course samples must accept and preserve varying terrain heights");
    changed=data; changed.startFinish.a.x+=.125f;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Authority-supplied finish geometry must be part of the content identity");
    changed=data; changed.checkpoints.front().a.x+=.125f;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Authority-supplied checkpoint geometry must be part of the content identity");
    changed=data; changed.starts.front().position.x+=.125f;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Authority-supplied starting positions must be part of the content identity");
    changed=data; changed.starts.front().yawDegrees=1;
    require(viewer::buildProceduralRace(options,changed).geometryFingerprint!=original.geometryFingerprint,
            "Authority-supplied starting headings must be part of the content identity");
    // At the block-checkerboard junction both central height derivatives span
    // 256 m. Their squared normal components exceed signed int64 in total.
    changed=data;
    for (int z=0;z<side;++z) for (int x=0;x<side;++x) changed.heights[std::size_t(z*side+x)]=((x/100+z/100)%2?1:-1)*128*unit;
    const auto extremes=viewer::buildProceduralRace(options,changed);
    for (const auto& vertex : extremes.model.primitives.front().vertices)
        require(std::isfinite(vertex.normal.x) && std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
                std::abs(glm::length(vertex.normal)-1)<.0001f,"Bounded extreme height grids must reconstruct without normal overflow");
    const auto invalid=[&](viewer::ProceduralRaceData value) {
        rejects([&]{viewer::validateProceduralRaceData(value);},"Malformed canonical terrain data was accepted");
        rejects([&]{viewer::buildProceduralRace(options,value);},"Reconstruction used malformed canonical terrain data");
    };
    changed=data; changed.heights.pop_back(); invalid(changed);
    changed=data; changed.heights.front()=INT32_MIN; invalid(changed);
    changed=data; changed.heights.front()=128*unit+1; invalid(changed);
    changed=data; changed.course.resize(viewer::proceduralRaceMaximumCoursePoints+1); invalid(changed);
    changed=data; changed.course.resize(viewer::proceduralRaceMinimumCoursePoints-1); invalid(changed);
    changed=data; changed.course[1].x=changed.course[1].z=INT32_MIN; invalid(changed);
    changed=data; changed.course[100].height=INT32_MIN; invalid(changed);
    changed=data; changed.course[1]=changed.course.front(); invalid(changed);
    changed=data; changed.course[2]=changed.course.front(); invalid(changed);
    changed=data; changed.roadWidth=INT32_MAX; invalid(changed);
    changed=data; changed.startFinish.a=changed.startFinish.b; invalid(changed);
    changed=data; changed.startFinish.a.x=std::numeric_limits<float>::quiet_NaN(); invalid(changed);
    changed=data; changed.checkpoints.clear(); invalid(changed);
    changed=data; changed.checkpoints.resize(viewer::proceduralRaceMaximumCheckpoints+1,data.checkpoints.front()); invalid(changed);
    changed=data; changed.checkpoints.front().a.y=std::numeric_limits<float>::infinity(); invalid(changed);
    changed=data; changed.checkpoints.front().a=changed.checkpoints.front().b; invalid(changed);
    changed=data; changed.starts.clear(); invalid(changed);
    changed=data; changed.starts.resize(viewer::raceMaximumPlayers+1,data.starts.front()); invalid(changed);
    changed=data; changed.starts.front().position.x=std::numeric_limits<float>::quiet_NaN(); invalid(changed);
    changed=data; changed.starts.front().yawDegrees=std::numeric_limits<float>::infinity(); invalid(changed);
    changed=data; changed.starts.front().yawDegrees=181; invalid(changed);
    changed=data; changed.starts.pop_back();
    rejects([&]{viewer::buildProceduralRace(options,changed);},"Reconstruction accepted a grid with a different negotiated player count");
    auto wide=options; wide.vehicle.dimensions.x=10;
    rejects([&]{viewer::buildProceduralRace(wide,data);},"Reconstruction accepted a car wider than the canonical road");
}
}

int main(int argc, char** argv) {
    try {
        require(viewer::dataSha256("")=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                "Canonical content hashing disagrees with SHA256");
        require(viewer::dataSha256("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                "Canonical content hashing disagrees with SHA256");
        smoothProfile();
        canonicalChecks();
        viewer::ProceduralRaceOptions options;
        std::string firstIdentity;
        std::vector<std::array<std::int32_t,2>> firstControls;
        for (const auto seed : {0u,42u,UINT32_MAX}) {
            options.seed=seed;
            const auto generated=viewer::generateProceduralRace(options);
            geometry(generated,options.vehicle,options.seed);
            const auto controls=contourControls(generated,options);
            if (firstControls.empty()) firstControls=controls;
            else require(controls!=firstControls,"Different seeds must select different contour controls");
            require(generated.geometryFingerprint.size()==64 && generated.geometryFingerprint!=firstIdentity,
                    "Different seeds must create different canonical landscapes and circuits");
            if (!seed) firstIdentity=generated.geometryFingerprint;
            require(viewer::generateProceduralRace(options).geometryFingerprint==generated.geometryFingerprint,
                    "A seed must recreate the complete native geometry and race exactly");
            const auto replica=viewer::buildProceduralRace(options,generated.data);
            require(replica.geometryFingerprint==generated.geometryFingerprint && replica.data.heights==generated.data.heights,
                    "A client must reconstruct authority terrain and complete content exactly from canonical samples");
            std::cout << "seed " << seed << ": " << generated.geometryFingerprint << '\n';
        }
        if (argc>1) for (const auto* name : {"toyota_corolla_1999.toml","mercedes_benz_s_500_1995.toml","japanese_kei_truck_1990s.toml"}) {
            options.vehicle=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/name);
            options.seed=42;
            const auto generated=viewer::generateProceduralRace(options);
            geometry(generated,options.vehicle,options.seed);
        }
        if (argc>1) {
            const auto defaultCar=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/"toyota_corolla_1999.toml");
            const auto longCar=viewer::loadVehicleConfig(std::filesystem::path(argv[1])/"mercedes_benz_s_500_1995.toml");
            for (std::uint32_t sample=0;sample<24;++sample) {
                options.seed=sample*0x9e3779b9u;
                options.vehicle=sample%2?longCar:defaultCar;
                std::cout << "checking seed " << options.seed << std::endl;
                geometry(viewer::generateProceduralRace(options),options.vehicle,options.seed);
            }
        }
        options.laps=0; rejects([&]{viewer::generateProceduralRace(options);},"Zero-lap procedural races were accepted");
        options.laps=3; options.playerCount=9; rejects([&]{viewer::generateProceduralRace(options);},"Unbounded procedural starting grids were accepted");
        std::cout << "Smoothed level road, preserved hillsides, collision support, canonical identity and full car grids passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
