# Visual effects backlog

These are optional local rendering ideas. Prefer a bounded number of nearby
effects, skip inactive work and check the result on the game map.

- [x] **[Wind-blown leaves and debris](../docs/VIEWER.md#wind-blown-leaves-and-debris)** — Enable tumbling leaves and paper with `--wind-debris`.
- [ ] **Illuminated windows** — Give a small, stable selection of windows a warm glow at night while keeping the view through the glass clear.
- [ ] **Flashlight in dark buildings during daylight** — Let the player light a dark room at noon while keeping daytime ambient light. Benchmark both optimizations from the [forest visibility study](../docs/benchmarks/tree-visibility-reuse-2026-12-20.md) indoors.
  - **Early depth for flashlight shading** — As in the nighttime forest pass, use the previous frame to estimate how much nearby geometry to draw first. Write depth from the current camera view so the GPU can skip lighting hidden surfaces.
  - **Continuous frustum reuse** — Give the flashlight its own per-branch movement limits for static shadow casters. Retest branches as the beam moves or turns. Check moving doors and actors against the current beam.
  - Give the flashlight its own intensity. [Shader selection and shadow casting](../src/renderer.cpp) and [beam intensity](../shaders/basic.frag) currently depend on the outdoor night blend.
  - Check the beam and shadows while walking through a doorway, toggling the flashlight and returning to sunlight.
- [ ] **Moths around streetlights** — Circle a few tiny particles around nearby lit bulbs and follow their flicker.
- [ ] **Moving cloud shadows** — Let the drifting cloud pattern gently shade sunlit parts of the landscape.
- [ ] **Road grime** — Add a subtle, muted dirt layer around wheel arches and lower panels. Preserve badges, trim and paint detail.
- [ ] **Car exhaust** — Fade small wisps from the tailpipes of nearby cars with running engines. Limit the number of active emitters.
- [ ] **Dirt road dust** — Raise dry dust at moving tire contacts on unpaved roads. Fade it with distance and suppress it in rain.
- [ ] **Sunlight shafts** — Show soft beams through sun-facing windows, clipped to nearby interiors.
- [x] **[Vehicle contact shadows and glass](../docs/VIEWER.md#prototype-vehicles)** — Ground nearby tires and chassis and give windows a shared sky reflection.
- [x] **[Brake and reversing lights](../docs/VIEWER.md#prototype-vehicles)** — Brighten rear lights under braking and show white lights in reverse.
- [ ] **Shooting stars** — Add rare, short streaks across clear night skies.
- [x] **[Roof runoff](../docs/VIEWER.md#rain)** — Let water drip from nearby roof edges during rain.
- [x] **[Lingering wet roads](../docs/VIEWER.md#rain)** — Shrink puddles and fade the wet sheen after showers.
- [x] **[Moon phases](../docs/VIEWER.md#sky)** — Cycle from full to new and back over eight game nights.
