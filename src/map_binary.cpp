#include "map_binary.hpp"
#include "authored_floorplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace viewer {
namespace {
// GDMAP002 stores little-endian 32-bit lengths/indices, IEEE floats, packed
// vertex attributes and column-major matrices. Never persist object pointers,
// std::size_t, bool representations, or padded GLM types.
static_assert(sizeof(int) == 4 && sizeof(float) == 4 && sizeof(double) == 8 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559);
static_assert(sizeof(glm::vec3) == 12 && sizeof(glm::vec4) == 16 &&
              sizeof(glm::mat4) == 64 && sizeof(glm::dvec2) == 16 &&
              sizeof(Vertex) == 48 && offsetof(Vertex, normal) == 12 &&
              offsetof(Vertex, uv) == 24 && offsetof(Vertex, color) == 32);

void check(bool valid) {
    if (!valid) throw std::runtime_error("Invalid prepared map data");
}
void checkEndian() {
    const std::uint16_t one = 1;
    check(*reinterpret_cast<const unsigned char*>(&one) == 1);
}

using Value = tinygltf::Value;
struct Writer {
    std::string bytes;
    template<class T> void put(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        bytes.append(reinterpret_cast<const char*>(&value), sizeof(T));
    }
    void flag(bool b) { put(std::uint8_t(b)); }
    void size(std::size_t n) {
        check(n <= UINT32_MAX);
        put(static_cast<std::uint32_t>(n));
    }
    void text(const std::string& s) { size(s.size()); bytes += s; }
    template<class T> void array(const std::vector<T>& data) {
        static_assert(std::is_trivially_copyable_v<T>);
        size(data.size());
        if (!data.empty()) bytes.append(reinterpret_cast<const char*>(data.data()), data.size()*sizeof(T));
    }
    // Only the small authored layout records carry nested glTF extras.
    void metadata(const Value& v) {
        if (v.IsNumber()) { put('n'); put(v.GetNumberAsDouble()); }
        else if (v.IsBool()) { put('b'); flag(v.Get<bool>()); }
        else if (v.IsString()) { put('s'); text(v.Get<std::string>()); }
        else if (v.IsArray()) {
            put('a'); size(v.ArrayLen());
            for (const auto& item : v.Get<Value::Array>()) metadata(item);
        } else {
            check(v.IsObject());
            put('o'); size(v.Get<Value::Object>().size());
            for (const auto& pair : v.Get<Value::Object>()) { text(pair.first); metadata(pair.second); }
        }
    }
};

struct Reader {
    std::string_view bytes;
    const char* take(std::size_t size) {
        check(size <= bytes.size());
        const auto* data = bytes.data();
        bytes.remove_prefix(size);
        return data;
    }
    template<class T> T get() {
        static_assert(std::is_trivially_copyable_v<T>);
        T value;
        std::memcpy(&value, take(sizeof(T)), sizeof(T));
        return value;
    }
    bool flag() {
        const auto n = get<std::uint8_t>();
        check(n <= 1);
        return n != 0;
    }
    std::uint32_t count(std::size_t stride = 1) {
        const auto n = get<std::uint32_t>();
        check(n <= bytes.size()/stride);
        return n;
    }
    int index(std::size_t limit) {
        const int id = get<int>();
        check(id == -1 || (id >= 0 && std::size_t(id) < limit));
        return id;
    }
    std::string text() {
        const auto n = count();
        return std::string(take(n), n);
    }
    template<class T> void array(std::vector<T>& out) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto n = count(sizeof(T));
        out.resize(n);
        if (n) std::memcpy(out.data(), take(n*sizeof(T)), n*sizeof(T));
    }
    Value metadata(int depth = 0) {
        check(depth < 32);
        switch (get<char>()) {
        case 'n': return Value(get<double>());
        case 'b': return Value(flag());
        case 's': return Value(text());
        case 'a': {
            Value::Array items;
            for (auto n = count(); n; --n) items.push_back(metadata(depth+1));
            return Value(std::move(items));
        }
        case 'o': {
            Value::Object fields;
            for (auto n = count(5); n; --n) {
                auto name = text();
                check(fields.emplace(std::move(name), metadata(depth+1)).second);
            }
            return Value(std::move(fields));
        }
        default: throw std::runtime_error("Invalid prepared floorplan");
        }
    }
};

template<class V> bool finite(const V& v) {
    for (int i = 0; i < v.length(); ++i) if (!std::isfinite(v[i])) return false;
    return true;
}
bool wrap(int mode) { return mode == 33071 || mode == 33648 || mode == 10497; }
} // namespace

std::string encodeMap(const Model& m, const std::vector<MapFloorplan>& plans) {
    checkEndian();
    Writer out;
    out.put(m.boundsMin); out.put(m.boundsMax);
    out.flag(bool(m.geographicFrame));
    if (m.geographicFrame) { out.text(m.geographicFrame->crs); out.put(m.geographicFrame->origin); }
    out.size(m.warnings.size());
    for (const auto& message : m.warnings) out.text(message);
    out.size(m.buildingUses.size());
    for (const auto& [id,use] : m.buildingUses) {
        out.text(id); out.text(use.type); out.text(use.levels); out.size(use.activityTags.size());
        for (const auto& [name,value] : use.activityTags) { out.text(name); out.text(value); }
    }
    check(plans.size() == m.authoredFloorplans.size());
    out.size(plans.size());
    for (const auto& plan : plans) {
        out.text(plan.building); out.put(plan.transform); out.metadata(plan.metadata);
    }
    out.size(m.images.size());
    for (const auto& i : m.images) { out.put(i.width); out.put(i.height); out.array(i.rgba); }
    out.size(m.textures.size());
    for (const auto& t : m.textures) {
        out.put(t.image); out.put(t.minFilter); out.put(t.magFilter); out.put(t.wrapS); out.put(t.wrapT);
    }
    out.size(m.materials.size());
    for (const auto& mat : m.materials) {
        out.put(mat.baseColor); out.put(mat.baseColorTexture); out.flag(mat.doubleSided);
        out.text(mat.alphaMode); out.put(mat.alphaCutoff); out.flag(mat.unlit); out.put(mat.minifiedAlphaCutoff);
    }
    out.size(m.primitives.size());
    for (const auto& p : m.primitives) {
        out.put(p.material); out.array(p.vertices); out.array(p.indices);
    }
    out.size(m.draws.size());
    for (const auto& d : m.draws) {
        out.size(d.primitive); out.put(d.transform); out.text(d.name);
        out.put(d.detailDistance); out.flag(d.lowDetail); out.text(d.detailGroup);
        out.flag(d.fence); out.flag(d.terrainOverlay);
        out.flag(bool(d.buildingFloor));
        if (d.buildingFloor) out.put(*d.buildingFloor);
    }
    return std::move(out.bytes);
}

Model decodeMap(std::string_view data) {
    checkEndian();
    Reader in{data};
    Model m;
    m.boundsMin = in.get<glm::vec3>(); m.boundsMax = in.get<glm::vec3>();
    check(finite(m.boundsMin) && finite(m.boundsMax) && glm::all(glm::lessThanEqual(m.boundsMin,m.boundsMax)));
    if (in.flag()) {
        m.geographicFrame = Model::GeographicFrame{in.text(), in.get<glm::dvec2>()};
        check(finite(m.geographicFrame->origin));
    }
    for (auto n = in.count(4); n; --n) m.warnings.push_back(in.text());
    for (auto n = in.count(16); n; --n) {
        auto id = in.text();
        Model::BuildingUse use{in.text(), in.text()};
        for (auto tags = in.count(8); tags; --tags) {
            auto name = in.text();
            check(use.activityTags.emplace(std::move(name), in.text()).second);
        }
        check(m.buildingUses.emplace(std::move(id), std::move(use)).second);
    }
    for (auto n = in.count(69); n; --n) {
        auto id = in.text();
        const auto transform = in.get<glm::mat4>();
        for (int c = 0; c < 4; ++c) check(finite(transform[c]));
        check(m.authoredFloorplans.emplace(std::move(id), readAuthoredFloorplan(in.metadata(), transform)).second);
    }
    for (auto n = in.count(12); n; --n) {
        auto& i = m.images.emplace_back();
        i.width = in.get<int>(); i.height = in.get<int>(); in.array(i.rgba);
        check(i.width > 0 && i.height > 0 && std::uint64_t(i.width)*i.height*4 == i.rgba.size());
    }
    for (auto n = in.count(20); n; --n) {
        auto& t = m.textures.emplace_back();
        t.image = in.index(m.images.size()); t.minFilter = in.get<int>(); t.magFilter = in.get<int>();
        t.wrapS = in.get<int>(); t.wrapT = in.get<int>();
        check((t.minFilter == 9728 || t.minFilter == 9729 || (t.minFilter >= 9984 && t.minFilter <= 9987)) &&
              (t.magFilter == 9728 || t.magFilter == 9729) && wrap(t.wrapS) && wrap(t.wrapT));
    }
    for (auto n = in.count(34); n; --n) {
        auto& mat = m.materials.emplace_back();
        mat.baseColor = in.get<glm::vec4>(); mat.baseColorTexture = in.index(m.textures.size());
        mat.doubleSided = in.flag(); mat.alphaMode = in.text(); mat.alphaCutoff = in.get<float>();
        mat.unlit = in.flag(); mat.minifiedAlphaCutoff = in.get<float>();
        check(finite(mat.baseColor) && std::isfinite(mat.alphaCutoff) && std::isfinite(mat.minifiedAlphaCutoff) &&
              (mat.alphaMode == "OPAQUE" || mat.alphaMode == "BLEND" || mat.alphaMode == "MASK"));
    }
    m.primitives.resize(in.count(72));
    for (auto& p : m.primitives) {
        p.material = in.index(m.materials.size()); in.array(p.vertices); in.array(p.indices);
        check(!p.indices.empty() && p.indices.size()%3 == 0);
        for (const auto index : p.indices) check(index < p.vertices.size());
        for (const auto& v : p.vertices)
            check(finite(v.position) && finite(v.normal) && finite(v.uv) && finite(v.color));
    }
    m.draws.resize(in.count(84));
    for (auto& d : m.draws) {
        d.primitive = in.get<std::uint32_t>(); d.transform = in.get<glm::mat4>(); d.name = in.text();
        d.detailDistance = in.get<float>(); d.lowDetail = in.flag(); d.detailGroup = in.text();
        d.fence = in.flag(); d.terrainOverlay = in.flag();
        if (in.flag()) d.buildingFloor = in.get<float>();
        check(d.primitive < m.primitives.size() && std::isfinite(d.detailDistance) && d.detailDistance >= 0 &&
              (!d.buildingFloor || std::isfinite(*d.buildingFloor)));
        for (int c = 0; c < 4; ++c) check(finite(d.transform[c]));
    }
    check(!m.draws.empty() && in.bytes.empty());
    return m;
}
} // namespace viewer
