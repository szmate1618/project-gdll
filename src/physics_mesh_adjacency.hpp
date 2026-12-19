#pragma once

#include <glm/glm.hpp>
#include <vector>

struct b3MeshData;

namespace viewer {
struct StaticCollisionFace;

// Restore source-scene adjacency lost when static geometry is split into resident
// meshes. Context includes all source triangles incident to this mesh's vertices.
// Both windings share a local origin and source edges, but each has its own
// triangle order and edge flags. Call before attaching either mesh to a body.
void applyMeshSourceAdjacency(b3MeshData* front, b3MeshData* back,
                              const std::vector<StaticCollisionFace>& context, glm::vec3 origin);
} // namespace viewer
