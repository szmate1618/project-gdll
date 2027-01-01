#include "axe_geometry.hpp"
#include "application_paths.hpp"
#include "inventory/item_config.hpp"
#include "melee_weapon_geometry.hpp"
#include <stdexcept>

namespace viewer {
const Item& defaultAxe() {
    static const auto item = loadItem(applicationResourceRoot() / "storage/weapons", "axe");
    return item;
}

const ChopGeometry& chopGeometry(const Item& item) {
    // Older loadouts can supply just a damage override and omit the model.
    const auto& config = item.inventory().model.parts.empty() ? defaultAxe().inventory() : item.inventory();
    if (!config.chop) throw std::runtime_error("Missing model.chop for " + item.prototype());
    return *config.chop;
}

Model makeAxeModel(const ChopGeometry& geometry) {
    Model model; model.materials.emplace_back();
    // Render the exact vertices the swing sweeps, including the flared socket.
    for (const auto* prism : {&geometry.handle, &geometry.head}) {
        const auto& v = prism->vertices;
        std::array<glm::vec2,4> outline;
        for (std::size_t i = 0; i < outline.size(); ++i) outline[i] = glm::vec2(v[i]);
        meleeWeaponPrism(model, outline, v[0].z, v[4].z, prism->color);
    }
    // Join the head's front face to the independent cutting segment.
    Primitive wedge; wedge.material = 0;
    const auto triangle = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        const auto normal = glm::normalize(glm::cross(c - a, b - a));
        for (const auto point : {a, c, b}) {
            Vertex v; v.position = point; v.normal = normal; v.color = glm::vec4(geometry.edgeColor, 1);
            wedge.indices.push_back(static_cast<std::uint32_t>(wedge.vertices.size()));
            wedge.vertices.push_back(v);
        }
    };
    const auto& head = geometry.head.vertices;
    const auto a = head[1], b = head[5], c = geometry.edge[0];
    const auto d = head[2], e = head[6], f = geometry.edge[1];
    triangle(a, b, c); triangle(d, f, e);
    triangle(a, d, e); triangle(a, e, b);
    triangle(b, e, f); triangle(b, f, c);
    triangle(c, f, d); triangle(c, d, a);
    DrawInstance draw; draw.primitive = model.primitives.size(); model.draws.push_back(draw);
    model.primitives.push_back(std::move(wedge));
    model.boundsMin = model.boundsMax = geometry.edge[0];
    for (const auto& mesh : model.primitives) for (const auto& vertex : mesh.vertices) {
        model.boundsMin = glm::min(model.boundsMin, vertex.position);
        model.boundsMax = glm::max(model.boundsMax, vertex.position);
    }
    return model;
}
}
