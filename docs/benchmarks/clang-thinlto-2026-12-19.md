# Clang and cached ThinLTO on Linux

[Cached ThinLTO](../VIEWER.md#optional-cached-thinlto-on-linux) is an
opt-in Release setting. On the test machine it reduced mean frame time by
2–3% on two street walks. It did little for the first-frame hitch. Switching
from GCC to plain Clang accounted for most of the improvement with 100,000
moving zombies.

Adding [profile-guided optimization](#profile-guided-optimization-with-thinlto)
to a fresh ThinLTO build saved about 1 ms per four-player server tick.
The profile helped the street walks but slowed the dense visibility
microbenchmark. The [Linux distribution build](../VIEWER.md#linux-distribution-with-thinlto-and-pgo)
also trains on visibility. Enabling `GD_THINLTO` alone requires no profile.

## Compiler comparison

We tested `d380b21` on a Ryzen 5 7535HS with integrated Radeon 660M graphics
and Mesa 24.2.8. All builds used C++17 and `-O3 -DNDEBUG`. The GCC 14.2
build is the existing Release configuration. Both Clang 19.1.1 builds
used GNU gold and the same external libraries. The last column isolates
ThinLTO by comparing the two Clang builds. Negative changes mean less time.
None of these builds used profile-guided optimization (PGO).

| Workload, mean ms | GCC | Clang | Clang ThinLTO | ThinLTO change |
|---|---:|---:|---:|---:|
| Regular street per frame | 3.338 | 3.301 | 3.225 | −2.32% |
| Damaged street per frame | 7.531 | 7.509 | 7.303 | −2.73% |
| Damaged street first simulation | 79.57 | 78.69 | 78.84 | +0.18% |
| Damaged street first frame CPU work | 1550.01 | 1545.95 | 1547.45 | +0.10% |
| Open field, 100,000 idle per frame | 4.966 | 5.077 | 5.095 | +0.35% |
| Open field, 100,000 moving per frame | 21.935 | 19.800 | 19.137 | −3.35% |
| Four-player server per tick | 9.508 | 9.437 | 9.299 | −1.47% |
| Dense visibility, 100,000 per update and query | 0.1742 | 0.1856 | 0.1797 | −3.22% |

Moving-crowd simulation fell from 4.780 to 4.192 ms with ThinLTO. Preparing
the render data rose from 5.796 to 5.989 ms. Both costs contribute to
completed frame time. On the damaged street, launch to the first hidden
frame report took 16.476, 15.257 and 15.161 seconds respectively. The
first simulation and first frame CPU rows exclude initialization.

The experiment replayed CMake's compile and link commands for the project
targets, reusing native third-party archives. Both Clang builds needed an
explicit default constructor for [the thunder voice](../../src/thunder_audio.hpp)
so `std::optional::emplace` could construct it. The integrated build uses
an explicitly defaulted constructor with the same member initializers.

### Link time

The viewer link from existing objects took 0.201 and 0.216 seconds for
plain Clang. A ThinLTO link with ten backend jobs took 14.432 seconds with
an empty cache. With the 430 cached modules (14 MiB), unchanged-input
relinks took 0.366 and 0.365 seconds. Editing source can invalidate more
than one module. The warm figures are a best case. The cached and cold
links produced identical binaries. ThinLTO reduced viewer size from
13,596,400 to 13,280,656 bytes (2.32%).

## Workloads and checks

- Both [street walks](../BENCHMARKS.md#first-person-gameplay-walk) used
  independent executable copies and saves, built-in settings, 1280 × 720
  hidden rendering, no audio and fixed 1/60 s steps. The regular walk used
  100 zombies and 1,080 frames. The [damaged street](../BENCHMARKS.md#breakable-windows-and-settled-glass)
  used 100,000 zombies, a 1,000 m radius, 5,000 broken windows, birds off
  and 360 frames. Crowds blocked some movement. The viewer settled for
  120 frames, then timed 96 of every 120 frames including the GPU drain.
  We measured startup to the first line-buffered FPS report after frame
  submission. These repeated launches could reuse filesystem caches.
- The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
  rendered 100,000 instances every frame, with six rounds of 32 warmup
  and 64 measured frames at 1280 × 720. The moving case updates every
  actor's transform and animation clock. It excludes active pursuit.
- The [server benchmark](../../tests/benchmark_windows.cpp) used four
  simulated clients with overlapping views of the damaged street. Each
  run timed ticks 121–360 including simulation and replication. It
  excludes socket transport.
- The [CPU visibility benchmark](../../tests/benchmark_zombie_visibility.cpp)
  used logical CPU 2 and four rounds of 30 warmup and 120 timed frames.

In the compiler comparison, each Clang build had two launches for the
regular walk and idle crowd, four for the damaged street, moving crowd
and server, and six for visibility. GCC had two per case and six for
visibility. We varied launch order and used fresh copies of each linked
binary. Launch ranges overlapped on several workloads. For example, server
ticks averaged 9.185–9.682 ms per launch with Clang and 9.228–9.399 ms
with ThinLTO. Treat small shifts cautiously, especially given the
[sensitivity to code placement](crowd-code-pages-2026-12-19.md).

Both Clang builds matched on the walk routes, sampled scene colors and
depths, crowd draw counts and images, visibility checksums, and server
counts and packet sizes. We did not compare packet contents. The GCC
damaged-street run matched the route and depth but differed on all four
color hashes. In the final capture, seven pixels differed from the Clang
reference by more than one 8-bit level.

## Profile-guided optimization with ThinLTO

For this second comparison we built both variants with `GD_THINLTO=ON`
and `GD_MULTIPLAYER=ON`, including a fresh build of the dependencies.
Compare the columns within this experiment. The earlier Clang trial
reused the GCC build's third-party libraries. We kept the project sources
fixed at `d380b21` plus the defaulted thunder constructor while other
workspace edits were in progress.

| Workload, mean ms unless specified | ThinLTO | ThinLTO + PGO | Time change |
|---|---:|---:|---:|
| Regular street per frame | 3.164 | 3.065 | −3.11% |
| Regular street launch to first report (s) | 14.628 | 14.151 | −3.26% |
| Damaged street per frame | 7.219 | 7.099 | −1.68% |
| Damaged street first simulation | 77.03 | 72.18 | −6.30% |
| Damaged street first frame CPU work | 1563.45 | 1479.89 | −5.34% |
| Damaged street launch to first report (s) | 15.189 | 14.747 | −2.91% |
| Open field, 100,000 idle per frame | 5.324 | 4.896 | −8.04% |
| Open field, 100,000 moving per frame | 18.858 | 18.283 | −3.05% |
| Four-player server per tick | 9.276 | 8.253 | −11.03% |
| Server simulation per tick | 6.904 | 5.993 | −13.19% |
| Server mean of launch p95s | 11.041 | 10.040 | −9.07% |
| Dense visibility, 100,000 per update and query | 0.1783 | 0.1896 | +6.36% |
| Spread visibility, 53,000 with 1,000 movers | 0.1332 | 0.1331 | −0.04% |

The largest server saving came from simulation. Both PGO launches took
about 8.25 ms per tick, compared with 9.27 and 9.29 ms for the control.
On the damaged street the first simulation saved 4.85 ms but still took
over four 60 Hz frame budgets. The dense visibility slowdown was consistent
across four launches per build and cost about 0.011 ms per query.

We ran two launches per build for each walk, crowd scenario and server
case, reversing the order for the second pair. One damaged-street control
was interrupted during startup and restarted with a fresh save. Only
complete runs contribute to the results. The idle crowd control varied
from 5.165 to 5.483 ms per frame, so the exact size of its improvement
is uncertain.

All 28 timed launches passed the workload checks. Both builds matched
on visibility checksums, server counts and packet sizes, walk routes,
scene counts, all sampled colors and depths, and open-field captures
including the final moving frame.

### Original three-workload training procedure

1. Save a copy of the Release viewer and the `benchmark_windows`,
   `benchmark_zombie_crowd` and `benchmark_zombie_visibility` executables as
   the ThinLTO control. Keep the build tree available for assets and libraries.
2. Rebuild the same project targets with `-fprofile-generate` on compilation
   and executable links. Apply the flag to the same targets as
   [ThinLTO](../../cmake/ReleaseOptimizations.cmake), leaving dependencies unchanged.
   On this machine GNU gold rejected references from the instrumented
   viewer's counters to discarded C++ sections. For the training viewer
   only, we replayed its CMake link command with `-fuse-ld=bfd` in place
   of `-fuse-ld=gold`. Both timed builds used gold.
3. Set `LLVM_PROFILE_FILE` to a separate absolute `.profraw` path for each
   training process. Use the regular walk for 600 frames, the damaged street
   for 240 frames and one four-client server session with 100,000 zombies
   and the `500.sav` fixture. Use fresh saves and the settings above.
4. Merge the three files with `llvm-profdata-19 merge -o game.profdata street.profraw broken.profraw server.profraw`.
   Our merged profile contained 9,784 functions. Replace the generation
   flag with `-fprofile-use=/absolute/path/to/game.profdata` and rebuild.
   Use a new profile path after retraining so the compile commands change.
5. Time the saved control and profile-optimized executables on the full
   workloads. The viewer routes overlap training, the measured server
   uses `5000.sav`, and the open crowd and CPU visibility tests are outside
   the training set. Instrumented runs contribute no timing samples.

Clang discarded mismatched profile entries for `main` in the two untrained
benchmark drivers and the four test executables. These programs have
different entry points from the training programs. There were no such
warnings for the viewer, server benchmark or shared game code. The audio,
navigation, floorplan and visibility tests passed on both timed builds,
including an additional real-map floorplan run.

### Adding visibility to training

We compared the same three training inputs with one additional run of
either the dense case alone or the complete `benchmark_zombie_visibility`.
All profiles had unit weight. Each timed build used Clang 19.1.1 and
ThinLTO. We rotated and reversed launch order across eight launches per
build on CPU 2. Each launch averaged four rounds of 30 warmup and 120
measured frames. All visibility counts and checksums matched.

| Mean µs per update and query | ThinLTO | Original PGO | Add dense | Add all four |
|---|---:|---:|---:|---:|
| Dense, 100,000 visible | 180.08 | 191.34 | 182.63 | 183.49 |
| Spread, 53,000 idle | 48.62 | 48.08 | 47.35 | 45.71 |
| Spread, 53,000 with 1,000 movers | 133.05 | 134.66 | 133.01 | 129.75 |
| Separated, 1,000 | 20.42 | 19.72 | 20.32 | 18.57 |

Dense-only training recovered 77% of the original dense regression.
Separate phase measurements placed most of the saving in the pass that
writes visible actors in ID order. Training on all four cost another
0.86 µs on dense visibility and gave the lowest means in the other three
cases. The [distribution builder](../../tools/build_linux_distribution.py)
uses the complete benchmark.

These are in-training workloads. In the dense-only follow-up, the two
PGO builds averaged 8.43 and 8.29 ms per server tick with overlapping
launch ranges. System load varied enough that the street and open-field
comparisons did not establish a frame-time benefit. The all-four comparison
above measured CPU visibility only.
