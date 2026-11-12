#include "protocol.hpp"
#include <algorithm>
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
    // A rectangle with a 64-segment starting straight and the maximum 1,024
    // distinct course points. None repeats the closing endpoint.
    for (int i=0;i<64;++i) data.course.push_back({-80*unit+i*160*unit/64,-80*unit,-unit});
    for (int i=0;i<320;++i) data.course.push_back({80*unit,-80*unit+i*160*unit/320,-unit});
    for (int i=0;i<320;++i) data.course.push_back({80*unit-i*160*unit/320,80*unit,-unit});
    for (int i=0;i<320;++i) data.course.push_back({-80*unit,80*unit-i*160*unit/320,-unit});
    data.straightA={-80*unit,-80*unit}; data.straightB={80*unit,-80*unit};
    data.roadWidth=10*unit; data.quarter=0;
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
struct Offsets { std::size_t present,heightsCount,heights,courseCount,course,footer; };
Offsets offsets(const SessionSettings& value) {
    // Nine-byte message header, string16 session key, race/descriptor flags,
    // four uint32 descriptor fields, then string16 vehicle ID.
    const auto present=9+2+value.sessionLevel.size()+2+16+2+value.proceduralRace->vehicle.size();
    const auto heightsCount=present+1, heights=heightsCount+4;
    const auto courseCount=heights+value.proceduralRaceData->heights.size()*4, course=courseCount+4;
    return {present,heightsCount,heights,courseCount,course,course+value.proceduralRaceData->course.size()*12};
}
void roundtrip() {
    const auto source=settings(); const auto bytes=encode(source); const auto copy=decoded(bytes);
    require(bytes.size()<=maxMessageBytes && bytes.size()>160*1024,
        "The full canonical terrain/course must fit the existing message budget");
    require(copy.proceduralRace && copy.proceduralRaceData && copy.proceduralRace->version==viewer::proceduralRaceVersion,
        "Canonical terrain discovery lost its generator descriptor");
    const auto& original=*source.proceduralRaceData; const auto& restored=*copy.proceduralRaceData;
    require(restored.heights==original.heights && restored.course.size()==original.course.size() &&
        restored.straightA==original.straightA && restored.straightB==original.straightB &&
        restored.roadWidth==original.roadWidth && restored.quarter==original.quarter,
        "Canonical terrain metadata or signed heights changed on the wire");
    for (std::size_t i=0;i<original.course.size();++i)
        require(restored.course[i].x==original.course[i].x && restored.course[i].z==original.course[i].z &&
            restored.course[i].height==original.course[i].height,"Canonical course samples changed on the wire");
    const auto at=offsets(source);
    require(bytes.at(at.heights)==1 && bytes.at(at.heights+1)==0 && bytes.at(at.heights+2)==0 && bytes.at(at.heights+3)==0 &&
        bytes.at(at.heights+8)==2 && bytes.at(at.heights+9)==0,
        "Signed terrain samples must use canonical little-endian zigzag values");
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
    for (const auto length : {at.heightsCount+2,at.heights+4,at.course+4,at.footer+4,valid.size()-1}) {
        const std::vector<std::uint8_t> bytes(valid.begin(),valid.begin()+std::ptrdiff_t(length));
        rejects([&]{decoded(bytes);},"Truncated canonical terrain was accepted");
    }
    for (const auto location : {at.heights,at.course,at.course+8}) {
        auto bytes=valid; integer(bytes,location,signedBits(INT32_MIN));
        rejects([&]{decoded(bytes);},"Out-of-range canonical terrain/course coordinate was accepted");
    }
    {
        auto bytes=valid; integer(bytes,at.footer+16,signedBits(-1));
        rejects([&]{decoded(bytes);},"Negative canonical road width was accepted");
    }
    {
        auto bytes=valid; integer(bytes,at.footer+20,4);
        rejects([&]{decoded(bytes);},"Invalid canonical course orientation was accepted");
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
