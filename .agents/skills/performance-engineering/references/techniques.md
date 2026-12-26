# Choosing an optimization experiment

Start with the symptom in the profile. For each contender, identify the
counter or observation that would explain a win and a case that could
disprove it. The linked trials illustrate how to separate causes.

## Too much repeated work

- **Replace the algorithm or subsystem.** Trace where data originates and
  how often it changes. Compare a full scan with a spatial index, incremental
  maintenance or a different traversal. Consider moving invariant work into
  asset preparation. Include construction, updates and invalidation in the
  comparison. In Python, look for conversions and per-object loops that a
  vectorized library or compiled kernel could eliminate.
- **Cache, batch and reject early.** Share conservative candidate sets and
  batch compatible draws, queries or messages. Measure hit rate, wasted
  candidates, invalidation and bytes retained. Preserve order where it affects
  results. Check the [query cadence](../../../../docs/SIMULATION_QUERIES.md)
  before choosing a cache lifetime. Recheck live contacts at the current pose.
- **Exploit temporal coherence.** Compare dirty sets, motion bounds, predictive
  updates and speculative execution. For [turn prediction](../../../../docs/DISTANT_SCENE_CACHE.md#predicting-turns),
  test abrupt reversals and coverage misses. Charge discarded work and
  recovery to the trial. Validate predictions before publishing results.
- **Select by workload.** Sweep sparse, dense and mixed updates, including
  transitions. Locate the crossover between algorithms and charge selection
  and switching costs. The [visibility refit trial](../../../../docs/benchmarks/zombie-locality-2026-12-21.md#when-to-switch)
  shows how scanning all records can win for dense motion and lose for sparse
  changes. Derive thresholds from representative inputs and check held-out cases.

## Memory stalls or allocation pressure

- **Redesign data layout.** Trace the fields read together. Compare an array
  of structures (AoS), a structure of arrays (SoA), tiled groups of SoA
  records (AoSoA), hot/cold splits and traversal in storage order. Include the
  cost of reordering, indirection and conversion in downstream consumers.
  Keep stable public IDs independent of physical order.
- **Test cache-line placement.** Check actual offsets, strides, alignment,
  false sharing and padding. Compare software prefetch distances with the
  hardware baseline. Examine cycles, cache fills and bandwidth across launches.
  Control [code placement](../../../../docs/benchmarks/crowd-code-pages-2026-12-19.md)
  when small rebuilds change results unexpectedly.
- **Specialize allocation.** Compare capacity reuse, frame arenas, object
  pools and specialized allocators. Measure allocation count, high-water
  memory, fragmentation and reset cost. Exercise lifetime boundaries, slot
  reuse and memory after the largest scene unloads.

## CPU instructions or compiler output

- **Inspect generated assembly.** Use compiler vectorization reports,
  disassembly of the optimized binary and sampled hot instructions where
  available. Look for spills, hidden calls, branch misses and dependency
  chains. Test instruction scheduling, independent accumulators and unrolling
  for instruction-level parallelism. Check register pressure and code size.
- **Try SIMD and hand-tuned kernels.** Compare scalar, auto-vectorized,
  handwritten SIMD intrinsics such as AVX2, and handwritten assembly when a
  specific code generation problem remains. Follow the [visibility dispatch](../../../../src/visibility_simd.cpp)
  pattern for CPU checks and portable fallback. Verify tails, unaligned data,
  empty inputs and identical ordering on every supported path.
- **Change control flow and representation.** Compare predictable branches
  with branchless masks, bitsets, packed fields and bit scans. Include
  decoding and extra work on rejected inputs. Check bounds and shifts.
- **Specialize at compile time.** Try templates, generated code or shader
  variants for invariant options. Compare compiler versions, optimization
  flags, link-time optimization (LTO or ThinLTO), profile-guided optimization
  (PGO) and binary layout in separate builds. Use [release build options](../../../../cmake/ReleaseOptimizations.cmake).
  Check training coverage, unseen routes, binary size and build time.
- **Evaluate reduced precision and approximate mathematics.** Quantify error
  and test accumulated drift, edge cases and threshold decisions. Compare
  [packed animation data](../../../../docs/benchmarks/zombie-animation-layouts-2026-12-21.md)
  with the reference poses. Keep approximations experimental when they could
  alter collision, hits, multiplayer agreement or visual fidelity beyond
  the requested tolerance.

## Waiting on other threads, libraries or the GPU

- **Investigate dependencies.** Profile through library boundaries, including
  clocks, logging, copies and conversions. Compare a configuration change or
  targeted third-party patch against the same dependency revision. Follow
  the [patch workflow](../../../../patches/README.md) for retained changes.
  [Box3D timer trials](../../../../docs/benchmarks/box3d-server-2026-12-19.md#separating-the-changes)
  isolate instrumentation savings from adding workers.
- **Parallelize with explicit ownership.** Compare serial execution, batched
  workers, thread-local buffers and deterministic merges. Test lock-free
  structures when contention warrants them. Verify memory ordering,
  reclamation, shutdown, publication and repeatability. Measure scheduling,
  synchronization, false sharing and scaling under real CPU and GPU load.
- **Eliminate synchronization and round trips.** Trace waits, readbacks,
  uploads and redundant CPU/GPU copies. Test resident data, partial updates,
  persistent mapping, zero-copy transfers and fenced buffer reuse. Include
  the final drain, latency and all feedback required by gameplay.
- **Move work to the GPU.** Compare GPU-driven rendering, compute culling,
  compaction and indirect draws against the portable OpenGL 3.3 path.
  Test capability fallback, sparse and busy scenes, and current-frame poses.
  The [GPU crowd trial](../../../../docs/benchmarks/zombie-gpu-crowd-2026-12-20.md#what-ran)
  separates a diagnostic with stale poses from viable implementations.
- **Inspect GPU machine instructions.** Check the driver's compiled shader
  variants, register counts, spills, divergence, texture traffic and overdraw.
  Compare [shader instruction counts](../../../../docs/benchmarks/shader-instructions-2026-12-20.md)
  with actual pass timings and completed frames. Branches may skip much of
  the compiled code.
