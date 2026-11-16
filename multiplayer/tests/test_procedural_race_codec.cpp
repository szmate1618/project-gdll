#include "protocol.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char* message) {
    try { run(); }
    catch (const std::bad_alloc&) { throw std::runtime_error("Malformed terrain attempted an unbounded allocation"); }
    catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
viewer::ProceduralRaceData terrain() {
    constexpr auto unit=viewer::proceduralRaceUnitsPerMeter;
    viewer::ProceduralRaceData data;
    data.heights.assign(viewer::proceduralRaceGridSide*viewer::proceduralRaceGridSide,-unit);
    data.heights[0]=-1; data.heights[1]=0; data.heights[2]=1;
    data.heights[3]=-128*unit; data.heights.back()=128*unit;
    // Maximum-size rectangle, with no repeated closing endpoint. The generic
    // layout deliberately has fractional coordinates and non-cardinal headings.
    constexpr int perSide=int(viewer::proceduralRaceMaximumCoursePoints/4);
    for (int i=0;i<perSide;++i) data.course.push_back({-80*unit+i*160*unit/perSide,-80*unit,-unit});
    for (int i=0;i<perSide;++i) data.course.push_back({80*unit,-80*unit+i*160*unit/perSide,-unit});
    for (int i=0;i<perSide;++i) data.course.push_back({80*unit-i*160*unit/perSide,80*unit,-unit});
    for (int i=0;i<perSide;++i) data.course.push_back({-80*unit,80*unit-i*160*unit/perSide,-unit});
    data.roadWidth=10*unit;
    data.startFinish={{-67.25f,-74.5f},{-68.5f,-85.25f}};
    for (std::size_t i=0;i<viewer::proceduralRaceMaximumCheckpoints;++i) {
        const float x=-60+float(i)*1.5f;
        data.checkpoints.push_back({{x,-5.5f},{x,5.5f}});
    }
    data.checkpoints.front().a.x=-0.f; data.checkpoints.front().b.x=0.f;
    for (std::size_t i=0;i<viewer::raceMaximumPlayers;++i)
        data.starts.push_back({{-75+float(i)*6.25f,-80.125f+float(i)*.0625f},-37.25f+float(i)/unit});
    data.starts[0].yawDegrees=-0.f; data.starts[1].yawDegrees=180; data.starts[2].yawDegrees=-180;
    viewer::validateProceduralRaceData(data);
    return data;
}
SessionSettings settings() {
    SessionSettings result;
    result.raceMode=true; result.proceduralRace.emplace(); result.proceduralRace->vehicle="prototype";
    result.proceduralRaceData=terrain(); result.trees=result.forests=false;
    return result;
}
SessionSettings decoded(const std::vector<std::uint8_t>& bytes) {
    return std::get<SessionSettings>(decode(bytes.data(),bytes.size()));
}
void integer(std::vector<std::uint8_t>& bytes,std::size_t offset,std::uint32_t value) {
    for (int i=0;i<4;++i) bytes.at(offset+std::size_t(i))=static_cast<std::uint8_t>(value>>(i*8));
}
std::uint32_t signedBits(std::int32_t value) {
    return value<0?static_cast<std::uint32_t>(-std::int64_t(value)*2-1):static_cast<std::uint32_t>(value)*2;
}
std::uint32_t floatBits(float value) {
    std::uint32_t bits=0; std::memcpy(&bits,&value,sizeof(bits)); return bits;
}
bool identical(float a,float b) { return floatBits(a)==floatBits(b); }
bool identical(glm::vec2 a,glm::vec2 b) { return identical(a.x,b.x) && identical(a.y,b.y); }
bool identical(const viewer::RaceGate& a,const viewer::RaceGate& b) { return identical(a.a,b.a) && identical(a.b,b.b); }
struct Offsets { std::size_t players,present,heightsCount,heights,courseCount,course,roadWidth,finish,checkpointCount,checkpoints,startCount,starts,world; };
Offsets offsets(const SessionSettings& value) {
    // Nine-byte message header, string16 session key, race/arena/campaign/descriptor flags,
    // four uint32 descriptor fields, then string16 vehicle ID.
    const auto players=9+2+value.sessionLevel.size()+4+12;
    const auto present=9+2+value.sessionLevel.size()+4+16+2+value.proceduralRace->vehicle.size();
    const auto heightsCount=present+1, heights=heightsCount+4;
    const auto courseCount=heights+value.proceduralRaceData->heights.size()*4, course=courseCount+4;
    const auto roadWidth=course+value.proceduralRaceData->course.size()*12, finish=roadWidth+4;
    const auto checkpointCount=finish+16, checkpoints=checkpointCount+4;
    const auto startCount=checkpoints+value.proceduralRaceData->checkpoints.size()*16, starts=startCount+4;
    return {players,present,heightsCount,heights,courseCount,course,roadWidth,finish,checkpointCount,checkpoints,startCount,starts,starts+value.proceduralRaceData->starts.size()*12};
}
void roundtrip() {
    const auto source=settings(); const auto bytes=encode(source); const auto copy=decoded(bytes);
    require(bytes.size()<=maxMessageBytes && bytes.size()>175*1024,
        "The full canonical terrain/course must fit the existing message budget");
    require(copy.proceduralRace && copy.proceduralRaceData && copy.proceduralRace->version==viewer::proceduralRaceVersion,
        "Canonical terrain discovery lost its generator descriptor");
    const auto& original=*source.proceduralRaceData; const auto& restored=*copy.proceduralRaceData;
    require(original.course.size()==viewer::proceduralRaceMaximumCoursePoints &&
        original.checkpoints.size()==viewer::proceduralRaceMaximumCheckpoints && original.starts.size()==viewer::raceMaximumPlayers,
        "Codec budget fixture must exercise the maximum course, checkpoint and starting layout");
    require(restored.heights==original.heights && restored.course.size()==original.course.size() &&
        restored.roadWidth==original.roadWidth && identical(restored.startFinish,original.startFinish) &&
        restored.checkpoints.size()==original.checkpoints.size() && restored.starts.size()==original.starts.size(),
        "Canonical terrain metadata or signed heights changed on the wire");
    for (std::size_t i=0;i<original.course.size();++i)
        require(restored.course[i].x==original.course[i].x && restored.course[i].z==original.course[i].z &&
            restored.course[i].height==original.course[i].height,"Canonical course samples changed on the wire");
    for (std::size_t i=0;i<original.checkpoints.size();++i)
        require(identical(restored.checkpoints[i],original.checkpoints[i]),"Canonical checkpoint float bits changed on the wire");
    for (std::size_t i=0;i<original.starts.size();++i)
        require(identical(restored.starts[i].position,original.starts[i].position) &&
            identical(restored.starts[i].yawDegrees,original.starts[i].yawDegrees),"Canonical start position or heading float bits changed on the wire");
    const auto at=offsets(source);
    require(bytes.at(at.heights)==1 && bytes.at(at.heights+1)==0 && bytes.at(at.heights+2)==0 && bytes.at(at.heights+3)==0 &&
        bytes.at(at.heights+8)==2 && bytes.at(at.heights+9)==0,
        "Signed terrain samples must use canonical little-endian zigzag values");
    for (std::size_t byte=0;byte<4;++byte)
        require(bytes.at(at.finish+byte)==static_cast<std::uint8_t>(floatBits(original.startFinish.a.x)>>(byte*8)),
            "Canonical layout floats must preserve their little-endian IEEE bits");
    auto minimum=source;
    minimum.proceduralRace->players=1;
    minimum.proceduralRaceData->checkpoints.resize(1); minimum.proceduralRaceData->starts.resize(1);
    const auto single=decoded(encode(minimum));
    require(single.proceduralRaceData->checkpoints.size()==1 && single.proceduralRaceData->starts.size()==1,
        "Canonical layout lower bounds must support one checkpoint and one starting position");
    std::cout<<"Maximum canonical race settings: "<<bytes.size()<<" bytes\n";
}
void malformed() {
    const auto source=settings(); const auto valid=encode(source); const auto at=offsets(source);
    for (const auto count : {0u,1u,static_cast<std::uint32_t>(source.proceduralRaceData->heights.size()+1),UINT32_MAX}) {
        auto bytes=valid; integer(bytes,at.heightsCount,count);
        rejects([&]{decoded(bytes);},"Malformed canonical grid shape was accepted");
    }
    for (const auto count : {0u,1u,static_cast<std::uint32_t>(viewer::proceduralRaceMaximumCoursePoints+1),UINT32_MAX}) {
        auto bytes=valid; integer(bytes,at.courseCount,count);
        rejects([&]{decoded(bytes);},"Malformed canonical course count was accepted");
    }
    for (const auto count : {0u,static_cast<std::uint32_t>(viewer::proceduralRaceMaximumCheckpoints+1),UINT32_MAX}) {
        auto bytes=valid; integer(bytes,at.checkpointCount,count);
        rejects([&]{decoded(bytes);},"Malformed canonical checkpoint count was accepted");
    }
    for (const auto count : {0u,static_cast<std::uint32_t>(viewer::raceMaximumPlayers+1),UINT32_MAX}) {
        auto bytes=valid; integer(bytes,at.startCount,count);
        rejects([&]{decoded(bytes);},"Malformed canonical starting position count was accepted");
    }
    for (const auto length : {at.heightsCount+2,at.heights+4,at.course+4,at.roadWidth+2,at.finish+4,
            at.checkpointCount+2,at.checkpoints+4,at.startCount+2,at.starts+4,at.world+4,valid.size()-1}) {
        const std::vector<std::uint8_t> bytes(valid.begin(),valid.begin()+std::ptrdiff_t(length));
        rejects([&]{decoded(bytes);},"Truncated canonical terrain was accepted");
    }
    for (const auto location : {at.heights,at.course,at.course+8}) {
        auto bytes=valid; integer(bytes,location,signedBits(INT32_MIN));
        rejects([&]{decoded(bytes);},"Out-of-range canonical terrain/course coordinate was accepted");
    }
    {
        auto bytes=valid; integer(bytes,at.roadWidth,signedBits(-1));
        rejects([&]{decoded(bytes);},"Negative canonical road width was accepted");
    }
    for (const auto value : {std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),501.f,-501.f,1.f/2048}) {
        for (const auto location : {at.finish,at.checkpoints,at.starts}) {
            auto bytes=valid; integer(bytes,location,floatBits(value));
            rejects([&]{decoded(bytes);},"Invalid canonical gate or starting coordinate was accepted");
        }
    }
    for (const auto value : {std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),181.f,-181.f,1.f/2048}) {
        auto bytes=valid; integer(bytes,at.starts+8,floatBits(value));
        rejects([&]{decoded(bytes);},"Invalid canonical starting heading was accepted");
    }
    for (const auto location : {at.finish,at.checkpoints}) {
        auto bytes=valid;
        std::copy_n(valid.begin()+std::ptrdiff_t(location),8,bytes.begin()+std::ptrdiff_t(location+8));
        rejects([&]{decoded(bytes);},"Degenerate canonical gate was accepted");
    }
    {
        auto bytes=valid; integer(bytes,at.players,7);
        rejects([&]{decoded(bytes);},"Canonical grid and descriptor player counts disagreed");
    }
    {
        auto bytes=valid; integer(bytes,4,80);
        rejects([&]{decoded(bytes);},"Previous protocol accepted an incompatible canonical layout");
    }
    {
        auto bytes=valid; bytes.at(at.present)=0;
        rejects([&]{decoded(bytes);},"Missing canonical data was accepted with a procedural descriptor");
    }
    {
        auto bytes=valid; bytes.resize(maxMessageBytes+1);
        rejects([&]{decoded(bytes);},"Canonical terrain exceeded the total message budget");
    }
    auto invalid=source; invalid.proceduralRaceData.reset();
    rejects([&]{encode(invalid);},"Encoder accepted a procedural descriptor without canonical data");
    invalid=source; invalid.proceduralRace.reset();
    rejects([&]{encode(invalid);},"Encoder accepted canonical data without its procedural descriptor");
    invalid=source; invalid.proceduralRaceData->heights.pop_back();
    rejects([&]{encode(invalid);},"Encoder accepted a noncanonical terrain shape");
    invalid=source; invalid.proceduralRaceData->course[1]=invalid.proceduralRaceData->course[0];
    rejects([&]{encode(invalid);},"Encoder accepted a degenerate course segment");
    invalid=source; invalid.proceduralRaceData->checkpoints.clear();
    rejects([&]{encode(invalid);},"Encoder accepted a layout without checkpoints");
    invalid=source; invalid.proceduralRaceData->starts.clear();
    rejects([&]{encode(invalid);},"Encoder accepted a layout without player starting positions");
    invalid=source; invalid.proceduralRaceData->starts.front().yawDegrees=1.f/2048;
    rejects([&]{encode(invalid);},"Encoder accepted an unquantized starting heading");
    invalid=source; invalid.proceduralRace->players=7;
    rejects([&]{encode(invalid);},"Encoder accepted a starting layout inconsistent with the descriptor");
}
void ordinarySessions() {
    for (const auto& level : {std::string{},std::string("levels/town.glb")}) {
        SessionSettings normal; normal.sessionLevel=level; normal.raceMode=!level.empty();
        normal.zombieCount=75; normal.dogCount=10; normal.startHour=18.5; normal.spawn=glm::vec2(-12,7);
        const auto copy=decoded(encode(normal));
        require(!copy.proceduralRace && !copy.proceduralRaceData && copy.sessionLevel==level &&
            copy.raceMode==normal.raceMode && copy.zombieCount==75 && copy.dogCount==10 && copy.startHour==18.5 && copy.spawn==normal.spawn,
            "Canonical terrain payload changed ordinary session settings");
    }
}
}
int main() {
    try { roundtrip(); malformed(); ordinarySessions(); }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
