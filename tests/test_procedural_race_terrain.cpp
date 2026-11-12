#include "procedural_race_terrain.hpp"
#include "file_fingerprint.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
constexpr double tolerance=1e-8;
void require(bool value,const std::string& message) { if (!value) throw std::runtime_error(message); }
void near(double actual,double expected,const std::string& message) {
    if (std::isfinite(actual) && std::abs(actual-expected)<=tolerance) return;
    std::ostringstream detail;
    detail<<std::setprecision(17)<<message<<": expected "<<expected<<", got "<<actual;
    throw std::runtime_error(detail.str());
}
template<class T> T number(const std::string& text) {
    std::istringstream input(text); input.imbue(std::locale::classic());
    T value{}; input>>value;
    require(bool(input),"Invalid reference number: "+text);
    char extra=0; require(!(input>>extra),"Trailing reference number data: "+text);
    return value;
}
std::array<std::string,5> fields(const std::string& line) {
    std::istringstream input(line); std::array<std::string,5> values;
    for (auto& value:values) require(bool(std::getline(input,value,',')),"Incomplete reference sample");
    std::string extra; require(!std::getline(input,extra,','),"Unexpected reference column");
    return values;
}
template<class F> void rejects(F run) {
    try { run(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Terrain accepted invalid world coordinates");
}
void reference(const std::filesystem::path& path) {
    std::ifstream input(path); require(bool(input),"Cannot read original JavaScript terrain samples");
    std::map<std::string,std::string> metadata;
    std::string line; bool header=false;
    std::size_t gridCount=0,pointCount=0;
    std::set<std::uint32_t> pointSeeds;
    double referenceMin=std::numeric_limits<double>::infinity(),referenceMax=-referenceMin;
    double actualMin=referenceMin,actualMax=referenceMax,center=std::numeric_limits<double>::quiet_NaN(),maximumError=0;
    while (std::getline(input,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0]=='#') {
            const auto separator=line.find('=');
            if (separator!=std::string::npos)
                require(metadata.emplace(line.substr(2,separator-2),line.substr(separator+1)).second,"Duplicate reference metadata");
            continue;
        }
        if (!header) {
            require(line=="kind,seed,x,z,height","Unexpected original terrain reference schema"); header=true; continue;
        }
        const auto row=fields(line); const auto rawSeed=number<std::uint64_t>(row[1]);
        require(rawSeed<=UINT32_MAX,"Reference seed exceeds uint32");
        const auto seed=static_cast<std::uint32_t>(rawSeed);
        const auto x=number<double>(row[2]),z=number<double>(row[3]),expected=number<double>(row[4]);
        require(std::isfinite(x) && std::isfinite(z) && std::isfinite(expected),"Nonfinite original terrain reference sample");
        const auto actual=viewer::procedural_race_detail::terrainHeight(seed,x,z);
        std::ostringstream label; label<<std::setprecision(17)<<"Original JS terrain seed="<<seed<<" at ("<<x<<','<<z<<')';
        near(actual,expected,label.str());
        require(actual>=-60-tolerance && actual<=60+tolerance,"Default terrain exceeded its analytic amplitude bound");
        maximumError=std::max(maximumError,std::abs(actual-expected));
        if (row[0]=="grid") {
            require(seed==42 && gridCount<65*65,"Unexpected default-grid reference sample");
            near(x,-500+double(gridCount%65)*15.625,"Reference default-grid X");
            near(z,-500+double(gridCount/65)*15.625,"Reference default-grid Z");
            ++gridCount;
            referenceMin=std::min(referenceMin,expected); referenceMax=std::max(referenceMax,expected);
            actualMin=std::min(actualMin,actual); actualMax=std::max(actualMax,actual);
            if (x==0 && z==0) center=actual;
        } else {
            require(row[0]=="point","Unknown terrain reference sample kind"); ++pointCount; pointSeeds.insert(seed);
        }
    }
    require(header && gridCount==65*65 && pointCount==180,"Original reference sample coverage changed");
    require(pointSeeds==std::set<std::uint32_t>{0,42,UINT32_MAX},"Original reference lacks its seed boundaries");
    require(viewer::fileSha256(path.parent_path()/"terrain-noise.mjs")==metadata.at("source_sha256"),
        "Original terrain source bytes do not match the recorded reference");
    const auto meta=[&](const char* key) { return number<double>(metadata.at(key)); };
    near(meta("grid_seed"),42,"Default reference seed"); near(meta("grid_side"),65,"Default reference grid size");
    near(meta("grid_half_extent"),500,"Default reference extent"); near(meta("grid_count"),double(gridCount),"Default grid sample count");
    near(meta("point_count"),double(pointCount),"Boundary reference sample count");
    near(referenceMin,meta("grid_min"),"Independent reference-grid minimum");
    near(referenceMax,meta("grid_max"),"Independent reference-grid maximum");
    near(actualMin,meta("grid_min"),"Native terrain-grid minimum"); near(actualMax,meta("grid_max"),"Native terrain-grid maximum");
    // These contour heights divide the original grid's range, not its sample ranks.
    near(actualMin+(actualMax-actualMin)*.5,meta("grid_c50"),"Native c50 contour");
    near(actualMin+(actualMax-actualMin)*.75,meta("grid_c75"),"Native c75 contour");
    near(center,meta("height_0_0"),"Native terrain origin height");
    constexpr double coordinateLimit=2097152000.;
    near(meta("coordinate_limit"),coordinateLimit,"Original default coordinate limit");
    const auto infinity=std::numeric_limits<double>::infinity(),nan=std::numeric_limits<double>::quiet_NaN();
    const std::vector<std::array<double,2>> invalid{{infinity,0},{-infinity,0},{0,infinity},{0,-infinity},{nan,0},{0,nan},
        {coordinateLimit+1,0},{-coordinateLimit-1,0},{0,coordinateLimit+1},{0,-coordinateLimit-1},
        {std::numeric_limits<double>::max(),0},{0,-std::numeric_limits<double>::max()}};
    for (const auto seed:{0u,42u,UINT32_MAX}) for (const auto point:invalid)
        rejects([&]{viewer::procedural_race_detail::terrainHeight(seed,point[0],point[1]);});
    std::cout<<std::setprecision(17)<<"Original JS terrain: "<<gridCount+pointCount<<" samples, maximum absolute error "<<maximumError
        <<"; default min "<<actualMin<<", max "<<actualMax<<", origin "<<center<<'\n';
}
}
int main(int argc,char** argv) {
    try {
        require(argc==2,"Expected original JavaScript terrain CSV fixture"); reference(argv[1]);
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
