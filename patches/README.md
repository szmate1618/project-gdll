# Box3D physics extensions

The game pins Erin Catto’s [December Box3D revision](https://github.com/erincatto/box3d/tree/804557eb957ae77454c33f09b34a23bd4ffb0708).
CMake verifies the source archive by SHA-256 and uses a versioned source
directory so the previous patched checkout can coexist with it. The original
[MIT license](box3d-LICENSE.txt) ships with the client.

CMake runs the [patch helper](../tools/patch_box3d_directional_friction.py)
on every configure, including offline builds. It checks an installed series
in reverse in a temporary directory before applying any remaining patches.
Rebase changes against pristine pinned sources and test both fresh and repeated
application. Use a fresh source directory if a cached tree contains a different
patch series.

The upstream mesh query starts with space for 512 triangle indices and grows
on demand. It retains up to eight contact manifolds per pair. These are separate
limits. The game no longer overrides triangle capacity or modifies the allocator.
The dense surface in `viewer_physics_ground` exercises support at both ends.

## Ground mesh seams

`box3d-mesh-seams.patch` adds `b3SetMeshEdgeFlags()` for applying source
adjacency to an exclusively owned mesh before it is attached to shapes. It
validates counts, versions and flag bits, then refreshes the mesh hash. The
viewer reconstructs neighboring ground edges across section boundaries rather
than duplicating collision triangles.

Flat shared edges need consistent contact normals even when their neighboring
face belongs to another mesh. The patch handles those tentative contacts and
uses a conservative source-fan flag for smooth interior vertices; real open
boundaries and sharp ridges retain their physical edges. The mesh version is
advanced because the new fan flag also affects serialized mesh interpretation.
Only triangles with newly restored external edges receive the adjacency marker;
ordinary single-mesh contact handling, including wheel traction, stays unchanged.
`viewer_physics_ground` covers section crossings and real boundary behavior.

## Player hip rotation

`box3d-yaw-only.patch` adds `b3Body_SetYawOnly`. Only the player's hip uses it.
This preserves the X/Z angular velocity projection at position integration
from [the previous solver](https://github.com/erincatto/box3d/blob/f555ee42084e0b43cbffa863f40bff8117c08896/src/solver.c#L195-L201).
The hip keeps full inertia for the joint solve, including relaxation, and its
existing spring controls yaw. A motion-lock joint also resists pitch and roll
during relaxation. That changed punch reach and delayed the return to guard.
`viewer_melee` checks both hands, a rotated player, and loaded pelvis motion.

## Angular spring torque limits

Upstream provides revolute spring torque limits. `box3d-spring-torque.patch`
also clamps the cached revolute impulse before warm starting when the limit
or timestep falls. It adds equivalent spherical joint setters and getters
so each ragdoll connection still needs just one joint for drives, limits
and detachment.

The maximum angular impulse is torque in N·m times substep duration. Spherical
springs share one budget across all axes. Zero disables spring torque and
`FLT_MAX` is unlimited. Motor and anchor constraints remain independent.
The game records setter calls and uses a distinct Box3D snapshot version
(`0x4744000C`) for the patched joint, tire and contact state. The multiplayer
protocol is unchanged.

Only living zombie attack drives enable finite limits. Their authored absolute
pose targets, spring frequencies and damping are unchanged. `viewer_spring_torque`
measures angular momentum changes across timestep/substep combinations, limit
changes, sustained obstruction, recovery and snapshot-seeded replay.

## Deforming melee contact meshes

Weighted zombies use shared immutable [per-bone meshes](../src/zombie_bone_collision.cpp).
For unweighted animated assets, [MeleeContactMesh](../src/melee_contact_mesh.cpp)
builds a replacement for a changed pose with `b3CreateMesh`. This refreshes
edge angles, vertex rings and spatial bounds together. The old geometry stays
alive until `b3Shape_SetMesh` attaches its replacement between simulation steps.
Unchanged poses reuse the existing contact surface. This costs more per changed
pose than the retired in-place refit, which did not maintain the new metadata.

A changed weld, split seam or dropped triangle can require rebuilding both
windings. `viewer_melee_contact_mesh` checks geometry, metadata, query bounds,
stable shape and body ownership, seam splits, degeneracy and cleanup.

## Directional friction

`box3d-directional-friction.patch` adds
`b3Shape_SetFrictionAxle(shape, localAxle, sidewaysFriction)`
for convex shapes. The axle is in body-local coordinates. Its cross product
with each contact normal gives the rolling tangent, so the basis follows
steering and camber without rotating as the wheel spins. `SetFriction` still
sets the rolling-direction coefficient. A zero axle disables the extension.

The existing surface-material mixing callback combines both directional
coefficients with the supporting surface, including per-triangle mesh materials.
The scalar, SSE2 and AVX2 solvers project friction into an
ellipse with separate rolling and sideways limits. Tangent impulses and warm
starts use that wheel-relative basis. A tire resting on its side uses sideways
grip in both tangents. Shapes without an axle retain the original circular
friction calculation.

`viewer_vehicle_traction` checks measured directional drag with straight
and steered axes, a shared diagonal grip budget, moving ground, mesh material
mixing, scalar overflow contacts, and unchanged isotropic shapes.

## Circular tire rolling contacts

`box3d-tire-rolling.patch` adds `b3Shape_SetTireAxle(shape, localAxle)`
for centered cylindrical tire hulls whose axle passes through the body's center
of mass. Zero restores ordinary hull contacts. Only vehicle tires enable it;
directional friction by itself keeps ordinary contact geometry.

The normal constraint uses the contact's projection onto the axle line, with
the radial separation retained in its constant offset. Axial spin therefore
does not rotate a tread particle up off the road during temporal substeps.
This removes excessive artificial rolling drag and false loss of tire support.
Friction still uses actual tread-surface anchors and retains its lever arm, so
engine torque, braking and skids keep their physical wheel/chassis reactions.
Steering/camber rotate the axle normally. Side-face contacts (normal within
45 degrees of the axle) retain the original hull constraint; the collision hull
still determines boundaries and obstacle contacts. This approximates a round
tire between manifold updates; it is not a deformable tire simulation.

The patch covers scalar overflow contacts and both SIMD widths, including
batches with ordinary shapes. `viewer_vehicle_rolling` checks momentum and
support on meshes and hulls, both shape orders and travel directions, and
different timesteps and substep counts. The vehicle tests force the SSE2
fallback as well as running the default solver.

## Wheel motor impulse correction

The December wheel motor already applies the cached spin impulse once.
The earlier patch fixed a duplicate application on non-steered wheels.
`viewer_wheel_motor` retains the acceleration and braking regression for
steered and non-steered wheels, with and without warm starts.

## Continuous collision stall timers

The [September solver measurements](../docs/benchmarks/box3d-server-2026-12-19.md)
used a patch to skip clock reads for every fast body, candidate pair and
mesh sweep when stall warnings were disabled. December removed those timers.
The game keeps continuous collision detection enabled.

## Optional Box3D stage profiling

`box3d-optional-profiling.patch` guards individual stage timers in the
world, solver and island splitting code. The default game build defines
`B3_DISABLE_PROFILE_DETAILS` privately on Box3D. `b3World_GetProfile`
still returns total step time in milliseconds. Other timing fields are
zero. The profile layout, stall diagnostics and game frame timers are
unchanged.

Configure with `-DGD_BOX3D_DETAILED_PROFILE=ON` and rebuild the target
being profiled to restore the individual timings. Set it back to `OFF`
and rebuild for ordinary gameplay measurements.
