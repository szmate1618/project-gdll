# Pre-release compatibility cleanup

Follow the [pre-release policy](../AGENTS.md#pre-release-compatibility).
Leave item component masses and their fallback calculations unchanged.

## High priority

- [ ] **Require the vehicle settings shared by all 18 definitions.**
  The [loader](../src/vehicle_config.cpp) ignores tire dimensions when
  `[dimensions]` is missing and silently selects all-wheel drive without
  `[drivetrain]`. Require both sections plus `[engine]`, `[transmission]`,
  `[resistance]` and `[suspension]`. Read tire sizes from `[wheels]`
  independently. Keep optional overrides such as brakes, cabin and water.
  Update the [vehicle guide](../vehicles/README.md) and [tests](../tests/test_vehicle_config.cpp).
  Remove each required section in turn and check for a clear error.
  Verify all stock vehicles retain their handling settings.

- [ ] **Require physical geometry for the native sword and axe.**
  [Weapon loading](../src/weapons.cpp) currently permits full movement
  during swings when the model is missing. The [axe](../src/axe_geometry.cpp)
  also borrows the stock hit geometry. Require a nonempty model for both
  definitions and `[model.chop]` for the axe. Keep the default axe for
  callers without a weapon instance. Update the [swing guide](../docs/CRAFTED_SWINGS.md)
  and [tests](../tests/test_weapons.cpp) to cover missing geometry and
  verify the stock swing speeds and hit shapes stay unchanged.

## Medium priority

- [ ] **Retire pavement reconstruction for narrow bridges on old maps.**
  Both game maps record the current 5.5 m path bridge default. Remove
  the old width override from [roads](../src/roads.py), [water preparation](../src/water_scene.py),
  [crossings](../src/water_crossings.py) and [pavement](../src/crossing_pavement.py).
  If a crossing depends on missing or incompatible width metadata, explain
  how to rebuild the road surfaces before replacing the water companion.
  Keep [coverage](../tests/test_water.py) for explicit widths, lane counts,
  deck widening and paving gaps at joints.

## Low priority

- [ ] **Require current fence metadata and panel geometry.**
  Use `kind = "fence"` in the [model loader](../src/model.cpp) and retire
  name-based detection and [solid post cap handling](../src/water_barriers.cpp).
  Both maps use textured panels. Check [fence classification](../tests/test_model.cpp)
  and [bank fitting](../tests/test_water_layer.cpp), including guardrails,
  bridge handrails, collision and `--no-fences`.

- [ ] **Remove the viewer's two shading aliases.**
  In the [viewer](../src/main.cpp), retire `--world-shading-cache` and
  `--no-world-shading-cache` in favor of `--cosmetic-detail cached` and
  `--cosmetic-detail full`, respectively. Verify both modes and update
  help, the [viewer guide](../docs/VIEWER.md) and [benchmark guide](../docs/BENCHMARKS.md).
  Keep the independent benchmark executables' flags working.

- [ ] **Write one zombie animation list per model.**
  Remove the redundant `animation` entry from the [generator](../tools/download_zombies.py)
  and [tracked manifest](../assets/zombies/sources.json). It duplicates
  `animations[0]` for every stock model. Update the [asset tests](../tests/test_zombie_assets.py)
  to verify all five clips per model, unchanged hashes and successful packaging.
