#include "item_model_config.hpp"
#include "item_mass.hpp"
#include "item.hpp"

#include "item_model_toml.hpp"
#include <glm/common.hpp>
#include <glm/vector_relational.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace viewer {
namespace {
[[noreturn]] void invalid(const std::filesystem::path& file, const std::string& reason) {
    throw std::runtime_error(file.string() + ": model " + reason);
}
float number(const toml::node& node, const std::filesystem::path& file, const std::string& field) {
    const auto value = node.value<double>();
    if (!value || !std::isfinite(*value) || std::abs(*value) > std::numeric_limits<float>::max())
        invalid(file, field + " must be a finite number");
    return static_cast<float>(*value);
}
template<int Count>
glm::vec<Count, float, glm::defaultp> vector(const toml::array* array,
    const std::filesystem::path& file, const std::string& field) {
    if (!array || array->size() != static_cast<std::size_t>(Count)) invalid(file, field + " must have " + std::to_string(Count) + " numbers");
    glm::vec<Count, float, glm::defaultp> result{};
    for (int i = 0; i < Count; ++i) result[i] = number(*array->get(static_cast<std::size_t>(i)), file, field);
    return result;
}
template<int Count>
glm::vec<Count, float, glm::defaultp> vector(const toml::table& table, const char* key,
    const std::filesystem::path& file, const std::string& part) {
    return vector<Count>(table[key].as_array(), file, part + "." + key);
}
std::string label(const toml::table& table, const char* key, const std::filesystem::path& file) {
    const auto value = table[key].value<std::string>();
    if (!value || value->empty()) invalid(file, std::string(key) + " must be a nonempty string");
    return *value;
}
} // namespace

void readMeleeColliders(const toml::table& entry, ItemModelPart& part, const std::filesystem::path& file) {
    if (entry.contains("blade_edges")) {
        const auto* edges = entry["blade_edges"].as_array();
        const auto field = part.name + ".blade_edges";
        if (!edges || edges->empty() || edges->size() > maxBladeEdgesPerPart)
            invalid(file, field + " must contain 1–" + std::to_string(maxBladeEdgesPerPart) + " segments");
        for (const auto& node : *edges) {
            const auto* edge = node.as_array();
            if (!edge || edge->size() != 2) invalid(file, field + " requires two endpoints per segment");
            part.bladeEdges.push_back({vector<3>((*edge)[0].as_array(), file, field),
                                       vector<3>((*edge)[1].as_array(), file, field)});
        }
    }
    if (entry.contains("thrust_point")) part.thrustPoint = vector<3>(entry, "thrust_point", file, part.name);
}

ChopGeometry readChopGeometry(const toml::table& model, const ItemModelConfig& config,
                              const std::filesystem::path& file) {
    const auto* chop = model["chop"].as_table();
    if (!chop) invalid(file, "chop must be a table");
    const auto part = [&](const char* role) -> const ItemModelPart& {
        const auto name = label(*chop, role, file);
        const auto found = std::find_if(config.parts.begin(), config.parts.end(),
            [&](const auto& candidate) { return candidate.name == name; });
        if (found == config.parts.end()) invalid(file, "chop references missing part " + name);
        if (found->shape != ItemModelShape::Box || found->rotation != glm::quat(1,0,0,0))
            invalid(file, "chop requires an axis-aligned box for " + name);
        return *found;
    };
    const auto& handle = part("handle");
    const auto& head = part("head");
    const auto& blade = part("edge");
    if (&handle == &head || &handle == &blade || &head == &blade || config.parts.size() != 3)
        invalid(file, "chop requires three distinct parts");
    if (!handle.bladeEdges.empty() || !head.bladeEdges.empty() || blade.bladeEdges.size() != 1)
        invalid(file, "chop requires exactly one blade_edges segment on the edge part");

    const auto positive = [&](const char* key) {
        const auto* value = chop->get(key);
        if (!value) invalid(file, std::string("chop requires ") + key);
        const float result = number(*value, file, key);
        if (result <= 0) invalid(file, std::string("chop.") + key + " must be positive");
        return result;
    };
    const float backHeight = positive("head_back_height");
    if (backHeight > head.size.y) invalid(file, "chop.head_back_height exceeds head height");
    // Keep authored precision until the corners are formed. In particular,
    // subtracting two rounded floats can shift the back face by an ULP.
    const auto prism = [&](const ItemModelPart& box, bool tapered) {
        const auto& entry = (*model["parts"].as_array())[&box - config.parts.data()];
        const auto coordinates = [&](const char* key) {
            const auto& values = *entry.as_table()->get(key)->as_array();
            return glm::dvec3(*values[0].value<double>(), *values[1].value<double>(), *values[2].value<double>());
        };
        const auto center = coordinates("center"), half = coordinates("size") * .5;
        const auto lo = center - half, hi = center + half;
        const double back = tapered ? backHeight * .5 : half.y;
        ChopGeometry::Prism result;
        result.color = box.color;
        for (int face = 0; face < 2; ++face) {
            const auto z = face ? hi.z : lo.z;
            result.vertices[face*4]   = glm::dvec3(lo.x, center.y-back, z);
            result.vertices[face*4+1] = glm::dvec3(hi.x, lo.y, z);
            result.vertices[face*4+2] = glm::dvec3(hi.x, hi.y, z);
            result.vertices[face*4+3] = glm::dvec3(lo.x, center.y+back, z);
        }
        return result;
    };
    ChopGeometry result;
    result.handle = prism(handle, false);
    result.head = prism(head, true);
    result.edgeColor = blade.color;
    result.edge = blade.bladeEdges.front();
    for (auto& end : result.edge) end += blade.center;
    if (result.edge[1].y < result.edge[0].y) std::swap(result.edge[0], result.edge[1]);
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& end = result.edge[i];
        const auto& front = result.head.vertices[i+1];
        if (end.x <= front.x || std::abs(end.y-front.y) > 1e-6f || std::abs(end.z-head.center.z) > 1e-6f)
            invalid(file, "chop edge must span the head in front of its centre plane");
    }
    result.queryRadius = positive("query_radius");
    result.handCenter = vector<3>(*chop, "hand_center", file, "chop");
    result.handRadii = vector<2>(*chop, "hand_radii", file, "chop");
    if (glm::any(glm::greaterThan(glm::abs(result.handCenter-handle.center), handle.size*.5f)) ||
        glm::any(glm::lessThanEqual(result.handRadii, glm::vec2(0))))
        invalid(file, "chop requires a hand centre inside the handle and positive radii");
    return result;
}

ItemModelConfig loadItemModelConfig(const std::filesystem::path& file) {
    toml::table descriptor;
    try { descriptor = toml::parse_file(file.u8string()); }
    catch (const toml::parse_error& error) { invalid(file, std::string(error.description())); }
    return readItemModelConfig(descriptor, file);
}
ItemModelConfig readItemModelConfig(const toml::table& descriptor, const std::filesystem::path& file) {
    if (!descriptor.contains("model")) return {};
    const auto* model = descriptor["model"].as_table();
    if (!model) invalid(file, "must be a table");
    const auto* mass = model->get("mass_kg");
    if (!mass) invalid(file, "mass_kg is required");
    ItemModelConfig result;
    result.massKg = number(*mass, file, "mass_kg");
    if (result.massKg <= 0) invalid(file, "mass_kg must be positive");
    if (!model->contains("parts")) return result;
    const auto* parts = (*model)["parts"].as_array();
    if (!parts || parts->empty() || parts->size() > 64) invalid(file, "parts must contain 1–64 part tables");
    std::set<std::string> names;
    glm::vec3 minimum(std::numeric_limits<float>::infinity()), maximum(-minimum);
    for (const auto& node : *parts) {
        const auto* entry = node.as_table();
        if (!entry) invalid(file, "parts must contain tables");
        ItemModelPart part;
        part.name = label(*entry, "name", file);
        if (!names.insert(part.name).second) invalid(file, "duplicate part name " + part.name);
        const auto shape = label(*entry, "shape", file);
        if (shape == "box") part.shape = ItemModelShape::Box;
        else if (shape == "frustum") part.shape = ItemModelShape::Frustum;
        else invalid(file, part.name + ".shape must be 'box' or 'frustum'");
        part.material = label(*entry, "material", file);
        if (entry->contains("tags")) {
            const auto* tags=(*entry)["tags"].as_array();
            if (!tags) invalid(file,part.name+".tags must be an array of strings");
            for (const auto& node:*tags) {
                const auto tag=node.value<std::string>();
                if (!tag) invalid(file,part.name+".tags must be an array of strings");
                part.tags.push_back(*tag);
            }
            try { validateItemTags(part.tags); }
            catch (const std::invalid_argument& error) { invalid(file,error.what()); }
        }
        if (const auto* mass=entry->get("mass_kg")) {
            part.massKg=number(*mass,file,part.name+".mass_kg");
            if (*part.massKg<=0) invalid(file,part.name+".mass_kg must be positive");
        }
        if (!std::all_of(part.material.begin(), part.material.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        })) invalid(file, part.name + ".material must be a lowercase material ID");
        part.center = vector<3>(*entry, "center", file, part.name);
        part.size = vector<3>(*entry, "size", file, part.name);
        part.color = vector<3>(*entry, "color", file, part.name);
        if (entry->contains("rotation")) {
            const auto q=vector<4>(*entry,"rotation",file,part.name);
            part.rotation={q.x,q.y,q.z,q.w}; // Serialized w,x,y,z.
            if (std::abs(glm::length(part.rotation)-1)>.001f) invalid(file,part.name+".rotation must be a unit quaternion");
            part.rotation=glm::normalize(part.rotation);
        }
        if (glm::any(glm::lessThanEqual(part.size, glm::vec3(0))) || glm::any(glm::greaterThan(part.size, glm::vec3(4))))
            invalid(file, part.name + ".size must be positive and at most 4 metres");
        if (glm::any(glm::lessThan(part.color, glm::vec3(0))) || glm::any(glm::greaterThan(part.color, glm::vec3(1))))
            invalid(file, part.name + ".color must be between 0 and 1");
        part.topSize = {part.size.x, part.size.z};
        if (part.shape == ItemModelShape::Frustum) {
            part.topSize = vector<2>(*entry, "top_size", file, part.name);
            if (glm::any(glm::lessThanEqual(part.topSize, glm::vec2(0))) || glm::any(glm::greaterThan(part.topSize, glm::vec2(4))))
                invalid(file, part.name + ".top_size must be positive and at most 4 metres");
        } else if (entry->contains("top_size")) invalid(file, part.name + ".top_size is only valid for a frustum");
        readMeleeColliders(*entry, part, file);
        try { validateMeleeColliders(part); }
        catch (const std::invalid_argument& error) { invalid(file, error.what()); }
        for (int level=0;level<2;++level) for (int corner=0;corner<4;++corner) {
            const auto footprint=level ? part.topSize : glm::vec2(part.size.x,part.size.z);
            const auto point=part.center+part.rotation*glm::vec3((corner&1 ? .5f : -.5f)*footprint.x,
                (level ? .5f : -.5f)*part.size.y,(corner&2 ? .5f : -.5f)*footprint.y);
            minimum=glm::min(minimum,point); maximum=glm::max(maximum,point);
        }
        result.parts.push_back(std::move(part));
    }
    try { (void)itemPartMasses(result); }
    catch (const std::invalid_argument& error) { invalid(file,error.what()); }
    if (glm::any(glm::greaterThan(maximum - minimum, glm::vec3(4))))
        invalid(file, "combined bounds exceed the 4 metre physical-body limit");
    return result;
}
} // namespace viewer
