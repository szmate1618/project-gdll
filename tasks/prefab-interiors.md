# TODO: Validate prefab playability and add household variety

The [December walkthrough and warning audit](../docs/benchmarks/prefab-walk-2026-12-10.md)
covers the first two tasks. See the [prefab design](../docs/FLOORPLANS.md#prefab-apartment-blocks)
and [original publication audit](../docs/benchmarks/prefab-interiors-2026-11-16.md).

- [x] **1. Walk through representative blocks in the actual map.**
  Choose a compact block, a long slab and a tall tower from the existing
  publication. Exercise street → entrance → stairs → furnished flats with
  actual player movement, a small pursuing zombie group and two multiplayer
  players using the doors. Check opposing doorway traffic, stair turns and
  access to rooms on multiple floors. Record building/flat identities, session
  seed, positions, screenshots and reproducible failures. Preserve the current
  configured map and coordinate frame; no town regeneration is needed.
  **Acceptance:** a repeatable walkthrough report identifies concrete movement,
  door or furnishing problems and prioritizes fixes using actual gameplay.

- [x] **2. Investigate the remaining entrance and common-navigation warnings.**
  Classify the 20 emitted layouts with existing warnings: mapped entrances,
  basement elevations, landing connections or other supported-path failures.
  Fix reproducible blockers on playable routes and add focused regressions.
  Keep conservative fallbacks where the shell cannot support a usable layout,
  including the six documented unsafe entrance-fringe cases. Preserve source
  building-use evidence and the existing player/navigation clearance rules.
  **Acceptance:** each warning has a recorded cause and disposition; fixes
  retain the 98 previously fully connected blocks and do not force unsafe
  rooms or door approaches merely to increase coverage.

- [x] **Follow up on the observed movement failures.** The
  [pursuit replay](../docs/benchmarks/prefab-walk-2026-12-10.md#pursuit-follow-up)
  covers side-ramp entry at door 163, the crowded first flight at 701,
  last-seen door and stair targets, and street access checks at 169 and 684.
- [ ] **Resolve the shared wall at block 183630404.** Both ground entrances
  fail the street access check. Verify the neighboring shell and intended
  access before changing geometry.
  Keep the five excessive basement steps excluded until there is supported
  geometry for those approaches.

- [ ] **3. Check persistence and cost during prolonged exploration.**
  Visit and furnish several floors and blocks, move and collect objects, leave
  and return, and have another player join afterward. Verify changed item
  ownership and poses, stable flat/door identities and retention of supporting
  floors. Record total/active/sleeping prop counts, frame timings and memory as
  more flats are visited, using the existing [benchmark tools](../docs/BENCHMARKS.md).
  Use measured growth to decide whether additional content streaming or prop
  residency limits are needed; keep those changes evidence-driven.
  **Acceptance:** live multiplayer reentry and late joining preserve changes,
  and a reproducible exploration report establishes the cost of visited flats.

- [ ] **4. Give flats distinct household styles.**
  After the playability pass, use existing models and compatible flat-color
  palettes for family, student, sparse, crowded and hastily abandoned flats.
  Coordinate furniture colors and arrangements, including tables/chairs,
  sofas/TVs and kitchen runs; place small belongings as deliberate scenes.
  Keep structural partitions and wet rooms aligned between repeated floors.
  Choices must reproduce from flat identity and session seed, retain native
  prototype/replication contracts and stay within per-flat object budgets.
  Preserve required walking routes and separately movable physical contents.
  **Acceptance:** neighboring flats look meaningfully different at walking
  distance; identical identities/seeds reproduce the same initial household,
  and streaming never refills moved or collected contents. Keep the existing
  texture-free, primitive-built asset approach.

Start in [apartment rooms](../src/apartment_rooms.cpp),
[common fixtures](../src/apartment_common.cpp),
[furnishing activation](../src/interior_objects.cpp),
[furniture placement](../src/interior_furniture.cpp),
[house navigation](../src/house_navigation.cpp), and
[the publication audit](../tools/audit_prefab_interiors.cpp).
