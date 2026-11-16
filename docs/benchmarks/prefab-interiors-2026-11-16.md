# Prefab apartment interior validation

Publication: `output/godollo.glb`, without regenerating or modifying the map.
SHA256: `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
Baseline generator: `bb7a6e6`.

The new stage subdivides each flat into owned, explicitly named room roles and
retains a stable flat identity, public entrance and internal doors. Upper
storeys repeat the structural template. Physical contents activate per flat
near deployed players, with independent deterministic placement and session
state. Shared fixtures use fixed colored boxes; no textures were added.

## Existing publication

| Measurement | Baseline | New room layouts |
| --- | ---: | ---: |
| Shell candidates | 139 | 139 |
| Generated prefab layouts | 124 | 118 |
| All requested entrances and rooms connected | 98 | 98 |
| Flats with owned subrooms | 0 | 3,658 |

The fitted flats comprise 1,867 studios, 1,516 one-bedroom flats and 275
two-bedroom flats. Every fitted flat retains a bathroom and living space.

The runtime navigation margin is 35 cm, and its door anchors stand 45 cm inside
each room. Testing polygon membership alone admitted bedroom approaches beside
facade notches that a body could not reach. Template selection now checks the
actual navigation paths before accepting a cut or doorway.

Six previously emitted layouts had already inaccessible entrance fringes and
now take the ordinary interior fallback: `building_way_272743455_0`,
`building_way_272743457_0`, `building_way_272743459_0`,
`building_way_272743461_0`, `building_way_284053048_0` and
`building_way_803092497_0`. One representative entrance sits in a facade strip
only about 77 cm deep, leaving its navigation anchor roughly 32 cm from the
opposite wall. Changing the room template cannot make that approach safe.

The other 20 emitted layouts retain pre-existing entrance or common-navigation
warnings. They are not counted as fully connected blocks. The comparison found
no regression among the 98 previously fully connected blocks.

The representative published block `building_way_183872195_0` has four
storeys, 16 flats, 94 rooms and 76 interactive doors. Its complete graph connects
to the exterior entrances. The production furnishing path and renderer were
also exercised on a complete upper floor of this block.

## Completed checks

- Viewer, multiplayer client and dedicated server built successfully.
- The existing full-town publication completed a hidden two-frame viewer run.
- Thirteen focused CPU suites passed, covering room layout, shared fixtures,
  furnishing, persistence, navigation, existing interior generators, zombie
  encounters and multiplayer metadata, furniture and door playback.
- All 1,692,995 standing-capsule samples along generated graph edges cleared
  the new common fixtures across all 118 fitted blocks. This check isolates
  the introduced geometry; it does not resolve the source warnings above.
- Physical regressions cover reused basement/stair footprints, tight landing
  margins and approaches through an unowned shallow basement room.
- Both GPU suites passed: existing floorplan rendering and production apartment
  furnishing. Captures include the synthetic block and the published block's
  flat, landing, mailbox bank and furnished floor.

The published floor capture contains 105 physical objects across four activated
flats. The synthetic floor contains 145. These come from the production
per-apartment activation and placement path, followed by 90 physics steps.

## Reproduction

```bash
cmake --build build -j4 --target audit_prefab_interiors test_apartment_layout test_apartment_furniture test_apartment_common test_apartment_renderer
./build/audit_prefab_interiors output/godollo.glb
./build/audit_prefab_interiors output/godollo.glb --check-common
ctest --test-dir build -R '^viewer_apartment_(layout|furniture|common)$' --output-on-failure
./build/test_apartment_renderer build/prefab-preview/apartment
./build/test_apartment_renderer build/prefab-preview/published output/godollo.glb building_way_183872195_0
```

GPU captures need an accessible display. The floor cutaway clips visual walls
and ceilings while the production placement and physics keep the complete
building. First-person flat, landing and lobby views use the complete geometry.
Local captures and logs are under `build/prefab-preview/` and
`build/prefab-*-tests.log` / `build/prefab-*-build.log`.
