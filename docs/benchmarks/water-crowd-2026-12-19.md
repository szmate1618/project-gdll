# Executable layout and the dry 100,000-zombie benchmark

The original executable built with water gameplay took **0.21 ms longer**
per completed frame. A second comparison reproduced the slowdown. Changing
where the linker placed the same compiled functions reversed the result.
The benchmark is sensitive to executable layout. Its 3.4% difference is a
poor estimate of what swimming or buoyancy costs.

[Hardware counters](#hardware-counters) point to the CPU waiting on
data while preparing visible zombies. The slowest diagnostic copies
took about **49 extra cycles per actor** with virtually identical
instruction counts. A [separate inlining trial](#checking-the-standard-executable)
saved **0.16–0.41 ms per frame** across two layouts. These initial
experiments used scratch builds.

A [follow-up with fixed code addresses](crowd-code-pages-2026-12-19.md)
reproduced the large swings by reloading selected code pages in a running
process. Separate links can change both function addresses and which
physical pages back them. The placement tests below measured those
effects together.

## What ran

The [open-field benchmark](../../tests/benchmark_zombie_crowd.cpp) builds a
flat terrain quad. The player, moving vehicles, rigid-body solver and mapped
water are absent. The observer remains outside activation range and the
benchmark checks that no zombie behavior becomes active. All 100,000 actors
animate at mesh LOD3, with six million triangles in ten camera draws.

The [camera immersion check](../../src/renderer_water.cpp) returns immediately
without water triangles. The fixture never supplies a particle water source
or emits a splash. The [blood pass](../../src/renderer.cpp) checks for events
but never draws spray or mist. The added water check in
[zombie_renderer.cpp](../../src/zombie_renderer.cpp) runs during shot tracing,
which this workload never invokes.

## Measurements

A is `88e0740` and B is `2201542`. Values are mean milliseconds per completed
frame without presentation. Each launch has six rounds of 32 warmup and 64
timed frames. Each round includes the final GPU drain. A positive change
means B took longer.

| Comparison | Launches per build | A | B | B minus A |
|---|---:|---:|---:|---:|
| Original measurement | 6 | 6.167 | 6.380 | +0.212 |
| Same binaries, reversed starting order | 4 | 6.180 | 6.457 | +0.277 |
| CPU stage timers enabled | 4 | 6.231 | 6.262 | +0.031 |
| Timers with original function offsets within a page | 2 | 6.214 | 6.278 | +0.063 |
| Same original objects with 2,496 bytes of link padding | 2 | 6.432 | 6.188 | −0.245 |
| Original binaries, main thread pinned | 4 | 6.576 | 6.682 | +0.107 |
| Padded binaries, main thread pinned | 4 | 6.712 | 6.483 | −0.229 |

B was slower in all ten adjacent pairs of unmodified launches. In the
repeat, idle simulation averaged 0.0366 ms on both builds. CPU render time
rose from 5.839 to 6.118 ms and the GPU interval rose from 4.469 to 4.592 ms.
CPU and GPU timings overlap. [CPU load can affect GPU timing](cpu-gpu-overlap-2026-10-22.txt)
on this integrated GPU.

With the main thread on one logical CPU, **all four blocks changed sign**.
The original B took 0.010–0.195 ms longer than A. With padding, B took
0.112–0.368 ms less. Relinking B alone changed its average by 0.200 ms.
This result persisted without thread migration. Across all 52 launches and
19,968 timed frames, the benchmark's population checks passed and all 52
reference captures matched byte for byte.

### Where CPU time went

These are inclusive measurements from the four launches per build with
[stage timers](../../src/frame_stage_profile.hpp) enabled. Adding the timers
changed the observed difference, so the breakdown only explains those runs.

| Stage in ms per frame | A | B |
|---|---:|---:|
| Visibility query including sorting | 1.5727 | 1.5712 |
| Mesh detail selection and publishing displayed poses | 3.5142 | 3.5426 |
| Zombie draw submission across all passes | 0.7219 | 0.7256 |
| Checking blood and splash effects | 0.0068 | 0.0071 |

The largest measured CPU cost was the [per-actor selection loop](../../src/zombie_renderer.cpp).
Comparing the release binaries showed the same instruction count in that
preparation function and the same calls, with changes to addresses and
member offsets. The small change in the empty effects pass cannot account
for the original frame difference.

## Following the cost inside one process

The next experiment used only B's compiled renderer. A scratch benchmark
switched between copies of the preparation loop once per block. The copies
shared one camera, population, renderer, graphics context and set of data
buffers. Each block reset the clock, warmed up for 12 frames and measured 32.
Each of eight cycles tested all 12 cases in shuffled order, reversing the
preceding order on alternate cycles.

The four functions under test were `prepareZombieDraws`, `ZombieVisibility::query`,
`zombieCameraDetail` and `ZombieGeometry::cameraRecord`. Starting from B's
original and padded layouts, each case changed one function's offset within
a 4 KiB page. Duplicate controls used the same offsets in different pages.
These are new combinations of addresses, so they can reveal sensitivity
without reproducing the exact placement of either original executable.

Two combinations stood out. In both, preparation started at offset `0x160`
and the camera record helper at `0x970`. Copy 8 used B's original offsets
for visibility and mesh detail. Copy 3 used B's shifted offsets for both.
Their entry points were 288 KiB apart and shared the same low 15 address
bits. These two combinations occur only in the diagnostic harness.

| Same executable, CPU selection time in ms | Copy 8 | Copy 3 |
|---|---:|---:|
| Logical CPU 4, first launch | 4.502 | 3.610 |
| Logical CPU 4, second launch | 3.718 | 4.468 |
| Logical CPU 0 | 3.785 | 4.375 |

On CPU 4, the slower copy took at least 0.67 ms longer than the median
of its peers in **every cycle** of each launch. Yet the slower copy changed
when the identical executable restarted on that same CPU. In another
launch, swapping just the camera record call targets across the 12 cases
gave 3.643 and 3.788 ms. The positions of all functions stayed fixed in
that control. A single observed improvement after relinking is therefore
insufficient evidence against a particular helper.

### Changing one call destination

Two more launches alternated the main thread between CPUs 4 and 0 during
each process. Copy 3 remained the slowest on both CPUs in both launches.
The next two launches changed only its call to `cameraRecord`. Both copies
of that helper came from the same object file, and their disassembly matched
after accounting for addresses. The executable differences were three bytes
of one direct call's displacement and the 20-byte build ID.

| Selection time in ms | Original target | Alternate target |
|---|---:|---:|
| Copy 3 on CPU 4 | 4.547 | 3.590 |
| Copy 3 on CPU 0 | 4.370 | 3.760 |
| Other 11 copies, both CPUs | 3.661 | 3.703 |

Across both CPUs, mean completed time for copy 3 fell from 7.330 to
6.565 ms. The other copies averaged 6.558 and 6.550 ms. All 48 first-cycle
captures matched. These controls narrow the sensitivity to the placement
of a frequently executed caller and callee. Changing the direct call
required a restart, which also introduced variation in the earlier runs.
The 0.765 ms difference applies to this diagnostic case only.

### Testing inlining

Two small helpers run for every healthy visible zombie in this overview.
`zombieCameraDetail` chooses mesh and animation detail. `cameraRecord`
reuses or replaces an instance in the camera draw list. A scratch GCC build
forced each helper into the caller separately and together. The same
benchmark compared all four combinations at four sets of page offsets
derived from the original and padded A and B builds, using B's logic
throughout. Each cell below averages 32 blocks on one logical CPU, in ms.

| Helper inlined | CPU 4 selection | CPU 4 frame | CPU 0 selection | CPU 0 frame |
|---|---:|---:|---:|---:|
| Neither | 3.701 | 6.571 | 3.736 | 6.616 |
| Mesh detail | 3.710 | 6.610 | 3.658 | 6.512 |
| Camera record | 3.643 | 6.515 | 3.619 | 6.519 |
| Both | 3.585 | 6.435 | 3.574 | 6.430 |

Inlining both improved completed frame time in 47 of 64 comparisons
matched by cycle, layout and CPU. It also enlarged the preparation function
from 8,785 to 9,962 bytes. Across all ten launches with multiple copies,
all 128 first-cycle captures matched byte for byte.

### Checking the standard executable

The final inlining comparison used the standard harness without the
extra copies, dispatch or stage timers. Each of four variants ran four
times with the main thread on CPU 4. All 16 captures matched. The reference
and inlined builds both used B's water mechanics.

| Layout | Reference ms | Both inlined ms | Time saved | Matched wins |
|---|---:|---:|---:|---:|
| Original link order | 6.727 | 6.316 | 0.410 ms (6.1%) | 4 of 4 |
| Same link padding as before | 6.533 | 6.372 | 0.161 ms (2.5%) | 3 of 4 |

CPU render time fell by 0.398 and 0.163 ms respectively. The one loss
was 0.013 ms. Inlining changes both the work per actor and the placement of
other code. The comparison measures their combined effect. The smaller
gain is sensitive to one pair with a 0.503 ms saving.

## Hardware counters

User-mode counters became available at `kernel.perf_event_paranoid=2`.
The first check left the existing 12-copy executable untouched. Counting
only the main thread, copy 3 cost **277.4 cycles per actor** across a
whole frame, against 236.5 for the other 11 copies. Both retired 458.6
instructions per actor. Branch misses were 0.097 and 0.098 respectively.
A separate launch showed 125.1 versus 86.4 cycles stalled on the CPU's
retirement queue. Redirecting the one call reduced this gap to 96.7 versus
90.8 cycles in another launch.

### Counting only mesh selection

Next, the scratch harness read the counters at the two existing timer
calls around selection. This excludes visibility, draw calls, the graphics
driver and warmup. Linking the counter reader moved all four sets of
functions forward by one 4 KiB page. The slowest copy changed again.
In the first launch it was copy 6, which used B's offsets except for
mesh detail. In the second it was copy 8. Each was slow in all eight
cycles of its launch. Each comparison uses the mean of the other 11 copies
in that launch.

| Per actor unless noted | Copy 6 | Others | Copy 8 | Others |
|---|---:|---:|---:|---:|
| Selection time in ms per frame | 4.604 | 3.702 | 4.650 | 3.755 |
| Cycles | 187.7 | 138.3 | 185.7 | 136.9 |
| Instructions retired | 383.31 | 383.30 | 383.30 | 383.30 |
| Branch misses | 0.076 | 0.074 | 0.074 | 0.074 |
| Cycles stalled on retirement queue | 96.9 | 47.2 | 94.6 | 46.0 |
| Demand fills from local memory per 1,000 actors | 178.4 | 44.5 | 180.3 | 53.4 |

When the CPU runs out of space to track unfinished work, it can stall
while waiting for older instructions to finish. The extra stall cycles
closely track the **49 extra cycles per actor** in both launches. These
counts can overlap other stalls. They cannot be added to total cycles or
used to assign every cycle to a specific load.

The first launch also saw 1.91 versus 1.92 cycles per actor with an empty
micro-op queue. In the second launch, hardware prefetch fills from local
memory **rose** from 0.350 to 0.480 per actor alongside the rise in demand
fills. The evidence points to data arriving late even though the processor
was fetching more data ahead of time. The counters do not identify the
exact load or explain how the instruction addresses influence it.

The inlining test also showed a real change in instruction count.
Across the four offsets on CPU 4, inlining both helpers reduced selection
from 383.3 to 339.3 instructions per actor (11.5%). Cycles fell from
137.2 to 132.1 (3.7%). The smaller cycle saving is consistent with the
loop spending some of its time waiting on data.

### Fetching camera records earlier

The [loader](../../src/zombie_layer.cpp) assigns models round-robin.
In this overview the sorted visible IDs visit ten camera lists in turn.
Fetching the `phase` field two slots ahead in the current list therefore
gives the CPU about 20 actors of lead time. A second hint fetched the
render state 20 visible IDs ahead. Both left the existing displayed-pose
prefetch in place.

The same caller and helper addresses served all four modes within each
layout. Each row averages 64 blocks across four layouts, eight cycles
and two CPUs. Wins compare the same CPU, layout and cycle against the
first row. A full frame includes the GPU drain.

| Extra prefetch | Demand fills per 1,000 actors | Selection cycles per actor | Cycle wins | Frame ms | Frame wins |
|---|---:|---:|---:|---:|---:|
| None | 40.6 | 135.6 | — | 6.719 | — |
| Render state | 41.1 | 136.4 | 23 | 6.710 | 29 |
| Camera record | 26.0 | 132.3 | 58 | 6.674 | 31 |
| Both | 25.6 | 132.8 | 55 | 6.552 | 48 |

The camera hint alone reduced demand fills and retirement queue stalls
in all 64 comparisons. Its average saving of 3.3 cycles per actor is
much smaller than the slow copies' 49-cycle penalty. This experiment
isolates a useful data stream but leaves the larger effect unresolved.
The two hints together had the best mean frame time, while camera alone
used fewer selection cycles. The test included run-time switches for both
hints, so the next check removed those switches.

### Returning to the original builds

The first standard comparison repeated the four-way launch order with
counters attached. Each build ran four times on CPU 4. We excluded the
first round of each launch. Frame time covers the remaining timed frames.
Counters cover the same rounds including warmup. We divided the counts by
the total number of actors processed. Here the cycle and fill counts cover the
entire main thread, which also handles visibility and draw submission.

| Build | Frame ms | Cycles per actor | Retirement stalls per actor | Demand fills per 1,000 actors |
|---|---:|---:|---:|---:|
| A | 6.342 | 220.3 | 81.6 | 412 |
| B | 6.637 | 230.0 | 88.9 | 495 |
| A plus padding | 6.729 | 236.4 | 95.2 | 508 |
| B plus padding | 6.607 | 229.3 | 88.5 | 488 |

B was slower by 0.295 ms in the original layout (four of four comparisons)
and faster by 0.122 ms with padding (three of four). Both the stall count
and demand fills reversed direction with frame time. The unpadded gap
varied from 0.040 to 0.584 ms. These are averages on a shared machine,
and the counters cover more than selection. They support the same
explanation for the original observation without pinning down its cause.

### Camera prefetch in the standard executable

The final comparison added only the two-slot camera hint to B. We checked
both layouts byte for byte. All four entry addresses stayed fixed within
each pair. The executable text outside the original 432-byte span of
`cameraRecord` was identical, including the entire caller. Inside that
span the compiler changed the helper as well as adding the prefetch.

| Layout | B frame ms | With hint ms | Mean saving | Matched wins |
|---|---:|---:|---:|---:|
| Original | 6.611 | 6.537 | 0.075 ms | 3 of 4 |
| Padded | 6.566 | 6.499 | 0.067 ms | 3 of 4 |

The average saving was about 1.1%. Individual pairs ranged from a
0.453 ms gain to a 0.656 ms loss. Retirement stalls fell by 4.8 and
4.6 cycles per actor on average, while whole-thread demand fills changed
by less than 1% in each layout. Results include all pairs. This is a
candidate for further testing, with a much smaller effect than the
variation between launches.

Across the hardware counter experiments, 44 launches completed 52,224
timed frames with the expected population, draws and triangle counts.
The 44 reference images matched each other, as did the 156 variant
captures. All measured groups reported equal running and enabled times.

## Recommendation

Keep the water mechanics unchanged on the evidence from this dry benchmark.
The [subsequent layout comparison](crowd-code-pages-2026-12-19.md#keeping-the-pose-fields-together)
found a way to reduce the slow cases by grouping animation and movement
fields in `ZombieInstance`. It also tested moving and wounded actors and a
normal street view. The [water-specific follow-ups](../../tasks/suggested-optimizations.md#10-reduce-water-effect-and-physics-costs)
cover first-use particle costs, spilled liquids and submerged blood clouds.

The counter measurements point to longer waits for data in the slow
copies. The [code page experiment](crowd-code-pages-2026-12-19.md)
shows why changing one call and relinking cannot isolate the cause.
Keep forced inlining and the extra camera hint experimental. Use code
padding only as a diagnostic control.

## Reproduction

Linux Release builds used GCC 14.2 with `-O3 -DNDEBUG`, a Ryzen 5 7535HS on AC
power, Radeon 660M and Mesa 24.2.8 at 1280 × 720. The historical build used
its own sources, headers and shaders. Object files unaffected by the changes
and their transitive includes were shared. Both runs loaded the same ten
character assets. Run the [standard case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
without extra feature flags, once per output directory. Compare the mean of
the six `completed_ms_per_frame` values in each `throughput.csv`.

1. Keep the two original executables. Alternate launches in `ABBA BAAB ABBA`
   order, then repeat in `BAAB ABBA` order.
2. In separate copies of the benchmark, scope a `frame_stage_profile::Capture`
   around each timed frame after draining previous queries. Store one profile
   per frame and write the measurements after the timed block. Compare in
   `ABBA BAAB` order.
3. Relink each original using its existing object files and libraries. Verify
   the unmodified link reproduces the original byte for byte. Insert an
   uncalled object with 2,496 bytes of padding in the text section between
   `frame_profile.cpp.o` and the static libraries. Use the same compiler
   protection flags as the other objects. This test used a C translation
   unit containing `asm(".text\n.space 2496,0");` built with
   `-fcf-protection=full`. Leave gameplay, shaders, data
   structures, compiler optimization and draw order unchanged.
4. Check symbol locations with `nm -CS`. Here the padding matched the change
   in address modulo 4,096 introduced by profiling. Adding 1,600 bytes to
   the instrumented build instead restored the original offsets for
   `prepareZombieDraws`, `drawZombieGroup`, `ZombieVisibility::query` and
   `zombieCameraDetail`. The two padding sizes depend on the toolchain and
   build. Run the restored builds as `AB`, the shifted uninstrumented
   builds as `BAAB`, then the restored builds as `BA`.
5. To control for CPU migration, pin only the benchmark main thread to
   logical CPU 4 after graphics initialization and before timed rounds.
   Leave driver threads alone. Label the shifted versions of A and B
   as C and D respectively. Use `ABDC BCAD CDBA DACB` so each build
   appears once in every position and every ordered pair occurs once
   within a block.

### Single-process controls

The scratch harness made copies of B's Release object files with distinct
names for the four functions and separate text sections. A linker script
placed each section at the desired offset. One dispatch per preparation
pass selected the caller. Per-actor calls remained direct. The build checked
the addresses, function sizes and resolved call destinations against
the case table. Offsets below are hexadecimal.

| Layout | Preparation | Visibility | Mesh detail | Camera record |
|---|---:|---:|---:|---:|
| A | 760 | 440 | 940 | 5b0 |
| B | 160 | 940 | f70 | fb0 |
| A plus padding | 120 | e00 | 300 | f70 |
| B plus padding | b20 | 300 | 930 | 970 |

Use the two B rows for the placement test. Make four additional cases
from each by substituting one offset from the other B row. Duplicate
each unchanged B row once. For the inlining test, use all four rows
with each helper combination. For the separate executable check, replace
only `zombie_renderer.cpp.o` in a scratch copy of the renderer archive
and link the standard benchmark. Verify the unchanged control links
byte for byte against the original before running. The inlining trial
made the same mesh-detail calculation visible in the renderer translation
unit and used GCC's `always_inline` attribute on both helpers.

The CPU crossover used logical processors 4 and 0, on different physical
cores. Keep the same process alive for the eight cycles, switching only
the main thread between cycles in order `40040440`. Reverse the starting
CPU for a second launch with order `04404004`. Record the CPU at each
timed frame to check the assignment. Repeat both orders with copy 3's
call to `cameraRecord` redirected from the helper at offset `0x970` to
the identical one at `0xfb0`. Verify that the entry points, schedule and
other calls are unchanged.

### Repeating the counter measurements

Use `perf list --details` to check the event definitions on the test CPU.
This host ran Linux perf 6.11.11. Check access with
`perf stat -e cycles:u,instructions:u,branch-misses:u -- true`.
The [Linux Zen 3 event definitions](https://lkml.iu.edu/hypermail/linux/kernel/2104.0/05570.html)
distinguish demand fills (`ls_dmnd_fills_from_sys.mem_io_local`),
hardware prefetch fills (`ls_hw_pf_dc_fills.mem_io_local`) and software
prefetch fills (`ls_sw_pf_dc_fills.mem_io_local`). The source category
covers local DRAM or I/O. Use
`de_dis_dispatch_token_stalls2.retire_token_stall` for cycles when the
CPU lacked retirement queue space.

1. Open a group of five user-mode counters with `perf_event_open` on
   the benchmark main thread only. Disable inheritance. Read enabled and
   running times together with the counts to check for multiplexing.
   Use cycles in every group. Pair instructions and branch misses with
   branch count and cache misses for the selection test.
2. For the unmodified binaries, take differences between successive
   flushed round messages. Exclude the first cycle of the multi-copy
   test, which writes screenshots. Each of the remaining seven cycles
   has 12 blocks of 44 frames. For the standard executable, exclude
   round zero and measure five rounds of 96 frames. These external
   boundaries are approximate because the reader runs separately.
   In the memory group count demand, hardware prefetch and total local
   fills plus retirement stalls alongside cycles.
3. For selection alone, redirect the clock calls only in the copied
   preparation objects to a wrapper that reads the group before and
   after selection. Verify the call order against the timer for
   `Stage::zombieSelection` and check for eight timer calls per frame.
   Rotate the group by frame and block number. The first launch used
   eight groups, four frames per group per block. The second alternated
   two groups, 16 frames each. In the second, count software prefetch
   fills in place of total fills. Check that the copied function
   sizes, relative addresses and helper destinations still match.
4. For the prefetch trial, use all four layouts and select the hints
   at run time. In `cameraRecord`, prefetch `records[slot + 2].phase`
   only when that slot exists. In the caller, use the same future ID as
   the existing pose prefetch to read the render state. Shuffle the 16
   combinations, reversing the order every other cycle. Repeat on CPU 0.
   For the standard comparison, build just the camera hint into B and
   repeat the four-way order with B and the new build, each with and
   without padding.
