# Visual effects backlog

These are optional local rendering ideas. Prefer a bounded number of nearby
effects, skip inactive work and check the result on the game map.

- [x] **[Wind-blown leaves and debris](../docs/VIEWER.md#wind-blown-leaves-and-debris)** — Enable tumbling leaves and paper with `--wind-debris`.
- [ ] **Illuminated windows** — Give a small, stable selection of windows a warm glow at night while keeping the view through the glass clear.
- [x] **[Flashlights and headlights in daylight](../docs/VIEWER.md#flashlights-and-headlights-throughout-the-day)** — Keep both beams visible in shade. [Indoor measurements](../docs/benchmarks/daylight-beams-2026-12-23.md) cover early furniture depth, continuous flashlight frustum reuse and doorway transitions.
- [ ] **Moths around streetlights** — Circle a few tiny particles around nearby lit bulbs and follow their flicker.
- [ ] **Moving cloud shadows** — Let the drifting cloud pattern gently shade sunlit parts of the landscape.
- [x] **[Road grime](../assets/vehicles/README.md#body-finish-and-road-grime)** — Dust settles around wheel arches and lower panels, with varied wear on individual cars.
- [ ] **Car exhaust** — Fade small wisps from the tailpipes of nearby cars with running engines. Limit the number of active emitters.
- [ ] **Dirt road dust** — Raise dry dust at moving tire contacts on unpaved roads. Fade it with distance and suppress it in rain.
- [ ] **Sunlight shafts** — Show soft beams through sun-facing windows, clipped to nearby interiors.
- [x] **[Vehicle contact shadows and glass](../docs/VIEWER.md#prototype-vehicles)** — Ground nearby tires and chassis and give windows a shared sky reflection.
- [x] **[Brake and reversing lights](../docs/VIEWER.md#prototype-vehicles)** — Brighten rear lights under braking and show white lights in reverse.
- [ ] **Shooting stars** — Add rare, short streaks across clear night skies.
- [x] **[Roof runoff](../docs/VIEWER.md#rain)** — Let water drip from nearby roof edges during rain.
- [x] **[Lingering wet roads](../docs/VIEWER.md#rain)** — Shrink puddles and fade the wet sheen after showers.
- [x] **[Moon phases](../docs/VIEWER.md#sky)** — Cycle from full to new and back over eight game nights.
