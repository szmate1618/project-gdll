# Runtime building floorplans

The standalone viewer, multiplayer client and server generate these interiors
from the map geometry they already load. Procedural houses need no town
regeneration, sidecar, serialized floorplan, network geometry payload or random
seed. The map GLB carries authored layouts for the
[Gödöllő palace](../assets/buildings/godollo-palace/README.md),
[police station](../assets/buildings/godollo-police-station/README.md) and
[Máriabesnyő basilica](../assets/buildings/mariabesnyo-basilica/README.md).
Each override replaces generic rules only for its recorded OSM building identity.
Authored metadata version 2 adds courtyard rings and a floor tiling that preserves
those voids, while version 1 palace maps remain supported.

Version 3 builds the walking surface of each storey from the union of its
room polygons and cuts out the stairs that arrive there. Only the ceiling
uses the full `floor_regions` tiling. This leaves open space over the basilica
nave and limits the lower floors to the occupied parts of the hillside.
Optional room `fixtures` are rectangles in local plan metres, ordered
`[minX, minY, maxX, maxY]`. They keep navigation paths clear of fixed
furnishings such as pews. The exported solids provide physical collision.

`building_shell` reads the shared wall axes, footprint and roof heights.
`house_floorplan` handles family houses; `prefab_floorplan` classifies apartment
blocks and fits their storeys, and `apartment_layout` builds their common areas
and apartment boundaries. `house_polygon` supplies simple polygon clipping,
containment and triangulation; `house_layout` chooses family-house ground
rooms and the first staircase, and `house_upper_layout` generates successive
floors. `house_layout_rules` shares window clearance, room splitting and ramp
fitting between them. `house_layout_geometry` emits their planes and door
panels. `floorplan_layer` owns streaming. Rendering and collision consume the
same generated result separately.

Buildings that do not produce a specialized family-house, small-building, low-rise, complex, utility, apartment or authored
layout still receive a walkable ground floor through
[`basic_floorplan.cpp`](../src/basic_floorplan.cpp). The slab projects the
published roof triangles to the main-floor datum, retaining concave boundaries
and courtyard holes. It adds no partitions or upper storeys. Buildings with
entrances stream near an open door, an open or broken window, or a permanent
crawl gap beneath a raised door. Buildings
without doors stream through the footprint spatial index within 20 m of an observer. Both
use the existing 30 m eviction distance and shared rendering/collision geometry.

## Stair treads

[Floorplan streaming](../src/floorplan_layer.cpp) keeps the original ramp
in the physical structure. In the render copy, it replaces each flight
with level treads, risers, side faces and an underside. The first and last
risers meet the landing edges. The [shared flight dimensions](../src/stair_geometry.cpp)
target an 18 cm rise and allow extra rise on steep flights to keep at least
22.5 cm of tread depth. Each wing retains its own floor material.

The [player foot solver](../src/player_ground.cpp) uses those dimensions
for remote players. The first-person controller, camera, physics, indoor
navigation and NPC movement still use continuous ramps. Exterior access
ramps keep their original appearance and slope. No map rebuild is needed.

## Eligible houses

This is a footprint heuristic, not a building-use label. A house needs a roof,
at least one prepared exterior door and an approximately orthogonal wall perimeter:

- Oriented bounding-rectangle area between 45 and 350 square metres, with at
  least 45 square metres of actual interior footprint.
- Both bounding-rectangle sides at least 5 metres; neither longer than 30 metres.
- Long side no more than 3 times the short side.
- Walls follow two perpendicular axes within **5 degrees**, with **at least
  75% of the bounding rectangle filled**. Modest corner cutouts, entrance recesses
  and extensions can pass. More deeply indented shapes still fail.
- One closed, non-self-intersecting boundary with at most 24 corners after
  removing collinear points. Courtyards, disconnected shells and open/branched
  boundaries fail. Repeated wall-triangle edges are deduplicated within 8 cm.

The rectangle follows transformed wall edges rather than world axes. Node
transforms, including reflections, are applied once. Explicit OSM use filters
run before these dimensions: a tagged shop, shed or apartment building cannot
become a family house just because it fits. Untyped buildings can still receive
a house layout when their geometry fits.

The highest exterior door heads establish the facade generator's main floor
datum, 2.1 metres below the head. Main doors stop at this datum even downhill.
Grey exterior landings align with the interior walking plane. At rises of
**30 cm or less**, entrances need no ramps: the player, zombies and dogs can
step onto the landing. Masonry closes the wall below these doors. The rise
includes the walking plane's 1 cm offset and is checked over the 1 m wide
doorway approach, including rendered terrain triangle boundaries.
Higher entrances with less than crouching clearance retain their side ramps,
triangular front cheeks, and open underfloor passages where the landing is at
least 40 cm above ground.

Where the 1 m wide approach beneath the landing has at least **1.15 m** of
clearance, the landing becomes a balcony without side ramps. This allows the
player's 1.10 m crouched body plus 3 cm clearance below a **2 cm lintel**.
Three double-sided, alpha-masked textured quads guard its front and sides:
one horizontal top rail with vertical bars underneath, without a lower rail.
The full quads block walking, like mapped fences. A separate interactive door
fills the lower doorway, up to 2.1 m tall. The masonry between the lower and
main leaves keeps them independent when the GLB is loaded. Terrain sampling
uses the rendered triangle boundaries along the doorway and landing approach.

The generated window infills supply distinct row-head heights.
Each additional row adds a full-footprint floor/ceiling plane at that row's
offset from the first row. Adjacent rows must be 2.4–4.2 metres apart. One row,
or no window data, does not invent extra storeys. A final ceiling sits 2 cm
below the lowest roof vertex. Implausibly short/tall shells and inconsistent
head heights are rejected conservatively.

The original rectangular case retains its existing layout choices. Irregular
houses use the same subdivision rules in the two main wall axes, then clip rooms,
partition spans, floors and ceilings to the actual boundary. Rooms must remain
connected and meet the existing size limits after clipping. Optional cuts are
skipped when their rooms or door approaches would extend outside the shell;
stairs and both landings must fit entirely inside it. A recessed exterior door
measures its preferred entry depth from its own facade. Window clearance remains
20 cm on every storey. Geometry never fills a missing corner with the bounding
rectangle or puts a staircase across exterior space.

## Small buildings

Small houses, garages and outbuildings use a separate `SmallBuilding` category.
This is a geometry heuristic: it does not infer residential use from an OSM
`building=yes` tag. Candidates must be below the family-house minimum envelope
or actual footprint area of **45 m²**, or minimum width of **5 m**, while retaining:

- At least **25 m²** of envelope and actual footprint area, and both sides at
  least **4 m**; long side at most **2.5 times** the short side.
- A closed, single near-orthogonal boundary with the same 5-degree wall-axis
  tolerance, 75% envelope fill and 24-corner limit. Courtyards remain excluded.
- A prepared exterior door and the same main-floor/window-row height checks
  used by family houses.

Each evidenced storey has one `open_room`, with no residential subdivisions,
partitions or internal doors. Window rows determine upper floors; missing rows
do not invent them. The shared ramp rules preserve doorway clearance, standing
headroom, floor cutouts and landings. Later flights avoid the preceding opening
and upper landing. An unfittable flight rejects the small layout and retains the
basic ground-floor fallback. Lower exterior doors retain the existing basement
policy, with the basement also represented as an open room.

Authored interiors, prefab blocks and family houses keep priority. Small layouts
stream through the existing door trigger and use shared rendering, collision
and navigation on the viewer, client and server. No map regeneration is needed.

## General low-rise buildings

The `LowRiseBuilding` category covers larger buildings without assuming an
apartment, commercial or industrial use. Existing authored, prefab, family-house
and small-building interiors retain priority. Classification reads the individual
shell geometry and requires:

- Actual floor area **180–2,200 m²**, short side at least **8 m**, long side at
  most **120 m**, and aspect ratio at most **8:1**.
- Wall height at least **2.4 m** and below **12 m**. A pitched roof is allowed;
  the ceiling stays below its lowest eave, without inventing attic rooms.
- A single closed near-orthogonal footprint, with the existing 5-degree and
  24-corner limits, occupying at least **80%** of its envelope. Courtyards and
  disconnected shells retain the basic-floor fallback.

Three layout variants reuse the existing circulation and safe-ramp geometry:

- **Corridor rooms:** elongated shells 8–22 m wide, at least 20 m long, with
  aspect ratio at least 1.5:1, use the common-corridor and room-bay template.
- **Compact rooms:** other shells at least 12 m wide, at most 35 m long, and
  aspect ratio at most 1.8:1, use rooms around common landing/lobby space.
- **Open halls:** remaining shells use one open room per storey, without
  internal partitions or doors. This also supplies the fallback if a corridor
  or compact partition cannot fit the actual footprint or window clearance.

Room regions are named `open_room`, with `corridor`, `lobby` and `stair_area`
for circulation. They are not labelled as apartments, living rooms, offices or
storage rooms: reliable building-use metadata is not available in existing maps.
A single-storey layout has lobby space rather than an invented stair area.

Main-door heads determine the floor datum. Window rows determine upper floors;
missing rows never invent storeys. Each storey must retain at least 2.4 m of
headroom, floors cannot cross panes, and room partitions retain 20 cm of window
clearance. Existing basement-door policy also applies. If an open layout cannot
fit safe connecting flights, the building retains its basic ground-floor slab.

Only shell metadata is cached at startup. Internal-door capacity is reserved
from loaded window rows and sorted building identities, and layouts still
generate lazily through the normal open-door streaming trigger. Client, server
and viewer share generation, collision and navigation without a new sidecar or
map regeneration.

## Explicit OSM use, industrial buildings and garages

Original building use is separate from the geometric layout category.
The loader requires version 2 for `osm_building` wall metadata and
`building_detail` groups. Wall metadata records the original `building` and
`building:levels` strings and any direct activity tags. The loader indexes
these by stable building identity. `HouseFloorplan::osmBuildingType` retains
the source type even when only the basic slab can be fitted. The viewer and
multiplayer use geometric heuristics when metadata is absent. Authored
floorplans have their own format, independent of these wall fields.

Authored layouts remain first. For other buildings, explicit source use has
priority over dimensions: houses cannot become prefab apartments, apartments
cannot become family houses, and other explicit nonresidential types never
receive either residential layout. `building=residential` permits either
residential topology; missing/`yes` tags without activity evidence retain geometric inference. Neutral
small, low-rise and complex topologies remain available to other uses while
preserving their explicit type. Roof/carport structures retain only the basic
floor and do not count as enclosed interiors for lighting or encounters.

`industrial`, `garage` and `garages` use `utility_floorplan` before all geometric
heuristics. Defaults are an open industrial hall, an open private garage, and
an open garage block, respectively. Complex footprints use connected open
sections with their actual boundaries, courtyard voids and local roof heights.
No residential partitions are invented. Garage, workshop and warehouse
activities now receive [dedicated furnishing profiles](INDUSTRIAL_INTERIORS.md);
roomy simple workshops and warehouses can fit storage and staff WC rooms.
Other utility halls retain their open layout. Existing prepared
lower doorways retain their supporting basement floors under the shared
basement policy; utility use alone never creates a basement.
Original mapped building components remain separate. The present facade doors
are generated, so their spacing is not evidence for subdividing garage blocks
into private bays; blocks stay open until mapped bay/entrance evidence is available.

Utility layouts default to one ground floor regardless of roof height or the
number of generated window rows. Only a valid integer original `building:levels`
between 1 and 16 permits additional floors. Floors align to compatible window
rows or fit uniformly within the usable roof height; they may not cut windows.
Every retained level needs 2.4 m headroom, and fitted stairs/passages
must pass the shared supported-navigation check. Small garages use the same
geometry validation with a 1 m² preparation floor instead of the old 25 m² / 4 m
classification limits; actual doorway and player clearance decide access.
Unsupported geometry/levels retain a basic slab and the original source use,
never a different use inferred from its shape.

New map generation embeds use metadata automatically. To update an existing
published map from its recorded cached OSM source without rebuilding geometry:

```sh
.venv/bin/python tools/apply_building_use.py
```

The updater preserves binary geometry and transforms, validates the staged map,
rebakes navigation and backs up originals under `output/building-use-backups/`.
It uses `config.json` and the OSM path in `report.json`. Use `--map`, `--config`
and `--osm` for other prepared inputs.

The building-use, palace and police-station updaters refresh matching trees,
forests, parked cars, guardrails, poles, streetlights, water and crops beside
the map or in its `osm/` folder. Use `--companion PATH` once per additional
layer, such as a forest configuration outside the map directory. A stale
fingerprint stops publication. If a replacement fails, the updater restores
the previous files.

## Small shops and convenience stores

Small-shop layouts refine the existing utility interiors using direct source
evidence. `shop=convenience`, `supermarket`, `grocery` or `superette` selects a
grocery profile. `general`, `variety_store`, `newsagent` or `kiosk` selects
general retail, as does `building=retail` without a shop subtype. Explicit
residential priority remains unchanged. Vacant shops, vehicle sales/parts,
repair businesses and unrelated retail categories keep their existing layouts.

Eligible shops have **12–600 m²** of ground-floor space and at most **three
evidenced storeys**. Upper floors, basements and connected sections retain the
existing utility rules. Ground rooms carry explicit sales-floor, stockroom and
staff-toilet purposes; upper rooms do not acquire invented shop roles.

Where the shell permits, a rear or lateral service strip provides a stockroom
and staff toilet, connected by **90 cm** and **80 cm** internal doors. Every
prepared ground exterior entrance stays in the sales area: generated facade
doors do not establish customer-versus-delivery use. Partitions clear windows,
door swings, stairs and the actual **45 cm** doorway navigation approaches with
the existing **35 cm** navigation margin. Tiny, irregular or complex shops can
retain an open sales floor when service rooms cannot fit safely.

The loader reserves two stable internal-door slots before streaming. Layouts
are generated independently on both peers; `shopFloorplanVersion` participates
in the multiplayer fingerprint. Unsupported candidates retain ordinary utility
or basic-floor fallbacks, without changing their recorded building use.
The [shop interior guide](SHOPS.md) covers physical fixtures, merchandise,
session persistence, multiplayer and the publication audit.

## Secondary activity evidence

`building_activity` identifies activity independently of the original building
category. A `building=commercial` with `shop=car_repair` stays commercial and
receives an open workshop layout. `HouseFloorplan::activity` and
`activityEvidence` record the selected activity and exact source `key=value`,
including on basic-floor fallbacks. Explicit residential categories retain
their residential layout eligibility even if an activity is also recorded;
one tenant's use must not turn a whole apartment building into a workshop.

Version 2 metadata retains `shop`, `amenity`, `healthcare`, `industrial`, `craft`,
`office`, `service`, `man_made`, `building:use`, `building:usage` and `parking`.
Names, operators, land-use context and disused/abandoned tags are retained for
review but do not independently classify a building. Only tags directly on the
source building feature are used: no nearby business, POI point, or site-wide
industrial polygon is assigned to every building it touches. The existing-map
updater adds these tags from the recorded cache without a new download.

Strong evidence selects these open layout variants through `utility_floorplan`:

| Evidence | Activity/layout |
| --- | --- |
| `shop=car_repair`, or repair/inspection service tags on a vehicle business | Workshop |
| `building=warehouse`, `industrial=warehouse` | Storage hall |
| Other explicit `industrial=*` | Industrial hall |
| Production crafts such as carpentry, metal construction or welding | Workshop |
| `shop=tyres` without repair evidence | Tyre retail space |
| `shop=car`, `car_parts`, `hardware`, `doityourself` | Showroom, parts shop or hardware shop, respectively |
| Other `shop=*`, `building=retail` | Open retail space |
| `office=*`, `building=office` | Open office space |
| `building=commercial` without a more specific activity | Open business space |
| `amenity=car_wash` | Vehicle wash space |
| `amenity=fuel` | Fuel-station service area; not a private garage |
| Healthcare, hospitality or public-service amenities, or waterworks infrastructure | Open service space, retaining the activity subtype |
| Enclosed `amenity=parking` with `parking=multi-storey/underground` | Parking space; never inferred private garages |

These variants identify use and provide open floor geometry with activity
labels. They do not invent machinery, fixtures, stockrooms, repair bays, office
partitions or vehicle ramps. They retain the same source-level storey evidence,
roof/footprint clipping, prepared lower-door support and supported-access checks
as industrial/garage layouts. Explicit garage/garage-block categories retain
their layout priority. Source `building:use/usage` industrial, warehouse or garage
values can refine otherwise unspecified use.

Tanks, gasometers, silos and water towers identified by building/man-made tags,
and man-made chimneys, receive no procedural interior or basic-floor fallback.
Their exterior scene and collision remain intact. No room or encounter is
created inside these special structures.

## Complex footprints and connected wings

`ComplexBuilding` is a final specialized fallback after authored, source-use,
prefab, family-house, small-building and low-rise interiors. It handles deep L/U
footprints, courtyard rings and walls outside the existing common-axis tolerance.
The original generators retain priority and their dimension limits.

`building_sections` reads the actual outer boundary and holes from the footprint
index. A vertical sweep creates exact convex tiles; adjacent tiles merge only
when their convex union has the same area. Missing corners and courtyard voids
cannot be filled by a bounding rectangle. Tiles are construction geometry, not
individual rooms. Collinear points are simplified, ordering is deterministic,
and disconnected components receive no invented connections.

Each section has its own wall axes. Room and staircase fitting happens in that
frame; final meshes, doors, ramp endpoints and passage segments are emitted once
in world coordinates. The lowest overlapping roof surface sets the section's
ceiling conservatively. Upper floors derived from window rows are retained only
where the local roof permits at least 2.4 m of headroom. Mixed-height wings can
therefore have different numbers of floors. Entrance-level footprint tracing
ignores upper wall faces at roof-height steps. Missing window rows do not invent
upper storeys. Ground and upper-floor datums must agree across wings; prepared
lower-door elevations may differ between basement wings.

Shared section boundaries are explicit open passages. They reserve approaches
for room layouts; section cuts do not automatically become physical walls.
Room fitting reuses corridor/landing templates or simpler house subdivision,
with neutral room labels. Awkward sections remain open rooms. A neighbouring
wing can provide an upper floor's staircase if a safe flight cannot fit locally.
Internal doors occupy a deterministic capacity reserved before activation.

Navigation joins rooms across explicit open seams into a continuous walking
space on each physical floor. Clearance is measured from actual exterior walls,
courtyard edges, remaining partitions and stair cutouts. A sweep cut through an
open floor does not create another wall or doorway. Thin construction fringes
without a body-sized standing position share a supported representative in
their connected space; an occupiable room without floor support still fails.
Separate walking components retain separate graph hubs and must each reach a
real entrance. An immutable visibility graph is prepared once per shared space
and reused for its room, door and staircase paths. Each waypoint must pass
the walking checks before linking. Routes validate both endpoints and can
reuse those waypoints while the same walls and cutouts apply. Additional
room-specific cutouts require new corner candidates and clearance checks.

Segment checks skip edges outside the route segment's bounding box expanded
by 36 cm. This includes a 1 cm rounding margin for the preliminary test.
The exact distance check still enforces 35 cm of clearance. See the
[interior loading measurements](benchmarks/crowd-and-interiors-2026-12-19.md#integrated-navigation).

Each complex room retains its wing's actual floor elevation. Basement wings
keep their independently prepared lower-door datums and staircase geometry;
only equal-height floors receive flat seam connections. A lower doorway above
the player step limit cannot pass validation by projecting its node down onto
the floor. Shared spaces permit an upper room to use a neighbouring wing's
existing staircase without inventing a flight or dropping that upper storey.

Before installation, a navigation graph must connect every retained room and
every exterior doorway approach to an entrance through supported room paths,
passages and ramps. If the subdivided layout fails, an open-section layout is
tried. If that also fails, the basic floor is retained. A 2 mm support overlap
at ramp landings avoids float32 gaps between independently transformed wings.
Per-section interior volumes preserve local roof-height containment for lighting
and encounter lifetime; a lower roof beside a higher wing is outdoors.

Preparation is bounded to 25–10,000 m², at most 128 boundary vertices across
16 rings, 512 initial tiles, 64 merged sections and 16 evidenced storeys within
50 m. These are conservative implementation limits, including the existing
interior-sun boundary capacity. Only footprint/section metadata is cached at
startup; rooms and meshes remain lazily streamed as one building with the
existing open-door trigger and 20/30 m activation/eviction distances.

Regression fixtures cover narrow construction tiles, partial openings and real
partitions, courtyard routes, unsupported floors, reflected/transformed wings,
and distinct basement elevations. The walking tests physically climb every
retained stair in the mixed-basement fixture; multiplayer tests independently
compare generated room elevations and navigation paths on both peers.

## Prefab apartment blocks

This separate heuristic applies to larger shells; it does not establish their
actual construction method or use. Classification reads **only the individual
building's wall and roof geometry**, never windows, doors or neighbouring
buildings. It requires:

- A closed, approximately orthogonal footprint, within 5 degrees of its two
  wall axes, without courtyard holes, occupying at least 80% of its envelope.
- Actual footprint area **180–2,200 m²**, and wall height **12–50 metres**.
- Roof relief at most **0.5 metres**.
- Either a slab: short side **8–22 m**, long side **20–120 m**, aspect ratio
  **1.5–8**; or a compact tower: both sides **12–35 m**, aspect ratio at most
  **1.8**. A shell satisfying both uses the slab template.

Height starts at the highest sampled wall base plus the facade generator's
8 cm foundation skin, avoiding a buried downhill wall extending the estimate.
The nominal storey count is rounded from height / 3 m and clamped to **4–16**.
The shared outline limits of 24 corners and one connected perimeter apply.

Generating a usable interior subsequently needs an existing exterior door.
Windows and doors fit the already-classified building: matching window-head
rows can align its floor heights, and partitions must clear windows by **20 cm**.
Repeated upper partitions respect the union of windows on every storey. A
separating floor cannot intersect a pane. Missing panes use evenly spaced
floors from shell heights. A shell can qualify but fail layout fitting; no
partial interior is installed in that case.

A slab has a **2 m common corridor** along its long axis, with apartments on
both sides and a stair core near one end. Deterministic bay lengths target
**6–9 m** and move into window gaps when necessary. A compact tower has a
central landing with up to four surrounding apartment regions. The ground
floor adds lobbies from exterior entrances to the common circulation; upper
floors repeat one common/apartment template. Small remnants merge into an
adjacent apartment or become part of an adjoining lobby. Each retained apartment
has at least **25 m²**, bounding sides of at least **3 m**, exterior-wall contact,
and exactly one **90 cm interactive entrance opening inward** from common space.
Each flat has a stable building/storey/stack identity, its own room indexes and
the reserved ID of its common-space entrance. Room ownership and explicit
hall, bathroom, kitchen, living and bedroom purposes survive geometry creation;
common circulation has no flat owner.

Flats are subdivided into a bathroom and living space, with a separate kitchen
and one or two bedrooms where the footprint, window gaps and door approaches
permit. Compact flats retain a studio living/sleeping/kitchen space. Repeated
upper floors use the same partitions, keeping kitchens and bathrooms aligned.
Each internal room has an interactive door onto the flat's circulation.
Template fitting checks the runtime navigation margin of **35 cm** and paths
to the actual **45 cm doorway approaches**, including clipped facade notches.
An unsafe entry fringe or a flat that cannot fit a bathroom and living space
rejects the prefab candidate; the ordinary streaming fallbacks remain available.
Door reservations include these internal doors before any interior is loaded.
`prefabFloorplanVersion` participates in the multiplayer content fingerprint
because peers generate these partitions and stable door IDs independently.

The **3.5 × 8 m** stair core contains two alternating 1.1 m ramp bays, with
86 cm end landings and circulation beside the core. Successive flights reverse
direction and use different bays so the next flight and its cutout do not block
the incoming landing. Each transition uses the same walkable inclined-plane
geometry and 2.05 m head-clearance cutout as family houses. The final ceiling
has no stair opening. Common boundaries remain open; apartment partitions use
simple full-height quads and a quad above each doorway.

Common spaces receive fixed handrails, landing guards, numbered entrance
plates, ground-lobby mailbox banks and a utility cupboard where space permits.
All details use colored boxes, including the number segments, with at most five
additional draw batches per block. Placement preserves door swings and stair
approaches. Landing guard sections that intersect another flight's standing
walking path are omitted. These fixtures belong to the streamed structure and
its static collision, while flat contents use the separate physical-item path.

Rooms tile the actual footprint, including modest recesses or skewed facades.
Clipping keeps small facade fragments until adjacent tiles are joined; common
areas wrapping around the stair core are represented by simple adjoining
polygons, without inserting extra walls. Common boundaries at least 75 cm
wide become open passages. Navigation measures clearance against the walls
of the connected area, retaining real partitions and stair openings. Fixed
lobby and stair details reserve the paths computed by the same graph.
Disconnected areas, unusable door approaches or an unfittable core reject
that candidate layout.

To audit an existing publication without changing it:

```bash
cmake --build build -j4 --target test_apartment_layout audit_prefab_interiors
ctest --test-dir build -R '^viewer_apartment_layout$' --output-on-failure
./build/audit_prefab_interiors output/godollo.glb
./build/audit_prefab_interiors output/godollo.glb --check-common
```

The optional second audit argument selects one building identity. The report
counts generated flats and checks exclusive room ownership, essential room
purposes and navigation from exterior entrances to every room.
`--check-common` additionally samples a standing-player capsule every 8 cm along
graph edges against the new fixed details, independently of graph connectivity.
The audit lists missing doors with threshold heights, isolated doors and
landings, and counts of unreachable rooms by kind. The [December walk and
warning audit](benchmarks/prefab-walk-2026-12-10.md) includes the command
for the optional multiplayer `walk_prefab_interiors` target, the results for
each [November warning](benchmarks/prefab-interiors-2026-11-16.md), screenshots
and the remaining [playability tasks](../tasks/prefab-interiors.md).

## Ground-storey rooms

Each exterior door independently has a **95% chance** to request a full-width
entry area, preferably **2 metres deep**. Doors on the same facade share an entry polygon when
any request succeeds, with aligned internal doors for the successful requests.
Opposite facade entries remain separate. Strips are carved in stable facade
order so polygons do not overlap. Entry walls search both shallower and deeper
positions, choosing the closest usable candidate to 2 metres and retaining at
least 1.2 metres of entry depth. A request is skipped when no suitable position
can preserve window clearance, usable living space, other entries and the staircase.
A door without an entry area opens directly into its containing living room.

Every created entry independently rolls **50% on each side** for a small room
approximately **2 metres wide**, with the entry area's depth. Side walls can
move to clear windows; each side-room dimension must stay at least 1.5 metres.
A side room is created only when it fits,
leaves a usable anteroom at least 2 metres wide, and clears every exterior door
and aligned internal opening. Both, neither, or either side can be selected.
Their room-category names are **`small_rooms`** and **`anteroom`**; the remaining
rooms are **`living`**. Each small room has an interactive door to its anteroom.

The remaining living space is always processed, even when both entry requests
fail. A deterministic random target chooses **1, 2, or 3 living rooms**. Axis-aligned
rectangle splits create as many of those rooms as fit, with each living room
at least **10 square metres** and **2.5 metres in both directions**. Partition
doorways keep the rooms connected. A split cannot run through another doorway
or consume the space needed by the staircase. Small houses can keep fewer rooms
than the target rather than creating tiny subdivisions.

Every entry, side-room and living partition must stay **at least 20 cm from
windows on its storey**, including at its endpoints on exterior walls. Pane
bounds come from the already-loaded window geometry, transformed into the
house's axes. Panes on other storeys do not constrain a partition.
Candidate positions include clear-gap boundaries between panes, so even narrow
valid gaps can be found; a 1 mm margin protects the clearance after float rounding.
Optional partitions are skipped when no safe, usable subdivision exists.

All choices use a specified integer hash/generator seeded from the stable
building identity and separate domains for entry, side-room, living-room and
staircase decisions. No session RNG, standard-library random distribution,
clock, or activation-order-dependent seed is involved.

Partition walls use one quad for each full-height stretch and one quad above
each doorway. Floors and ceilings are double-sided planes. Ground-storey
planes sit 1 cm above the floor datum to avoid depth fighting with terrain.
Entry doors are up to 1 metre wide; living partitions use 90 cm doors and side
rooms 80 cm doors. All are 2.1 metres high and use the existing interactive
Box3D panels and grab controls. Entry doors swing inward into the living space;
side-room doors swing outward into the anteroom. Panels start closed and retain
3 cm clearance above the floor datum.

## Upper-storey rooms

Each floor above ground starts with its incoming ramp, floor opening and 80 cm
upper landing. Independently for each storey, a deterministic **50/50 choice**
picks a wall direction **D** parallel to either pair of exterior walls. Each
side of the incoming staircase independently rolls **70%** for a full-span wall
parallel to D, preferably about **2 metres from the ramp**. These walls form one
`stair_area` and zero, one or two living areas. A cut is skipped when no usable
side area fits, the storey's windows forbid it, or the incoming opening, landing
or next staircase would be obstructed.

Each created living side independently chooses one of two rules:

- Cut it with walls perpendicular to D into a random **1–4 rooms**, subject to
  the same 10 m² / 2.5 m minimums. Every room gets its own door opening into the
  stair area; the dividing walls need no doorways.
- Reuse the ground-floor living algorithm, targeting **1–3 rooms** connected
  by partition doors and one doorway into the stair area.

Window clearance applies to both modes. A requested subdivision count can be
reduced when necessary. Stair-area boundary doors swing into the stair area.
The uppermost floor gets rooms but no further upward ramp. Room polygons and
door descriptors carry a storey index: 0 is ground, and `upperFloors[i-1]` is
the floor height for storey i. Rendering and collision use that storey's ceiling.

## Staircase ramps

Balcony buildings with lower exterior doors also receive a basement room and
floor when their interiors stream in. Lower doors belong to this room; opening
one can activate the interior just like opening a main door. The main and upper
floor layout choices remain unchanged. If there is a ground-to-upper flight,
a matching flight with the same horizontal footprint and ascent direction sits
directly beneath it, ending at the ground-floor walking plane. Its cutout removes
both rendered and collision floor geometry. Single-storey buildings receive no
invented upward or downward flight. This applies to both family houses and
prefab apartment blocks. The basement uses the lowest lower door's base as its
floor datum. During generation, basement shells extend down to this level.
The terrain remains intact, including beneath buildings; sloping ground may
obstruct basement access or stairs for now. The wall mesh records a local
`building_floor` point to preserve the main-floor datum for shell inspection;
the loader transforms that point once with its mesh.

A multi-storey house selects one of the living rooms that can accommodate a
staircase, preserving such a room while subdividing. Selection is deterministic
and random among the suitable rooms. Ramps run parallel to the house walls and
prefer placement against an exterior wall. They avoid doorway approaches.

The staircase is currently a **single inclined plane per storey transition**,
1.1 metres wide, with 80 cm landing space at both ends. The slope stays below
the controller's 45-degree walking limit. The first flight occupies its chosen
ground room. Subsequent flights are chosen separately
inside each upper stair area, avoiding the incoming floor opening and landing.
There are no treads or railings yet. [Household furniture](FURNITURE.md) uses the
resident rooms and their floor elevations for placement.

Each separating floor has a matching **rectangular cutout** over the ramp's
standing head envelope, with 2.05 metres of vertical clearance and a small edge
margin on the sides and lower edge. The upper edge meets the ramp endpoint
exactly so there is no gap before the upper landing. Four simple rectangles
tile the remaining floor. The ramp and cutout
are shared by rendering, capsule walking, sight and Box3D prop collision; an
opening is not merely a visual mask. The final roof-level ceiling stays intact.

## Indoor sunlight

Sun shadows use the original solid building shells, including across
windows and doors. Inside a resident house, exact containment in its oriented
shell keeps interior receivers in shadow, preventing depth bias and filtering
from producing bright strips along roof, wall and floor contacts. A 1 mm margin
handles float32 projection rounding. Ambient and local lights retain their
usual behavior. Disabling shadows bypasses this check. Direct sunlight through
windows or open doors would require changing both this check and the sun casters.

Rectangular houses use the oriented bounds directly. For a single shell
with more than four outer vertices or a courtyard, the OpenGL renderer
[precomputes horizontal containment](../src/interior_sun_mask.cpp) when the
floorplan enters the rendered set. Each 256 × 256 R8 texture takes 64 KiB
of texels. The [renderer](../src/floorplan_renderer.cpp) stages the upload
through a temporary pixel buffer, reuses the texture across door movement
and neighbouring floorplan updates, and releases it on removal.

The [shader](../shaders/basic.frag) checks the camera's shell, height and
oriented bounds first. A marked texel lies entirely inside the footprint
and clear of courtyard edges, so a visible surface there can skip the edge
loop. This works for moving and fixed surfaces. Other texels use the original
polygon test, including at thin recesses and small openings. Buildings with
separate wing volumes always use the occupied wing's exact boundary and
height range. Sun direction, shadow maps and local lights remain dynamic.

For comparisons, `Renderer::setInteriorSunMask(false)` disables sampling
while retaining the uploaded textures. `sceneStats().interiorSunMask` reports
whether the camera bound a mask. See the [walk and camera checks](benchmarks/interior-sun-mask-2027-01-01.md).

## Streaming and multiplayer

An entrance grid selects open exterior doors within 20 metres of an observer.
An open door is more than 0.1 radians away from closed to avoid hinge-stop jitter.
The same grid includes permanent crawl gaps within 20 metres, even when
all doors are closed. Their positions come from the masked openings accepted
by wall collision. This loads the raised floor before a player can crawl
under it. Low steps and closed basement doors have no such opening.
An open or broken window within 20 horizontal metres also triggers streaming.
This generates the interior structure, including the other entries. A distant
shot leaves a compact break record. It does not generate or pin rooms. On
approach the renderer reconstructs the glass against the resident collision
floors, so fragments on an upper storey stay upstairs after eviction and return.
Before this trigger, map draw references, exterior panel descriptors and grid
membership are indexed. Apartment-block shell metadata is classified and cached
to reserve stable door IDs; rooms, ramps, partitions and meshes are generated
only on demand. Family-house layout generation remains lazy.

An observer inside a building can load its interior even with all entrances
closed. This also applies when a campaign resumes upstairs. An interior stays
resident while any observer is within 30 metres of its footprint and vertical
interval. The server considers all playing members of the team. Mission pins
and living zombies recovering from a knockdown also retain existing floors.
A support point cannot generate a new interior. Distant rendering can stop
while physics still needs the structure.

Before releasing a building, the viewer and server query the local physics
bodies. They use current world positions, so a chair carried outdoors stays
outdoors. They keep the building live while its contents are moving, held,
reserved, pouring or attached to other objects. Sleeping props can unload.
For stacks that keep vibrating, the game also accepts a supported pose that
stays within 1 cm and about 1 degree for 0.75 seconds at low speed. Wall
mounts and articulated canopies have enough saved state to recreate their
own joints. Fallen operators and zombie corpses wait for their entire rig
to sleep. A zombie corpse can unload when all its parts and loose contents
have settled inside the same building. A limb crossing a doorway, a carried
arm or an external joint keeps the supporting floor in place.

The game records the contents together before removing collision geometry.
On return it installs floors and doors first. It recreates ground items in
order of their original IDs. Glass shards follow their own reconstruction
rules. Unchanged collision chunks keep their bodies across changes elsewhere.

After each floorplan update, the viewer and server [furnish](FURNITURE.md)
houses, shops and industrial buildings when a player enters or comes within
3 metres of the footprint and vertical interval. The distance check continues
while the structure stays loaded. A mission pin alone never generates new furniture.
Apartment blocks activate individual flats as players approach on the same
storey. The server sends physical items to clients.

With no observers, physical support or mission pins, interiors are evicted. Plans, room polygons,
CPU/GPU meshes, generated collision and interior door bodies are released.
Reentry regenerates the same topology, coordinates, polygons and door IDs.
The server resets generated door movement after a complete eviction but keeps
permanent restraint stretch and release state. [Campaign checkpoints](CAMPAIGN.md#campaign-runs)
save that damage by stable door ID even while the building is unloaded.
A client that evicts independently recovers the server's current door angles
and restraints on return.

Generated interior door IDs are reserved after exterior IDs, in sorted building
order. Each building reserves `3 * exterior_door_count + 2 + 8 * upper_storeys`
slots: ground entry/side-room doors and two possible living partitions, plus at
most four doors per side on each upper floor. Window-head rows determine the
upper-storey count without generating a layout; eligible houses have at most
three upper storeys. Failed random choices
leave unused slots. A reserved slot holds no generated geometry or body until
the house loads. Activation order cannot change IDs. The existing door-angle
snapshot carries interactive movement only; clients ignore angles for reserved
panels whose geometry is not locally resident. A block instead reserves
`storeys * (2 * ceil(long_side / 3 m) + 8) + 6 * exterior_door_count` slots,
a conservative bound for apartment entrances and ground-lobby splits without
generating any rooms at startup. Protocol 39 prevents older peers with different
layouts or door-ID semantics from joining.

[DoorLayer](../src/door_layer.cpp) keeps exterior panels together. Each
reserved interior ID indexes a small slot holding the saved restraint and
a pointer to the installed door. While the door is installed, its full
record owns the current restraint. Eviction copies that state back to the
slot and releases the record. A distant snapshot can update the saved
restraint without loading the panel. Mission reset repairs both installed
and absent doors. Keep the ID across eviction and reacquire the panel
reference after the door returns.

Walking, ground support, sight, firearm queries and debug geometry include a
small runtime collision BVH alongside the unchanged town BVH. Generation and
eviction invalidate cached door-free/contact/support regions. `PhysicsScene`
replaces the separate runtime Box3D meshes on revision changes while retaining
its already-uploaded town cells. The renderer uploads on topology changes,
updates moving door poses each frame, and draws both camera and shadow passes.

The existing random interior prop population remains a separate system with
its existing session lifecycle. It is not part of the regenerated floorplan.

## Interior navigation and player house membership

Building footprint metadata is prepared from the map without generating house
layouts. Queries retain concavity and courtyard holes, use transformed world
coordinates, and qualify heights from **10 m below the building's lowest point
through 10 m above its highest point**, including roof/details. A spatial BVH
selects candidates before exact footprint tests. Membership does not require an
open door or a resident interior.

Each authoritative player owns a `PlayerHouseState`: its first sample is
immediate and later samples run every **3 simulation seconds**. `house()`
returns the cached stable building ID, or an empty optional when outside;
`outside()` provides the corresponding boolean. The standalone viewer and
server both publish this cached membership to zombie updates. A borrowed ID in
the update input avoids allocating building-name strings for every zombie.

Every newly resident interior builds a `HouseNavigationGraph` alongside its
geometry. Nodes represent supported room centers, doors, ramp bottoms and ramp
tops. Each center connects to its room's doors and ramp endpoints. Every ramp
endpoint connects to that room's doors and other ramp endpoints on its level,
and each bottom connects to its corresponding top. Apartment common-space
openings use shared portal nodes without a physical panel ID. Same-level edge
paths keep body clearance around concave boundaries, ramps and floor cutouts;
ramp edges follow the actual centerline. Complex wing seams share continuous
floor spaces and the fixed obstacles of all adjoining sections while retaining
logical room identities and real door nodes.

When a complex, shop, industrial or utility layout passes its connectivity
check, the resident graph reuses the layout's immutable walking spaces and
waypoint links within that streaming update. It checks floor support and
door connections again after the collision world receives the new geometry.
When placing shop and industrial furniture, the placement code also shares
walking spaces between its clearance checks and the graph used to reserve
routes around props.

Room centers try the ideal point first and search the remaining candidates
only if that point lacks clearance or support. Indoor detours skip segment
tests when the proposed path cannot improve the best known cost. Graphs
are released with their interiors and acquire a fresh generation when rebuilt.

An investigation starting and ending inside one building uses its resident
graph when a player has that house cached. The zombie enters
`houseInvestigating` and follows a route to the sound's room. Like pursuit,
the approach can bypass the starting room's center when a body-clear path
leads directly to the first doorway or stair landing. An unreachable room
leaves the investigator waiting. Missing or evicted graphs restore ordinary
investigation.

When a sound or sighting is across a building boundary, the route uses the
zombie's feet and the recorded position. The player can leave before the
zombie gets there. Membership uses the indexed shell, falling back to the
resident floorplan for buildings without a traceable outline. Each resident
graph checks exterior openings and stores supported street approaches once.
The checks distinguish ground entrances from balconies at the same X/Z and
trace both side ramps and slopes extending straight out from the threshold.

The graph compares reachable doors using indoor path length and an estimate
of outdoor travel. Exposed street distance costs twice as much as a known
walking path, with an additional penalty for doors facing away from the
outdoor point. An incoming route starts at the approach and continues
through the door to the remembered room. A fresh observation partway up a
ramp joins it at the current depth. A departing route ends on the street,
where the zombie resumes movement to the original target. If the target is
in another building, the zombie can then plan the second crossing. Street
travel still uses local steering, including fence detours. The route neither
loads distant interiors nor plans a path through the entire town.

The remembered sound and the walking destination are separate. One in six
actor IDs aims for the source. Others try stable positions 1.1–2.7 m away,
then tighter positions in small rooms. A spot must be in the same room,
have support and standing clearance, and connect to the exit from the last
crossing. The fallback is the sound or room center. Footsteps in the same
room update the memory while preserving progress. Hearing a different room
starts a new route. A search of a neighboring room spreads out around its
center without revealing the player's current position.

A pursuer looking across rooms on the same floor normally uses direct movement
and local doorway guidance. When the straight approach would pass through or
within 35 cm of a mapped fixture, the pursuer can use the graph to go around it.
This lets a zombie see over a pew and still take the aisle. The graph checks
the floor height and padded bounds before testing the obstacle edges. Each
fresh sighting rechecks the approach as the zombie moves, so it can return to
direct pursuit even when the player stands still. These checks use floorplan
geometry and add no sight rays.

The graph also guides pursuit around stair openings and between floors.
An observed crossing can carry it to the far door anchor or the next stair
landing in the observed direction. This also applies to a moving partial
sighting. Each actor keeps the original observation. The route has no access
to the hidden player's position. New observations and rebuilt graphs refresh
the route.

On arrival without sight, an active indoor zombie can [search the room and
its neighbors](VIEWER.md#zombie-crowd). Search uses the existing room-center
connections through doors and open passages on the same level. Each choice
uses the last observed movement direction or the zombie's arrival heading.
The search keeps its own waypoints, leaving the last observation intact.
New audible evidence can redirect it through the ordinary investigation
graph, including to a different storey. Losing or rebuilding the resident
graph cancels the search and discards its room references.

Both directions of a stair flight share one reservation per population.
Followers wait up to a metre back. The leader runs at 2 m/s on the flight
and releases it on exit or interruption. A waiting actor can take over
after two seconds without progress. The normal scene and body collision
checks still apply. Open doors use passage queues. At raised street doors,
a supported side ramp can guide the approach around the front edge. The
[apartment replay](benchmarks/prefab-walk-2026-12-10.md#pursuit-follow-up)
includes examples of the ramps, blocked entrances and stair turns.

Zombies can round an intermediate floor waypoint within 75 cm when the
next leg has body clearance. Door and stair crossings retain their anchors.
After 0.45 s stalled within 60 cm of an open door's approach, the passage
queue can take over so a leader pushed forward can keep moving. At the far
anchor, a turn across the open panel can use a local path around its current
position. Closed panels still require physical contact and door attacks.
On open floor, 0.75 s and 2 s without progress trigger attempts to
pass on opposite sides. After 4 s a new route can take a detour of up to
12 m around a congested crossing. Deliberate stair and doorway waits do
not advance the timer. A blocked investigator within 80 cm of its spot
can start scanning from there if it has a clear path inside the target room.

### Zombie behavior by door width

A panel narrower than two zombie diameters (currently **1.20 m**) counts as
single file. Zombies keep the first turn after that crossing because cutting
the corner can take them back into the open panel. When an intact panel
blocks the route, opens away from the zombie and is already past 15°, they
aim 70% of the way from hinge to latch to avoid striking the hinge.

Wider panels and those exactly at the cutoff keep the usual aiming and
cornering rules. Applying both changes to wide doors stalled groups in the
basilica. Recalibrate the cutoff, angle and aim point if body size, attack
reach, door physics or queue spacing changes. Check narrow house and
apartment doors in both directions and groups at wide entrances, with
doors open and closed. Vary starting positions by a few centimeters and
compare completed crossings as well as swing counts.

## Interior zombie encounters

When a house or apartment block first becomes resident, a deterministic
building-name roll selects it with **20% probability** for an encounter. This is one roll per building,
including all its storeys. Ordinary encounters contain 1–3 zombies, placed
against walls in corners or beside doorways, facing the doorway. Doorway
placements favor the hinge side where the opened panel can hide the zombie.
Positions leave capsule clearance and avoid stairs, unsupported floor openings,
closed panels and existing physical obstacles. Block encounters use apartment
rooms; open boundaries between common-space polygons are not ambush walls.

For 10% of selected encounters, placement first tries a **complete group of 3–6**
in the middle of one living room or apartment. If the whole group cannot fit
the geometry, placement falls back to wall ambushers. At activation, nearby players and living
zombies also block placements; a center group is accepted or rejected as a whole.
Thus 20% is the encounter-selection chance, not a guarantee of occupied houses
when valid positions or capacity are unavailable.

The Gödöllő palace (`building_way_107918884_0`) always attempts **200 zombies**
when its authored interior first becomes resident. A deterministic room-by-room
distribution spreads them across both floors, away from stairs and courtyard
voids, with capsule clearance from walls and closed doors. Blocked positions near
players or living zombies are replaced with other valid positions. This uses the
same shared reserve and session lifecycle as other encounters: available space
and remaining reserve limit the population, and later visits never spawn a fresh
200. Ground-floor palace actors start idle; upper-floor actors follow the midnight
policy below. Standalone and multiplayer authority use the same placement code.

Every activated interior actor immediately receives a behavior entry. On the
ground floor, doorway, beside-door and corner placements start **hiding**:
they turn in place toward audible noises, but never investigate noise or partial
sightings. Once the ambusher [recognizes the player](VIEWER.md#zombie-vision-and-pursuit)
with a full view, it leaves hiding permanently and starts chasing.
Ground-floor center groups start as ordinary idle zombies.

All actors above the ground floor instead start in **midnight**, regardless of
placement kind. They remain visible and damageable, but do not turn to noise,
observe players, move or attack until the next midnight on the session's game
clock. A surviving damaging hit wakes them early into normal looking toward
the hit's source. Either activation makes them ordinary zombies permanently.
Clock activation uses an absolute simulation-time deadline, so a step that skips
over 00:00 or a house unloaded through midnight cannot miss it. A clock frozen
away from midnight leaves them inactive; spawning at midnight, including a clock frozen there,
activates them immediately. Damage also cancels pending midnight dormancy while
AI is disabled, without executing the disabled behavior. Pending hiding/midnight
policies survive geometry eviction and AI disabling; they do not reset on reentry.
These rules run on the standalone viewer and authoritative server; replicas
receive ordinary actor setup and movement without running a second behavior system.

The standalone viewer and authoritative multiplayer server reserve **10,000
additional zombie slots in one shared pool per session** when zombies are enabled
and the map has doors. This is a fixed addition to the outdoor/scenario population,
not a reservation per house. No house layouts are generated for sizing the pool.
Maps without doors and disabled zombie populations allocate no interior pool.
Multiplayer supports 100,000 requested outdoor/scenario zombies plus this pool,
for up to 110,000 negotiated actor IDs. Replicas load the advertised total once;
they never add another reserve or choose encounter populations themselves.

Slots begin hidden, outside living spatial queries, AI and rendering. They share
character meshes/animations and have their renderer instance capacity allocated
at startup. First encounters consume consecutive IDs from the pool. Activation
changes actor state without growing the population, rebuilding crowd buffers or
resetting existing scenario routes. The server sends active actors through the
existing reliable setup and movement snapshot paths; no floorplans are transmitted.
Clients retire absent movement through the existing five-second interest timeout;
sleeping does not add a new wire message.

Each selected house is attempted once per session. On geometry eviction, living
zombies still inside it sleep with their ID, position and injuries retained; they
wake at those positions when it regenerates. Zombies that have escaped continue
outdoors. A [settled corpse](VIEWER.md#zombie-crowd) returns in its last pose
and never respawns as a living zombie. Slots remain reserved after death,
so exhausting the pool suppresses new
encounters for the rest of the session. An empty or blocked first attempt is also
remembered. This state is session-local and is not saved to disk.

The reserve has a measured capacity cost of approximately **87 MiB for an embedded
host** (client, navigated server and GPU combined) with all ten installed character
variants. See [the memory estimate](benchmarks/interior-zombie-reserve-2026-10-31.md)
for component costs, measurement conditions and limits. Inactive slots still cost
memory and population-sized bookkeeping; activation adds zombie AI,
physics, injury and replication work.

## Verification

```bash
cmake -S . -B build
cmake --build build -j4
ctest --test-dir build -R 'house_.*layout|house_footprint|floorplan|interior_zombies|interior_sun_mask' --output-on-failure
# Optional read-only check against the published map:
./build/test_floorplans output/godollo.glb
# Requires a working OpenGL display:
./build/test_floorplan_renderer build/floorplan.ppm
```

The focused tests cover footprint rejection, rotated/reflected geometry,
window-derived storeys, independent entry/side-room probability, minimum room
sizes, nonoverlapping polygons, connected doorways, inward entry and outward
small-room physical hinges,
20/30-metre hysteresis, multiple server observers, identical regeneration,
cached walking/sight/prop collision eviction, camera/shadow rendering and
independent multiplayer generation with stable replicated door movement. Ramp
tests exercise actual standing-player ascent, transformed sloped support,
upper landing support, multi-storey flights and collision-free floor openings.
Upper-storey cases cover independent side rolls and subdivision modes, connected
room graphs, storey-specific windows, reserved doors, and incoming/outgoing stair
clearance. The GPU case opens an upper door; multiplayer replicates its angle
across independent generation, eviction and reentry.
Interior encounter tests exercise selection frequency, reflected/rotated
placements, upper floors, actual opened-panel concealment, complete middle-room
groups, player clearance, pool exhaustion, injury retention, escape and no
respawn after eviction. Scenario checks retain existing paths while activating
reserve slots. Multiplayer checks deliver reserved actors through setup and
movement snapshots; the GPU regression activates them after CPU animation frames
have been released, then verifies disappearance and reappearance across sleep.
Irregular cases cover corner cutouts, recessed entrances, small extensions and
slightly skew walls, with one to three storeys, rotated/reflected coordinates,
area conservation, walking support, door clearance and exact regeneration. GPU
checks retain exterior depth in a missing corner and verify that its exposed
surface stays sunlit. The mask tests cover rotated edges, reversed winding,
sub-texel courtyards, clamped lookups and exact frame comparisons.
