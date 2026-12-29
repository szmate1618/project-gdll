#include "liquid_container.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y-a.y*b.x; }
double area(const std::vector<glm::vec2>& polygon) {
    double result = 0;
    for (std::size_t i=0; i<polygon.size(); ++i) result += cross(polygon[i],polygon[(i+1)%polygon.size()]);
    return result*.5;
}
void polygon(const std::vector<glm::vec2>& points) {
    if (points.size()<3 || points.size()>32) throw std::invalid_argument("Liquid polygons need 3–32 vertices");
    for (std::size_t i=0; i<points.size(); ++i) {
        const auto a=points[i], b=points[(i+1)%points.size()], c=points[(i+2)%points.size()];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || std::abs(a.x)>4 || std::abs(a.y)>4 ||
            cross(b-a,c-b)<=1e-9f)
            throw std::invalid_argument("Liquid polygons must be convex and counterclockwise");
        for (const auto point:points)
            if (cross(b-a,point-a)<-1e-8f)
                throw std::invalid_argument("Liquid polygons must not cross themselves");
    }
}
float number(const toml::table& table, const char* key) {
    const auto value=table[key].value<double>();
    if (!value || !std::isfinite(*value) || std::abs(*value)>10000)
        throw std::invalid_argument(std::string("Invalid liquid container ")+key);
    return static_cast<float>(*value);
}
std::vector<glm::vec2> points(const toml::table& table, const char* key) {
    const auto* entries=table[key].as_array();
    if (!entries) throw std::invalid_argument(std::string("Missing liquid polygon ")+key);
    std::vector<glm::vec2> result;
    for (const auto& entry:*entries) {
        const auto* pair=entry.as_array();
        if (!pair || pair->size()!=2) throw std::invalid_argument("Liquid polygon vertices need X/Z pairs");
        const auto x=(*pair)[0].value<double>(), z=(*pair)[1].value<double>();
        if (!x || !z || !std::isfinite(*x) || !std::isfinite(*z) || std::abs(*x)>4 || std::abs(*z)>4)
            throw std::invalid_argument("Invalid liquid polygon coordinate");
        result.emplace_back(static_cast<float>(*x),static_cast<float>(*z));
    }
    return result;
}
}
void validateLiquidContainer(const LiquidContainerConfig& config) {
    polygon(config.footprint); polygon(config.opening);
    if (config.liquidId.empty() || config.liquidId.size()>32 || !std::all_of(config.liquidId.begin(),config.liquidId.end(),[](unsigned char c) {
        return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='_';
    })) throw std::invalid_argument("Invalid liquid material identifier");
    if (!std::isfinite(config.capacityLitres) || config.capacityLitres<=0 || config.capacityLitres>1000 ||
        !std::isfinite(config.initialFillLitres) || config.initialFillLitres<0 || config.initialFillLitres>config.capacityLitres ||
        !std::isfinite(config.densityKgPerLitre) || config.densityKgPerLitre<=0 || config.densityKgPerLitre>10 ||
        !std::isfinite(config.bottom) || !std::isfinite(config.top) || config.bottom>=config.top ||
        std::abs(config.bottom)>4 || std::abs(config.top)>4 ||
        !std::isfinite(config.rimHeight) || config.rimHeight<=0 || config.rimHeight>.2f ||
        !std::isfinite(config.openingDepth) || config.openingDepth<=0 || config.openingDepth>=config.top-config.bottom)
        throw std::invalid_argument("Invalid liquid container dimensions, fill or density");
    const double litres=area(config.footprint)*(config.top-config.bottom)*1000;
    if (std::abs(litres-config.capacityLitres)>std::max(.0001,double(config.capacityLitres)*.0001))
        throw std::invalid_argument("Liquid container capacity disagrees with its cavity geometry");
    for (const auto point:config.opening)
        for (std::size_t i=0;i<config.footprint.size();++i)
            if (cross(config.footprint[(i+1)%config.footprint.size()]-config.footprint[i],point-config.footprint[i])<-1e-7f)
                throw std::invalid_argument("Liquid opening lies outside the cavity footprint");
}
std::optional<LiquidContainerConfig> loadLiquidContainerConfig(const std::filesystem::path& file) {
    try {
        const auto table=toml::parse_file(file.u8string());
        if (!table.contains("liquid_container")) return {};
        const auto* liquid=table["liquid_container"].as_table();
        if (!liquid) throw std::invalid_argument("liquid_container must be a table");
        LiquidContainerConfig result;
        if (liquid->contains("liquid_id")) {
            const auto id=(*liquid)["liquid_id"].value<std::string>();
            if (!id) throw std::invalid_argument("liquid_id must be a string");
            result.liquidId=*id;
        }
        result.capacityLitres=number(*liquid,"capacity_litres");
        result.initialFillLitres=number(*liquid,"initial_fill_litres");
        result.densityKgPerLitre=number(*liquid,"density_kg_per_litre");
        result.footprint=points(*liquid,"footprint");
        result.bottom=number(*liquid,"bottom"); result.top=number(*liquid,"top");
        result.opening=points(*liquid,"opening"); result.rimHeight=number(*liquid,"rim_height");
        if (liquid->contains("opening_depth")) result.openingDepth=number(*liquid,"opening_depth");
        validateLiquidContainer(result);
        return result;
    } catch (const std::exception& error) {
        throw std::runtime_error(file.string()+": "+error.what());
    }
}
} // namespace viewer
