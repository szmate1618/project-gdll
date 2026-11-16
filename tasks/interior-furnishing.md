# TODO: Improve household furnishing layouts and variation

**Status:** TODO. Build on the existing [household models and runtime placement](../docs/FURNITURE.md).

Start with a walkthrough of actual houses in the published map. Use those
findings to improve furniture grouping and walking routes, then add household
variation and small-object arrangements. These tasks concern runtime furnishing
in both the standalone viewer and authoritative multiplayer world.

- [ ] **1. Inspect representative houses in the actual map.**
  Walk through a repeatable sample of roughly 12–20 interiors, covering small
  houses, apartments, awkward or concave footprints, and upper floors. Record
  building identities, the furnishing seed, observer/camera positions, and
  screenshots or notes for misplaced objects, bare areas and blocked routes.
  Use the existing published map and configured coordinate frame; do not
  regenerate the town or resize the user's area for this review.
  **Acceptance:** a reproducible walkthrough report identifies concrete
  placement problems and prioritizes fixes. Synthetic cutaways supplement the
  report; actual map interiors provide the baseline.

- [ ] **2. Arrange furniture as coherent room groups.**
  Place TVs facing sofas, cabinets and lamps beside beds, and kitchen units in
  connected runs with usable space in front. Respect authored room labels and
  keep inferred room roles consistent within each floor. Fit a group together
  before publishing it; use a smaller group or omit optional pieces when space
  is insufficient. Preserve independent physical objects and existing door,
  stair, wall-mount and support checks.
  **Acceptance:** representative bedrooms, living rooms and kitchens have
  sensible relative positions and orientations, including rotated and concave
  rooms. Fixtures do not migrate into unrelated rooms just to fill space.

- [ ] **3. Preserve player and zombie walking routes.**
  Validate generated layouts using the actual player and zombie body clearances,
  including connections between room entrances, exterior doors and stairs.
  Check complete routes rather than only clearance around individual objects.
  Reposition or omit optional furnishings when a layout disconnects a required
  route. Keep validation local to furnishing and reuse collision/navigation
  queries; avoid adding a repeated whole-world check to the simulation loop.
  **Acceptance:** focused fixtures and actual-house walkthroughs demonstrate
  traversable door-to-door and stair routes, complete door swings, and movement
  across rugs. Players can still deliberately move props into barricades.

- [ ] **4. Give houses repeatable visual variety.**
  Use the building identity and session seed to vary furniture selection,
  compatible flat-color palettes, clutter density and tidiness. Include sparse,
  ordinary, crowded and hastily abandoned arrangements while retaining required
  routes and bounded object counts. Preserve native prototype identity and
  multiplayer agreement for every chosen variant.
  **Acceptance:** different houses have visibly different arrangements; the
  same identity and seed reproduce the same initial choices. Streaming reloads
  do not respawn moved or collected objects, and mission retries retain their
  existing reset behavior.

- [ ] **5. Place small belongings as purposeful scenes.**
  Group a mug on a table by a chair, photographs on a shelf, dishes at a dining
  place, or a bear on a bed. Vary which scenes appear instead of repeating every
  combination in every house. Use actual physical support surfaces, leave
  usable free space, and keep belongings as separately movable bodies.
  **Acceptance:** scenes read clearly at walking distance, remain supported
  after physics settles, and survive multiplayer replication. Room and building
  budgets include all small objects.

Start in [interior_furniture.cpp](../src/interior_furniture.cpp),
[interior_objects.cpp](../src/interior_objects.cpp),
[house floorplans](../src/house_floorplan.hpp),
[house navigation](../src/house_navigation.hpp), and
[furnishing checks](../tests/test_interior_furniture.cpp).
