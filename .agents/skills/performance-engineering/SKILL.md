---
name: performance-engineering
description: >-
  Profile, benchmark and optimize this project's generator, asset pipeline,
  viewer, simulation and multiplayer code. Use when named or when the user
  explicitly requests optimization or performance work, such as investigating
  a slowdown, raising FPS, reducing memory or comparing implementations for speed.
  Skip routine features, fixes and reviews with only incidental performance concerns.
---

# Performance engineering

Match the requested outcome. For an investigation, identify the cause and
uncertainty. For a proposal, rank options by likely impact and the cost of
testing them. For an implementation, prototype, measure and verify the change.
Respect requests to work read-only, to limit the scope or to use a given method.

## Establish the baseline

- Identify the slow operation, the workload and the metric the user cares
  about. Distinguish throughput, slow frames, tick deadlines, startup,
  peak memory, resident memory and bytes transferred. State any assumed
  workload. Use the user's target when supplied.
- Find the relevant callers, tests and past trials through the
  [code map](../../../docs/CODE_MAP.md) and [optimization backlog](../../../tasks/suggested-optimizations.md).
  Check the current implementation. A past result may depend on the scene,
  hardware or build.
- Follow [repository build and workspace rules](../../../AGENTS.md#protect-the-workspace).
  Preserve local edits in both variants. Use matched Release builds for
  runtime comparisons, rebuild affected consumers after layout changes,
  and isolate output under a fresh `build/benchmarks/` subdirectory.
  Record revision, local differences, compiler flags, hardware and inputs.

## Find the work worth removing

Trace from the measured operation through its producers, consumers and waits.
Count calls, visited objects, allocations, copies, uploads and synchronizations
where relevant. Separate frequency from cost per call. Check time inside
dependencies, drivers and instrumentation. Estimate how much end-to-end time
the proposed change can save on the critical path.

Use the [technique guide](references/techniques.md) to select experiments.
Consider an alternative that removes or reorganizes the work alongside local
tuning. A larger rewrite, hardware-specific path or dependency patch is worth
testing when the measured opportunity warrants it. Compare each against the
same baseline. Isolate causes before combining winners.

## Choose comparable workloads

Use the relevant sections of [BENCHMARKS.md](../../../docs/BENCHMARKS.md).

- **Rendering.** Run affected map views and the [open 100k case](../../../docs/BENCHMARKS.md#required-case-zombies-open-100k-v1).
  Confirm all 100,000 actors are submitted. Add `--moving-count N` or
  `--moving` for update costs. For gameplay claims, pair [fixed-step walks](../../../docs/BENCHMARKS.md#first-person-gameplay-walk)
  using `--fixed-step --frames N`. Compare distance, camera, actors,
  captures and GL errors. Keep the stress case separate from gameplay.
  Report completed frames, CPU stages, asynchronous GPU samples and
  presentation separately. CPU and GPU intervals overlap. On integrated
  GPUs, [CPU load can affect GPU timing](../../../docs/BENCHMARKS.md#interpreting-gpu-time-under-cpu-load).
- **Simulation and multiplayer.** Match seeds, fixed steps, inputs, active
  populations, peers and replication cadence. Check stable IDs, trajectories,
  contacts, pose hashes and encoded bytes as relevant. Pair a focused
  [movement test](../../../docs/BENCHMARKS.md#real-map-zombie-update-substeps)
  or [server fixture](../../../docs/BENCHMARKS.md#server-ticks-with-active-ragdolls)
  with the affected end-to-end workload. Scripted crowd motion skips AI.
- **Generation, preparation and loading.** Reuse identical offline inputs in
  isolated outputs. Separate cold and warm runs, parsing, computation, I/O
  and upload. Verify geometry, fingerprints, fallback paths and published
  data integrity. Compare [resident and packaged sizes](../../../docs/ASSET_COMPRESSION.md)
  separately from peak working memory.

## Decide what to keep

Warm up steady-state runs and measure startup separately. Alternate paired
control and trial runs, repeat enough to distinguish a gain from variation,
and test a contrasting workload where the change could lose. Check counts
and equivalent outputs before comparing times. Inspect real captures for
visual changes. Preserve gameplay, determinism and supported hardware.
Keep changes to quality or semantics separate unless the user requested them.

Re-profile after a win. Follow remaining material bottlenecks until the
requested target is met, evidence shows diminishing returns, or a specific
constraint blocks further work. Keep repeatable wins that justify their
complexity. Remove unsuccessful experiments you introduced, preserving
unrelated changes and benchmark artifacts.

Report before/after values and units, run count and variation, relevant
p95/p99 or deadline misses, correctness checks, regressions and reproduction
commands. State what remains unmeasured. Label inconclusive results clearly.
