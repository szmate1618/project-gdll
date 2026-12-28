# Vehicle asset preparation

The original 14 models were downloaded from the official Sketchfab download API;
the Japanese kei truck and Ural-4320 were added from the user's official Sketchfab glTF ZIPs.
Both the listing metadata and the bundled license files specify **CC BY 4.0**.
All pass the commercial-use-and-modification license filter; none were excluded.
Preserve the [author credits and modification notice](CREDITS.md) when distributing
assets or derivatives. License evidence is in `license-audit/` and [sources.json](sources.json).

The Fiat archive contains three complete variants, so there are 18 prepared vehicles.
The default budget is 999 triangles. Following approval to increase the budget where
it improves quality, the Corsa, three Fiats, Passat and Swift allow up to 1,500.
The Ural-4320 has an explicitly selected 3,000-triangle budget.
Models already below budget retain their geometry.

Open the [comparison overview](comparisons/overview.png), or the individual three-view
comparisons below. Original and reduced geometry use the same camera, lighting and
display scale. The third view overlays triangle edges.

| Vehicle | Downloaded triangles | Selected output | Budget | Comparison |
| --- | ---: | ---: | ---: | --- |
| Toyota Corolla 1999 | 144 | 144 | 999 | [View](comparisons/toyota-corolla-1999.png) |
| Volkswagen Golf V 2006 | 160 | 160 | 999 | [View](comparisons/volkswagen-golf-v-2006.png) |
| Mercedes-Benz S 500 1995 | 198 | 198 | 999 | [View](comparisons/mercedes-benz-s-500-1995.png) |
| Volvo V70 | 214 | 214 | 999 | [View](comparisons/volvo-v70.png) |
| Suzuki Grand Vitara 2000 | 232 | 232 | 999 | [View](comparisons/suzuki-grand-vitara-2000.png) |
| Ford Focus 2005 | 608 | 608 | 999 | [View](comparisons/ford-focus-2005.png) |
| Volkswagen Golf Mk1 1983 | 904 | 904 | 999 | [View](comparisons/volkswagen-golf-mk1-1983.png) |
| Lada 2107 | 1,475 | 995 | 999 | [View](comparisons/lada-2107.png) |
| Opel Astra 2008 | 4,634 | 998 | 999 | [View](comparisons/opel-astra-2008.png) |
| Opel Corsa B | 11,637 | 1,496 | 1,500 | [View](comparisons/opel-corsa-b.png) |
| Fiat 126p Maluch / basic | 3,424 | 1,486 | 1,500 | [View](comparisons/fiat-126p-maluch-basic.png) |
| Fiat 126p Maluch / flat | 3,424 | 1,481 | 1,500 | [View](comparisons/fiat-126p-maluch-flat.png) |
| Fiat 126p Maluch / tuned | 5,096 | 1,482 | 1,500 | [View](comparisons/fiat-126p-maluch-tuned.png) |
| Volkswagen Passat B8 | 12,598 | 1,473 | 1,500 | [View](comparisons/volkswagen-passat-b8.png) |
| Suzuki Swift 2024 | 21,743 | 1,499 | 1,500 | [View](comparisons/suzuki-swift-2024.png) |
| Skoda Octavia 2001 | 4,842 | 996 | 999 | [View](comparisons/skoda-octavia-2001.png) |
| Japanese kei truck (1990s) | 638 | 638 | 999 | [View](comparisons/japanese-kei-truck-1990s.png) |
| Ural-4320 | 8,492 | 2,996 | 3,000 | [View](comparisons/ural-4320.png) |

Counts are measured from actual triangle primitives, including each active scene
instance. Ford Focus has 608 downloaded triangles versus 612 listed; Corsa has
11,637 versus 11,712 listed; Passat has 12,598 versus 12,623 listed. The Fiat
variants total 11,944 downloaded triangles. [preparation.json](preparation.json)
records output paths, triangle budgets and SHA-256 hashes. The truck's downloaded
glTF has 1,914 indices (638 triangles), versus 644 on the listing; no triangles
were removed from its near mesh.

Originals are `models/<name>-original.glb`. Selected outputs are recorded in
`preparation.json`: `-under-1000.glb` for the default budget, and `-optimized.glb`
for the higher budget. Earlier strict-budget candidates for the latter are also
preserved as `-under-1000.glb`; the comparisons show the selected output.

The original and selected GLBs preserve textures and material settings, compact
unused buffers, and omit inactive Fiat variants. meshoptimizer 1.3 adjusts vertex
positions and attributes for reduced meshes. Budget allocation uses rendered
surface areas, accounting for scene-node scales. Original frames and units remain
as authored; the preview applies a display-only rotation and fit.

The Swift official glTF contains identical white materials with no textures.
Its selected output joins those equivalent static parts before simplification to
avoid cracks between independently reduced panels. Their transforms are baked
exactly once; the original GLB retains separate nodes. Even at 1,499 triangles,
the Swift remains visibly coarser than the original. Wheel and panel detail also
remains reduced on the Fiat, Corsa and Passat.

These are deterministic textured CPU previews. They do not simulate normal maps,
environment reflections or PBR specular highlights. The runtime now uses the fitted derivatives described under [vehicle LoDs](#vehicle-lods).

## Reproduce

Reuse the repository Python environment. Fetching a new archive requires a Sketchfab API
credential supplied through `SKETCHFAB_API_TOKEN` or `--token-file`; credentials
are never written into the asset manifest or forwarded to the download CDN.

```bash
.venv/bin/python tools/download_vehicle_models.py --assets assets/vehicles --token-file /path/to/token-file
```

Cached archives are checked against recorded hashes and can be reused. To build
and prepare using a fresh build directory:

```bash
cmake -S . -B build/vehicle-assets -DGD_VIEWER=OFF
cmake --build build/vehicle-assets --target vehicle_mesh_simplify -j4
.venv/bin/python tools/prepare_vehicle_models.py --helper build/vehicle-assets/vehicle_mesh_simplify
```

An official glTF ZIP downloaded in a browser can instead be placed at
`downloads/<manifest-slug>.zip`. Import just that model and verify its current
public listing license without an API token:

```bash
.venv/bin/python tools/download_vehicle_models.py --assets assets/vehicles --model ural-4320
```

The preparation command is offline. Completed comparisons are reused when their
model hashes, renderer signature and image hash match. Rendering can resume after
interruption. Scene, image and triangle-budget validation precede publication.

`downloads/`, `source/` and `models/` contain local ignored assets. Preparation code,
manifests, credits, license evidence and comparison PNGs are trackable inputs for
review. Source PNGs elsewhere in the repository are unaffected.

## Default vehicle colors

The [LoD builder](../../tools/prepare_vehicle_lods.py) bakes the muted town
palette into the runtime assets for the viewer and multiplayer client. The
Golf Mk1 retains its original colors and provides the blue-grey glass reference.
The [offline filter](../../src/vehicle_texture.py) works from each selected
source GLB once. All four levels use the same result. It preserves transparency,
non-color maps, authored texture coordinates and fitted geometry.

- The Corolla, Golf V, S 500, Grand Vitara and V70 use the full-strength
  photographic filter. It enlarges the 128×128 images to 512×512, compresses
  baked lighting and smooths nearby colors while preserving edges.
- Other textured vehicles retain the authored graphics. Color and neighborhood
  filters distinguish glass from paint where the atlas allows it.
- Untextured parts use named material swatches converted from sRGB to linear
  glTF factors.
- The [wheel filter](../../src/vehicle_wheels.py) adjusts the original rim
  and rubber pixels within measured areas of each texture atlas. It also
  shades recessed metal, the upper tire surface and separate Fiat wheel well
  liners through vertex colors. The builder applies those colors after mesh
  reduction so the simplifier makes the same choices at every level.
- The [Swift material pass](../../src/swift_materials.py) runs after each
  level is simplified. It identifies six windows by their fitted openings
  and four tire shells by connectivity. LOD0 also groups the rim triangles
  separately. All groups share the original positions and normals and
  preserve every triangle and its winding. The windows
  use opaque blue-grey glass and the tires use dark rubber. The pillars keep
  the body finish. A local tint gives the rims the same muted alloy color
  as the rest of the fleet.

### Paint variants

The viewer and multiplayer client use [per-car paint](../../src/vehicle_paint.cpp)
by default. Every fifth vehicle retains its original muted finish. The others
use a stable selection from eight civilian swatches or four subdued military
colors for the Ural. Vehicle index determines the selection, so movement,
visibility, wheel animation and camera distance do not change it. Clients
use the same replicated indices without sending extra appearance data.

At model load, the renderer samples the roof, hood and doors of LOD0. Projected
triangle area determines the dominant opaque material and the median color
of its textured panels. This avoids counting unused background, wheel detail
or other cars in a shared texture. A solid material needs only a material
mask. Textured models use soft color matching plus per-atlas exclusions for
similar-looking parts such as windows, lamps, plates, wheels and canvas.
These fits are approximate on photographic textures. Review the exclusion
regions and the [asset checks](../../tests/test_vehicle_lod_renderer.cpp)
when replacing an atlas or changing UVs.

The [paint pass](../../src/vehicle_paint.cpp) stores coverage in the unused
alpha of opaque base colors. Once the source paint is measured, the
[photo pass](../../src/vehicle_photo_finish.cpp) simplifies the panel tones,
glass, lamps, grilles and wheels on the Corolla, Golf V, V70, Grand Vitara and
S 500. The Focus and kei truck get smaller edits to windows, lamps and wheels.
These fits use pixel coordinates on the known source layouts. Check both the
paint exclusions and the fitted shapes if an atlas changes.

Lower detail levels receive the same coverage and any redrawn colors,
downsampled from the near model. An atlas shared with a masked or transparent
material keeps its original appearance. The [shader](../../shaders/basic.frag)
applies the selected color using the prepared panel luminance before lighting.
Variants share geometry, textures and instanced draws. The source GLBs and
installed LoD files stay unchanged.

### Body finish and road grime

The paint choice and the degree of wear vary independently. The renderer
derives an age and a dirt pattern from the stable vehicle index, including
for vehicles with their original paint. The Lada, early Golf, Fiat 126p and
Ural tend to show more wear. The Swift, Passat and S 500 tend to stay
cleaner. These are artistic choices and leave the paint palettes intact.

The last component of the existing finish attribute holds an exact 24-bit
integer. The two lamp bits and sixteen impact bits occupy the low end.
Three bits each for age and pattern occupy the high end. Pattern zero
disables the paint treatment on a model without a valid paint mask.
The [vertex shader](../../shaders/basic.vert) isolates the impact bits
before deforming the panels.

At model load the CPU [bakes a finish mask](../../src/vehicle_finish.cpp)
shared by all instances and detail levels of that type. Each 512 × 128 linear
RGBA8 texture stores dust, rust, exposed metal and panel shading. The 18
textures with mipmaps take about 6 MiB. The side profile extends around the
bumpers and uses the near model's wheel centers, including both rear axles
on the Ural. This also covers solid materials and panels that reuse UVs.

The [fragment shader](../../shaders/basic.frag) samples the mask using
undeformed chassis coordinates. A small offset and noise from the shared
damage texture vary the pattern by vehicle. Scratches and rust fade out by
16 m and the broader shading by 40 m. Paint and glass highlights follow the
viewing angle. The sky and treeline are approximations computed from the
reflection direction. The [lens fits](../../src/vehicle_appearance.cpp)
control visible lamp surfaces separately from the positions of the beams.
Check the lens centres, arch locations and paint exclusions when replacing
a model. None of these effects change collision or vehicle condition.

[Cosmetic detail](../../docs/VIEWER.md#settings) keeps all paint variants,
lamp signals, broken panes, impact damage, tyre contacts and engine smoke.
Off skips added ageing. Low uses fading and the dust and panel channels of
the shared mask. Cached and Full also apply the noise, chips, rust, trim,
glass and sky highlights, including the Ural's exterior cab reflections.
These view-dependent effects remain live in both modes.

### Swift lamp texture

The [lamp layer](swift-lamps.png) contains the projected headlights, fog lights,
taillights and center lamps. The [projection](../../src/swift_lamps.py) mirrors
each corner across the car and keeps the inner shell on plain paint. After
mesh reduction the builder replaces the body's empty UVs and composites the
layer over the existing paint. The glass and tires keep their own materials
and UVs. The bake supplies the unlit lens colors. The [runtime vehicle
shader](../../shaders/basic.frag) adds brake and reverse emission over
the rear lenses using [chassis-local fits](../../src/vehicle_appearance.cpp).

The regular LoD build uses the editable layer directly. To recreate it from
the original white lens and reflector meshes, run
`.venv/bin/python tools/bake_swift_lamps.py` before rebuilding the LoDs.
Use `--output build/swift-lamps.png` to preview a new bake without replacing
the artwork. Only this optional step needs the original Swift GLB.

### Applying the palette

Run the [vehicle LoD build](#vehicle-lods) to update an older cache. Existing
packaged clients pick up the colors when their asset pack is rebuilt and
replaced. The downloaded and selected GLBs retain their original materials.

### Standalone photo previews

The [preview command](../../tools/filter_vehicle_textures.py) reads the five
original photographic textures after source extraction. Omit `--vehicle` to
process all five.

```bash
.venv/bin/python tools/filter_vehicle_textures.py --vehicle toyota-corolla-1999 --strength 0.5 --output build/vehicle-textures/light
.venv/bin/python tools/filter_vehicle_textures.py --strength 1 --output build/vehicle-textures/muted
```

This command exports PNGs named by vehicle slug without changing the active
publication. Strength blends from bicubic enlargement alone (0) to the default
texture treatment (1), including the wheel faces. Keep the
[asset credits](CREDITS.md) and identify the
color filtering and enlargement when sharing the PNGs.

## Verification

The CMake `vehicle_mesh_simplify` target was configured and built offline using
cached dependency sources. Four focused regressions cover full parent transforms
and reflections, scene-instance budgets, equivalent-material merging and texture
orientation. Every selected GLB is also checked independently with trimesh for
its actual scene triangle count; source archive and GLB hashes are verified.

## Vehicle LoDs

The preparation command generates a local texture inventory (`LOD_REPORT.md`),
comparison overview (`lod-comparisons/overview.png`), and machine-readable report
(`lod-report.json`). These outputs are excluded from Git.

`tools/prepare_vehicle_lods.py` builds four static levels from each **selected**
prepared mesh, never from an already reduced LoD. LOD0 retains its geometry;
LOD1/2/3 request 65%/35%/15%, with geometric error limits of 1%/2.5%/4%.
Material borders and texture-atlas discontinuities are protected. Redundant
hard-normal splits can collapse within the error limit. Measured counts
can exceed the requested budget; a 144-triangle car needs little simplification.
After the [color treatment](#default-vehicle-colors), images are capped at
1024/512/256/128 pixels, preserving aspect ratio. Only the five photographic
atlases are enlarged. Their four runtime sizes are 512/512/256/128 pixels.

```bash
cmake --build build/vehicle-asset-check --target vehicle_mesh_simplify -j4
.venv/bin/python tools/prepare_vehicle_lods.py --helper build/vehicle-asset-check/vehicle_mesh_simplify
```

Rebuild the helper when updating the preparation code: its private binary
protocol now includes seam protection. Generation is offline and publishes
content-addressed GLBs under `models/lod0/` through `models/lod3/`, followed by an
atomic `models/lods.json` replacement. Existing caches are preserved. Source and
LoD SHA-256 hashes, triangle counts and paths are validated at runtime. Missing,
stale or malformed caches fall back to the procedural car without mixing levels.
GLBs, the runtime publication, LoD reports and LoD previews are ignored.
The generation settings and preparation code are version controlled.

The viewer and multiplayer client share uploaded assets by config ID. At a
60-degree vertical FOV the nominal transitions are 20/50/100 m, with 10% hysteresis;
outward changes occur at 22/55/110 m, inward changes at 18/45/90 m. Scope zoom
retains detail by apparent size. Cars beyond 300 apparent meters are culled;
occupied cars retain LOD0. `--no-vehicle-lod` keeps LOD0 and disables the cutoff in
the standalone viewer. Camera, sun-shadow and flashlight-shadow passes use the
same selected mesh, each with its own frustum. These policies do not change
physics, network updates, entry points, seats, collisions or simulation cadence.
Opaque and masked parts are instanced by type, LoD and source material/primitive.
Each group's rigid transforms stream once per pass through an orphaned instance
buffer. Transparent parts remain individually drawn in global back-to-front order;
the prototype fallback batches chassis and independently posed wheels separately.
Use `--no-vehicle-instancing` to compare individual draws at the same LoD settings.

A refittable BVH combines the apparent-distance region with each pass's own
frustum. It retains off-camera shadow casters and conservative bounds over every
LoD, plus suspended prototype wheels. Pose revisions come from physics motion
and explicit multiplayer poses; cached matrices and spatial bounds update only
when changed. The tree rebuilds when the population changes. A lightweight
revision check still runs once per car each frame; visibility selection no longer
scans every car for every pass. Refits preserve the original tree partition.

`Renderer::vehicleStats()` reports selected levels, camera triangles/draws,
instanced and transparent draw counts, range candidates, BVH node/instance tests,
changed spatial bounds, cars with rounded tires, cars with independently
posed wheels, wheel uploads and resident wheel sets.

### Close wheel meshes

The [builder](../../src/vehicle_lod.py) groups the existing tire triangles
in a separate LOD0 mesh on 13 variants. Each mesh contains all four wheels.
The [viewer](../../src/vehicle_wheel_detail.cpp) measures their fitted centers,
widths and radii from the indexed vertices. It uses three wheel layouts.

- `vehicle-wheel-photo` uses the original face texture on the Corolla, Golf V,
  S 500, V70, Grand Vitara and kei truck. The face orientation comes from the
  outer cap's UVs, including any reflection.
- `vehicle-wheel-rubber` pairs with `vehicle-wheel-rim` on the Swift, Corsa,
  Passat and three Fiats. The rim selector takes complete metal components
  so the exhaust, trim and wheel well liners stay on the body.
- `vehicle-wheel-capped` keeps the Lada's textured hubcaps. Its wheels sit
  up to 6 cm above the fitted ground plane. The viewer lowers each affected
  wheel and its cap together so the tire clears the fender. On the other
  variants the viewer closes gaps under 3 cm by extending the rubber around
  the original hub.

The [renderer](../../src/vehicle_renderer.cpp) builds 24-sided tires on the
first camera or shadow draw of a qualifying LOD0 car within 18 actual meters.
The car switches back at 22 m or on leaving LOD0. Zoom, occupancy and
`--no-vehicle-lod` cannot extend this physical range. Cars of the same type
share the extra GPU geometry. It is released after a full unused frame.
The original wheels remain available for any car outside this range.
LODs 1–3 keep their original draw grouping. Older assets without the named
meshes continue to work with their original wheel shapes.
Run `tools/prepare_vehicle_lods.py` again to update an older cache.

The static GLB counts and offline previews show the original wheels. For these
13 variants the viewer instances one rounded front-right wheel at all four
measured hubs, including on parked cars. A photographic set uses 1,536 triangles.
The other sets use 1,920 plus the original rim or hubcap detail. Solid alloy
colors share the rubber draw. Textured faces use a second draw with an existing
LOD0 texture. On the five photographic cars and the Swift, a shader mask inside
the front wheel openings keeps flat body panels from covering a turned rim.

### Moving wheels

All 18 variants use steering, spin and suspension from four wheel assembly
transforms, including replicated poses. The 18/22 m range and LOD0
requirement apply to motion. The renderer rotates the right-facing wheel
180° for the left side, scales it to each tire's width and radius, and keeps
offsets from suspension anchors fixed in chassis space. This keeps the hubs
in the arches as the wheels spin. The camera, surface buffer and shadow passes
use the same geometry. No additional physics or network messages are needed.

On five variants, [offline selection](../../src/vehicle_wheels.py) groups
complete wheels that share a texture atlas with the chassis. The
[loader](../../src/vehicle_rolling_wheels.cpp) joins both index ranges in one
buffer, body first. Neutral and distant cars draw the entire buffer. A changed
pose selects the body range and one additional instanced draw per type and
pass for all its nearby moving wheels. Other body materials stay separate.

- `vehicle-wheel-rolling` keeps the original tire and textured rim on the
  Golf Mk1, Focus, Astra and Octavia. The moving wheel's outer tread is
  fitted to a circle so an oval scan cannot lift the tire off the ground.
  The Golf still draws 904 triangles.
- `vehicle-wheel-oi25` keeps the Ural's hub fittings and rebuilds the rotating
  tire with 20 sides using the original tread and sidewall atlas. Its unloaded
  630 mm radius and loaded 583 mm axle height put the lowest 47 mm below
  the road on level ground. This avoids spinning the baked flat contact patch
  up the side of the wheel. The active close model draws 3,791 triangles.
  The spare stays on the chassis. Both rear axles share the rear wheel pose
  on their respective side, with the 1.4 m spacing preserved.

### Fitting and runtime behavior

`lod-settings.json` records reviewed source yaw corrections. Each vehicle TOML
provides its fitted length, full width, height and physical body width. See
[dimensions, original scale and variant assumptions](DIMENSIONS.md).
Before LoD reduction [passenger car fitting](../../src/vehicle_body_fit.py)
scales the original shell and imported cabins linearly along each axis.
It measures width without tires or mirrors and height from the neutral road
plane. [Existing mirrors](DIMENSIONS.md#existing-side-mirrors) get a separate span.
Each tire and rim follows its own hub, with equal vertical and longitudinal
tire diameters. The kei truck and Ural have separate body and tire adjustments
in `src/kei_truck_fit.py` and `src/ural_fit.py`, respectively.
Tire bottoms remain 0.68 m below the chassis origin, X right, Y up, -Z forward.
Settings and runtime LoD manifests use version 2; old or differently fitted
publications fall back as a whole. Parent transforms and reflections are
baked once; equivalent material draws are joined. Focus/Astra legacy diffuse
materials are converted to base-color input for this shader; imported PBR effects
are not reproduced. The procedural fallback also animates its wheels.
The [collision profiles](../../src/vehicle_collision.cpp), tire hulls, seats
and lights use per-model fits independent of the displayed LoD.
These remain approximate fits with limited interior detail.

Portable asset ZIPs include the active LoD publication, its source GLBs for
checksum validation, and the required credits. The [packager](../../src/asset_pack_vehicles.py)
checks each stock variant and compares the ground plane and all three extents
with the runtime fit. Rebuild the LoDs after changing vehicle dimensions.
With no prepared models installed, the packager warns that the game will use
prototype cars. Linux and Windows applications supply the matching vehicle
definitions, seat and steering fits, and cabin code. Install the town asset ZIP
alongside the application to use the detailed cars.

The truck has two cab seats and side entries, a 710 kg empty mass reference, and
a forward cabin collider that leaves the bed open above the lower body. Its
1.395 m physical body width excludes the mirrors' 1.7045 m full visual span;
height is 1.715 m and wheelbase is 1.900 m. Its source has an opaque, double-sided exterior
and no authored interior. The `single_sided` setting enables backface culling on
its runtime derivatives so seated players can see out through the painted windows;
the downloaded source and selected source GLB remain unchanged.

### Simple interiors

The [interior builder](../../src/vehicle_interior.cpp) fits untextured,
vertex-colored quads to each of the twelve hollow passenger cars
and the kei truck. It uses the wheel positions, tire sizes and suspension
travel for clearance. In cars the firewall closes off the front wheels and
engine, and a divider and short shelf separate the cabin from the trunk.
The truck has a low central footwell, raised covers over the front tires
and a wall ahead of the bed.
All thirteen have two front seats with beveled cushions, tapered backs and
headrests. The cars also have a two-place rear bench between the wheel tubs.
The cabin floor continues under the bench, with a separate luggage floor
behind the seat back.
The three-spoke steering wheel has a twelve-sided rim that turns about
a fixed column. The whole cabin uses 170 quads per car and 143 in the truck.
The three Fiat 126p variants, Passat B8 and Ural
keep their existing interiors.

The [renderer](../../src/vehicle_renderer.cpp) builds both meshes once per type
from the current publication. It removes obstructing internal faces of the
Swift, S 500 and V70 from the two closest render copies. This trimming only
affects rendering. Both rows of seats follow the eye positions in the
vehicle TOMLs. The wheel, floor and driver's pose use
the same [seat fits](../player/README.md#vehicle-seat-fits). Only the seated
camera sees through painted glass. The physical pane can still stop a shot.

Closed bodies draw the interior only within the vehicle bounding
sphere. Open panels and broken glass also expose it at LOD0 and LOD1.
Fixed trim and moving wheels each take one instanced draw per visible type
outside the moving panel passes.

`viewer_vehicle_interior` checks the stock fits, seat surfaces, steering rims,
sightlines and tire clearances without a GPU.
`viewer_vehicle_lod` tests policy and stale/invalid publications without a GPU.
`viewer_vehicle_lod_renderer` loads all 18 types when the local cache exists,
checks wheel poses, draw batching, distance/zoom/occupied selection and GL state,
writes per-type captures, and checks moving and parked spatial bounds in a
1,000-car population. It also records
a 192-car diagnostic in `build/vehicle-asset-check/vehicle-lod-renderer/`.
The latter returns CTest skip code 77 when assets or a graphics context are absent.
The diagnostic times complete 960×640 render calls with shadows off, six warmup
frames and four alternating 20-frame rounds of near individual, LoD individual,
and LoD instanced drawing. Simulation is not advanced between variants. Blocking timestamp queries
are confined to this diagnostic. Its timings do not isolate texture size from
mesh reduction or predict performance in the generated town.

## Ural-4320 military truck

Brout's complete textured model is reduced from 8,492 to **2,996 triangles**.
Its 180-degree yaw correction puts the hood and single front axle along runtime
−Z. The [cargo truck fit](DIMENSIONS.md#ural-4320-cargo-truck) retains the
7.366 m length and adjusts the cab, platform, canvas and mirror span. Four
triangles connect the outboard mirrors to the cab, bringing LOD0 to **3,000
triangles**. The six road tires and their separate hub parts follow the three
axles. The transverse spare behind the cab keeps its unloaded diameter.
Two cab positions, side entry/exit points, headlights, diesel gearing, suspension
and service brakes are defined in `vehicles/ural_4320.toml`.

All six road wheels [move at close range](#moving-wheels).
All six tires have contacts while parked and driving. Each rear pair shares
a suspension carrier. The two tires spin independently in physics and share
the leading tire's displayed spin in the four replicated wheel transforms.
The [covered deck](../../docs/VIEWER.md#prototype-vehicles) supports crouched
players and loose cargo.
There are no cargo-bed seats or separate low-range/differential-lock controls.
The exterior is single-sided in runtime LoDs so the seated camera can see out;
the asset has no detailed cab interior. Source archives and selected source GLBs
remain unchanged by the runtime material setting.
