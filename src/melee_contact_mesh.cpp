#include "melee_contact_mesh.hpp"
#include "physics_world.hpp"

#include <array>
#include <map>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float weldTolerance = .0001f;

using Mesh = std::unique_ptr<b3MeshData, decltype(&b3DestroyMesh)>;

Mesh buildMesh(const std::vector<b3Vec3>& vertices, std::vector<int32_t>& indices) {
    auto definition = b3MeshDef{};
    definition.vertices = const_cast<b3Vec3*>(vertices.data());
    definition.indices = indices.data();
    definition.vertexCount = static_cast<int>(vertices.size());
    definition.triangleCount = static_cast<int>(indices.size() / 3);
    definition.weldVertices = true;
    definition.weldTolerance = weldTolerance;
    definition.identifyEdges = true;
    return Mesh(b3CreateMesh(&definition, nullptr, 0), b3DestroyMesh);
}
} // namespace

MeleeContactMesh::MeleeContactMesh(b3WorldId world, const std::vector<b3Vec3>& vertices,
                                 const std::vector<int32_t>& indices, b3Pos origin)
    : indices_(indices), sourceCount_(vertices.size()) {
    mesh_ = buildMesh(vertices, indices_);
    if (!mesh_) throw std::runtime_error("Cannot build melee zombie contact mesh");
    // A dropped face could reappear. For exact UV seams retain the original
    // pairs so a split cannot be hidden by a simultaneous weld elsewhere.
    canUpdate_ = mesh_->triangleCount == static_cast<int>(indices_.size() / 3);
    if (canUpdate_ && mesh_->vertexCount < static_cast<int>(sourceCount_)) {
        std::map<std::array<float, 3>, std::size_t> first;
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const auto v = vertices[i];
            const auto [it, inserted] = first.emplace(std::array{v.x, v.y, v.z}, i);
            if (!inserted) weldedPairs_.emplace_back(i, it->second);
        }
        // Box3D can also weld nearby, unequal positions. The public API
        // does not expose those pairs, so rebuild both windings in that case.
        canUpdate_ = first.size() == static_cast<std::size_t>(mesh_->vertexCount);
    }

    auto body = b3DefaultBodyDef();
    body.type = b3_kinematicBody;
    body.position = origin;
    body_ = b3CreateBody(world, &body);
    auto shape = b3DefaultShapeDef();
    shape.filter.categoryBits = meleeZombieCategory;
    shape.filter.maskBits = playerBodyCategory;
    shape.baseMaterial.friction = .4f;
    shape_ = b3CreateMeshShape(body_, &shape, mesh_.get(), {1, 1, 1});
}

MeleeContactMesh::~MeleeContactMesh() {
    if (b3Body_IsValid(body_)) b3DestroyBody(body_);
}

bool MeleeContactMesh::update(const std::vector<b3Vec3>& vertices, b3Pos origin) {
    if (!canUpdate_ || vertices.size() != sourceCount_) return false;
    for (auto v : vertices) if (!b3IsValidVec3(v)) return false;
    for (const auto& [a, b] : weldedPairs_)
        if (b3DistanceSquared(vertices[a], vertices[b]) > weldTolerance * weldTolerance) return false;

    // Edge angles and vertex rings are part of the cooked mesh. Keep the
    // current geometry alive until the replacement is validated and attached.
    auto next = buildMesh(vertices, indices_);
    if (!next || next->triangleCount != mesh_->triangleCount || next->vertexCount != mesh_->vertexCount)
        return false;
    b3Body_SetTransform(body_, origin, b3Quat_identity);
    b3Shape_SetMesh(shape_, next.get(), {1, 1, 1});
    mesh_.swap(next);
    return true;
}

} // namespace viewer
