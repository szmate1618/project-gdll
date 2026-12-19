# Box3D physics extensions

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

## Wheel motor impulse correction

`box3d-wheel-motor.patch` prevents the non-steering wheel joint from applying
its cached spin impulse twice during warm starting. Both rear wheels use this
path. The duplicate impulse could nearly double their effective motor torque,
including braking, despite the configured torque limit.

The patch helper applies this correction on fresh and cached dependencies.
`viewer_wheel_motor` measures angular momentum against commanded torque over
time for acceleration and braking in both directions, with steering enabled
and disabled, warm starting enabled and disabled, and multiple timesteps and
substep counts.

## Angular spring torque limits

`box3d-spring-torque.patch` adds `SetMaxSpringTorque` / `GetMaxSpringTorque` for
revolute and spherical joints. Existing joints default to unlimited (`FLT_MAX`);
zero permits no spring torque. Limits use N·m and affect only spring actuation,
independently of motors, passive joint limits and positional anchor constraints.

The solver caps accumulated angular impulse by `maximum torque * substep duration`
before warm starting and during solving. Spherical joints share one torque budget
across all three axes. Recording/replay includes limit changes; engine snapshot
version 7 rejects older snapshots because joint and tire-contact layouts changed.
The multiplayer wire format is unchanged.

Only living zombie attack drives enable finite limits. Their authored absolute
pose targets, spring frequencies and damping are unchanged. `viewer_spring_torque`
measures angular momentum changes across timestep/substep combinations, limit
changes, sustained obstruction, recovery and snapshot-seeded replay.

## Deforming melee contact meshes

Normal weighted zombie assets use immutable per-bone meshes in
`src/zombie_bone_collision.hpp/.cpp`. This extension now supports the fallback
for non-skinned animated assets.

`box3d-mesh-refit.patch` also extends the pinned version below. It exports the
input-to-welded vertex mapping from `b3CreateMesh` and adds `b3RefitMesh` to update
stored positions, refit every BVH bound, reclassify edges, and refresh surface
metadata without sorting triangles or rebuilding the hierarchy. Invalid vertices
or newly degenerate triangles reject the update before mutation.

The application owns each mutable mesh exclusively, updates it between physics
steps, and calls `b3Shape_SetMesh` afterwards to refresh broadphase bounds and
discard stale contacts. `src/melee_contact_mesh.hpp/.cpp` retains the welded vertex
map and body/shape ownership. It requests a full rebuild when a welded seam
separates or when dropped/degenerate triangles require new topology. Unchanged
poses retain their collision surfaces and contact caches. No lower-detail mesh
or collider approximation is introduced.

The existing patch helper applies all physics patches, including on cached sources.
`viewer_melee_contact_mesh` checks deformation, all BVH branches, edge flags,
seam/degeneracy rejection, query bounds, stable body ownership, and cleanup.

## Directional friction

`box3d-directional-friction.patch` extends the pinned Box3D commit
`f555ee42084e0b43cbffa863f40bff8117c08896`. Box3D is MIT licensed; the original
copyright and license are preserved in [box3d-LICENSE.txt](box3d-LICENSE.txt).
Client packaging also continues to include Box3D's upstream `LICENSE`.

The extension adds `b3Shape_SetFrictionAxle(shape, localAxle, sidewaysFriction)`
for convex shapes. The axle is in body-local coordinates. Its cross product
with each contact normal gives the rolling tangent, so the basis follows
steering and camber without rotating as the wheel spins. `SetFriction` still
sets the rolling-direction coefficient. A zero axle disables the extension.

The existing surface-material mixing callback combines both directional
coefficients with the supporting surface, including per-triangle mesh materials.
The scalar mesh/overflow and SIMD convex solvers project friction into an
ellipse with separate rolling and sideways limits. Tangent impulses and warm
starts use that wheel-relative basis. A tire resting on its side uses sideways
grip in both tangents. Shapes without an axle retain the original circular
friction calculation.

CMake runs [the patch helper](../tools/patch_box3d_directional_friction.py) after
populating dependencies. It checks whether the exact patch is already applied,
otherwise checks and applies it. Mismatched or partially modified sources fail
configuration. The patch and helper are configure dependencies; cached/offline
builds use the same source changes as fresh builds.

When updating Box3D or this patch, rebase against the pinned source and verify
clean application and repeated application. Preserve unrelated dependency
edits. `viewer_vehicle_traction` checks measured directional drag with straight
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

Both scalar mesh/overflow and SIMD convex preparation apply this correction.
`viewer_vehicle_rolling` checks momentum and supported height at speed on all
three paths, both shape orders and rolling directions, multiple timesteps and
substep counts. Snapshot version 7 includes the shape/contact state; the wire
protocol is unchanged. The patch helper verifies the complete applied series in temporary scratch space,
so overlapping patch context remains repeatable on cached sources. Existing
version-6 dependencies receive the tire patch directly.

## Continuous collision stall timers

`box3d-ccd-stall-timers.patch` skips the paired clock reads for fast bodies,
candidate pairs and mesh or height-field sweeps while Box3D's stall threshold
has its default value of `FLT_MAX`. Calling `b3SetStallThreshold` with a
smaller positive value enables the original timing and warnings. This patch
leaves continuous collision detection, substeps and `b3Profile` intact.
The patch helper verifies an already installed prefix of the series before
applying the remaining patches, including on cached FetchContent trees.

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
