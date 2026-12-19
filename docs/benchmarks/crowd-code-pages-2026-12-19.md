# Why identical crowd loops can run at different speeds

**Keep the 480-byte [zombie record](../../src/zombie_layer.hpp).** Grouping
the movement inputs and aligning the displayed pose reduced completed
frame time from **25.97 to 22.40 ms** with all 100,000 actors moving
on the test machine. This saves 800,000 bytes for the population.
The [street walk](#gameplay-checks) was slightly slower in both pairs.
The change targets large crowds and uses the existing renderer prefetch.
It requires no CPU pinning, hardware counters or runtime page management.

The [earlier dry crowd measurements](water-crowd-2026-12-19.md) found
large differences in how often the CPU waited for data. **The slowdown
reproduced at fixed code addresses.** Reloading selected pages of
compiled code changed the cost of the same loop in one running process.
Its bytes, virtual addresses, camera, population, graphics context and
CPU assignment stayed fixed.

The clearest lead is the [animation blend pointer](#the-animation-data-that-exposed-the-delay).
In the original build one actor in eight stores it on the next cache
line after the frame field. Fetching that line earlier saved 0.90 ms per
frame in the eight slow cases of one test. Across all 192 cases the
saving was 0.086 ms. [Keeping the fields together](#keeping-the-pose-fields-together)
cut slow cases from **27 to 0** in a separate test of 384 cases per layout.

The diagnostic tests used scratch copies of the Release renderer from
`2201542` on the same Ryzen 5 7535HS and the [idle overview with 100,000
visible zombies](../BENCHMARKS.md#required-case-zombies-open-100k-v1).
The hardware counts below cover only the CPU's mesh selection and pose
publication loop on the main thread.

## Separating the address from the executable file

The scratch harness placed 32 copies of `prepareZombieDraws` in a
fixed-address executable. Each entry had the same offset within its
4 KiB page. All callers shared the same direct destinations for visibility,
mesh detail and camera records.

Using a different destination for the same camera helper changed which
callers were slow. In a smaller build, shifting that destination just four
bytes also removed a large delay. But each relink creates a new file.
To test that confounder we copied **one finished executable** without
relinking. We checked its SHA-256 digest and all 32 entry addresses.
A hard link gave the original file a second name.

| File on logical CPU 4 | Callers averaging over 160 cycles per actor |
|---|---|
| Original | 8, 25 |
| Same file through a hard link | 8, 25 |
| Independent copy 1 | 6, 24 |
| Independent copy 2 | 29 |
| Independent copy 3 | 13, 28 |

Each entry averages four blocks of 12 measured frames after five warmups.
The cutoff describes this distribution only. On CPU 0 the original again
had slow callers 8 and 25. Copy 1 had 6, 24 and 27. Startup still changes
other addresses, so the next test removed restarts entirely.

## Changing one set of pages in a running process

Between blocks we used [madvise](https://man7.org/linux/man-pages/man2/madvise.2.html)
to release resident pages from an idle caller's read-only mapping.
For the control, Linux retained the underlying file contents in cache.
For the treatment we also asked Linux to discard the corresponding file
cache page with [posix_fadvise](https://man7.org/linux/man-pages/man2/posix_fadvise.2.html).
We checked which pages left the cache using
[mincore](https://man7.org/linux/man-pages/man2/mincore.2.html), read
them back, and verified every byte against its original value.
All these operations completed before warmup.

Reading back each page immediately after releasing it left the same three
callers slow across all 13 phases in the first launch. Releasing a group
before reading its pages back in a different order gave a clear effect.
Here are two examples from the same process on CPU 4.

| Selection cycles per actor | Caller 4 | Caller 11 |
|---|---:|---:|
| Initial | 132.2 | 139.0 |
| Reuse cached pages | 132.7 | 138.5 |
| Reload second page of every caller | 190.3 | 196.5 |
| Reload first page of even callers | 132.0 | 194.9 |
| Reload first page of odd callers | 132.7 | 132.6 |

In the split tests we released the mapping for both halves but kept the
other half's file contents cached. The change followed the selected
half. Across the two launches on CPUs 4 and 0, we measured the absolute
change in each caller's mean cycles from the preceding phase.

| Page treatment | Comparisons | Change over 20 cycles | Over 30 | Over 40 |
|---|---:|---:|---:|---:|
| Reload first caller page | 320 | 69 | 45 | 31 |
| Reload second caller page | 192 | 41 | 23 | 19 |
| Retain caller page in file cache | 192 | 0 | 0 | 0 |
| Reload only the shared camera helper | 64 | 0 | 0 | 0 |

Of the 68 changes over 30 cycles, 35 slowed down and 33 sped up. The
table below groups the two sides of each of those pairs by speed.
These pairs illustrate the large jumps. They are a selected subset,
and several callers share the same process and page treatment.

| Per actor unless noted | Faster | Slower |
|---|---:|---:|
| Selection time in ms per frame | 3.252 | 4.250 |
| Cycles | 134.9 | 181.3 |
| Instructions retired | 383.259 | 383.259 |
| Branch misses | 0.0274 | 0.0275 |
| Cycles stalled on the retirement queue | 44.8 | 90.7 |
| Demand fills from local memory per 1,000 actors | 33.8 | 148.8 |
| Hardware prefetch fills from local memory per 1,000 actors | 335.2 | 417.3 |

The median absolute change across all 512 caller reloads was just 2.75
cycles. The occasional large jumps explain why one pair of builds can
be misleading. A restart can reuse the same cached code pages, so
repeating launches of one file gives limited coverage of this variation.

## What this tells us about the CPU

The strongest explanation is sensitivity to the physical backing of the
instruction pages. The [AMD Family 19h optimization guide](https://www.lsferreira.net/public/knowledge-base/x86/upos/amd_zen3.pdf#page=45)
describes hardware that learns data access patterns for individual
instructions. Interference in such predictions could make data arrive
late even while the CPU fetches more cache lines ahead of time.

The measurements establish that reloading code pages can affect this
loop. They do not reveal physical frame numbers, the internal predictor
or how it distinguishes instructions. The local profiler requires
system-wide mode for precise AMD load samples. We kept profiling scoped
to the benchmark's main thread.

## The animation data that exposed the delay

The [renderer](../../src/zombie_renderer.cpp) already asks the CPU for
`displayedAnimationFrame` 20 actors ahead. When it reaches that actor it
also checks the pointer in `displayedAnimationBlend`. The two fields are
eight bytes apart. At `2201542` a [zombie record](../../src/zombie_layer.hpp)
occupied 488 bytes. The CPU uses 64-byte cache lines.

| Field | Offset in bytes | Actors on a different line from the frame |
|---|---:|---:|
| Frame | 200 | 0 |
| Clip | 204 | 0 |
| Blend pointer | 208 | 12,500 |

We checked the addresses of all 100,000 records. Each record advances
the field position by 40 bytes modulo 64. Every eighth frame field
starts at byte 56 of a line, so the clip fits beside it but the pointer
starts the next line. Prefetching the frame alone leaves a predictable
gap of one cache line per eight actors. That is close to the observed
difference of 115 demand fills per 1,000 actors in the large jumps.

### Testing the missing line

We kept the original caller instructions, including the frame prefetch.
A scratch version of `cameraRecord` issued one additional prefetch,
selecting the address at run time. It targeted the current render
state as a control, or one of the three animation fields 20 actors
ahead. The helper checked that the sorted ten-model fixture visited
each slot in order. The clock, camera and placement stayed fixed
between modes.

Each of the 192 cases matched the same CPU, caller and group of code
pages. We used the control to identify slow cases above 165 cycles per
actor. Cutoffs of 160 and 170 selected the same eight cases. All modes
retired 424.25 instructions per actor including the diagnostic work.

| Additional hint in the helper | Cycles per actor, all 192 | Cycles per actor, slow eight | Demand fills per 1,000 actors, slow eight |
|---|---:|---:|---:|
| Current render state | 144.7 | 180.0 | 118.1 |
| Future frame | 144.3 | 172.9 | 124.6 |
| Future clip | 144.3 | 173.0 | 127.7 |
| Future blend pointer | 140.8 | 139.7 | 42.3 |

The blend hint helped in **all eight slow cases**. Selection fell from
4.232 to 3.329 ms per frame in those cases. Six stayed slow with either
neighboring field. Two also improved with the frame or clip hint.
Across all cases the blend hint saved 0.086 ms in selection on average.
It reduced selection cycles in 159 of 192 comparisons and completed
frame time in 116.

This points to the cache line containing the pointer as a major contributor
to the extreme cases. All three future hints addressed the same actor,
and only the blend hint brought in the missing line. The experiment
cannot distinguish the pointer load from another access on that line.
The helper used the fixed population order to locate the future actor.
A general renderer cannot assume that order.

### Cost of issuing both hints in the caller

A second test placed two prefetch instructions side by side in the
caller. Only their target offsets varied between blocks. Changing
the caller itself changed how often the large penalty appeared.
Across 192 matched placements, just two exceeded 165 cycles per actor
when fetching the frame twice.

| Prefetch targets | Mean cycles per actor | Mean selection ms |
|---|---:|---:|
| Frame twice | 135.4 | 3.266 |
| Frame and clip | 135.5 | 3.266 |
| Frame and blend | 138.7 | 3.336 |
| Blend twice | 174.9 | 4.124 |

Fetching the frame and blend together reduced the two slow cases
from 186.8 to 139.3 cycles per actor, but increased the other 190
from 134.9 to 138.7 on average. Moving the hint to the blend field
alone left the frame exposed. Timing the entire selection loop matters
when weighing a change to the prefetch policy.

## Keeping the pose fields together

The first compact record used the eight bytes after
`restRoot` for the attack clip, three flags and the attack revision. This
put the frame at a 16-byte boundary without adding padding there.
`alignas(16)` kept it aligned for every element of the vector. This
version made updating moving actors slower.

The [final layout](../../src/zombie_layer.hpp) groups the flags, transform
and locomotion clocks with the asset ID. It uses `alignas(32)` on the
frame. This also aligns the start of each record, so the first 96 bytes
always fit within two 64-byte cache lines. The renderer still issues one
prefetch 20 actors ahead.

| GCC 14.2, x86-64 Release | Original | First trial | Final |
|---|---:|---:|---:|
| Record size in bytes | 488 | 480 | 480 |
| Frame, clip, blend pointer offsets | 200, 204, 208 | 208, 212, 216 | 224, 228, 232 |
| Poses split across 64-byte lines per 100,000 actors | 12,500 | 0 | 0 |
| Lines containing movement fields per walking actor | 4 | 4 | 2 |

We checked the actual addresses in a 100,000-element vector and the
loads in the compiled loop. The frame, clip and pointer tested by the
loop occupy 16 bytes on this build. The final layout also fits the rest
of the `shared_ptr` into the aligned block. Movement reads `asset`,
`attackClip`, `transform` and `walkSeconds` for walking and running actors.
We counted distinct lines containing these fields for each record.
Both trials save 800,000 bytes for 100,000 elements. The sizes and
pointer offset depend on the ABI and standard library.

### Testing different code placements

We rebuilt the same diagnostic harness for each layout. Each run used
the 32 caller addresses below and six phases. After the initial phase
we alternated reloading the second and first pages of every caller,
starting with the second. Each case averages two blocks at the same
address in the same phase, with four warmup frames and eight timed
frames per block. We ran the original and first trial on logical CPU 4,
then the first trial and original on CPU 0. We tested the final version
on CPU 0 and then CPU 4. Both cores are on the same processor.

| Selection, 384 cases per layout | Original | First trial | Final |
|---|---:|---:|---:|
| Mean ms per frame | 3.334 | 3.185 | 3.211 |
| Median ms per frame | 3.227 | 3.168 | 3.203 |
| 95th percentile of case means, ms | 4.228 | 3.317 | 3.318 |
| Mean cycles per actor | 140.0 | 132.6 | 133.9 |
| Instructions per actor | 383.3 | 390.3 | 390.3 |
| Demand fills from local memory per 1,000 actors | 47.1 | 32.4 | 39.6 |
| Cases above 165 cycles per actor, CPU 4 / CPU 0 | 14 / 13 | 0 / 1 | 0 / 0 |
| Cases above 165 cycles in both blocks | 26 | 0 | 0 |

The largest improvement was in the slow cases. Of 320 page changes per
layout, 42 changed the original loop's cost by more than 30 cycles per
actor. Just two did so in the first trial and none in the final build.
The original 27 slow cases averaged 159.5 demand fills per 1,000 actors.
The largest case mean in the final build was 54.5 fills per 1,000 actors.

The compiler also changed how it calculates array addresses. The new
loop retired seven more instructions per actor while taking fewer cycles
on average. These results measure the combined effect of alignment,
stride and generated code. The cases share processes and are correlated.
The percentiles describe sensitivity to placement across case averages.

All 18,432 timed frames in the six completed runs passed the population,
geometry and CPU checks. All 960 page checks passed, the counters ran for
their full enabled intervals, and captures matched at both animation times.
We excluded one interrupted original run on CPU 0 and repeated it in full.
Its 191 complete cases averaged 138.3 cycles per actor, compared with
139.4 on the repeat.

### Moving actors exposed a separate cost

We tested each change against the original executable with the
[standard crowd benchmark](../BENCHMARKS.md#required-case-zombies-open-100k-v1).
The OS scheduled all threads. Each launch used a fresh copy of the
executable and six rounds of 32 warmup and 64 timed frames. Each round
included the final GPU drain. A is the original and B is the trial in
that row. We repeated the eight-launch sequence for the first idle trial.

| 100,000 visible actors | Launch order | Original ms/frame | Trial ms/frame | Change |
|---|---|---:|---:|---:|
| First trial, idle | ABBA BAAB × 2 | 6.253 | 6.240 | −0.2% |
| First trial, all moving | BAAB ABBA | 25.575 | 27.346 | +6.9% |
| First trial, 100 wounded | ABBA | 6.256 | 6.381 | +2.0% |
| Final, idle | ABBA BAAB | 6.735 | 6.206 | −7.9% |
| Final, all moving | BAAB ABBA | 25.969 | 22.400 | −13.7% |
| Final, 100 wounded | ABBA | 6.386 | 6.236 | −2.3% |

The first trial lost all four moving pairs. The regression was concentrated
in `Renderer::updateZombies`. Preparation rose from 9.721 to 11.562 ms even
as CPU rendering fell from 10.676 to 10.575 ms. This motivated grouping
the movement inputs at the start of the record.

The final layout won all four moving pairs by **2.965 to 3.895 ms per
frame**. Preparation fell from 10.103 to 6.478 ms. The scripted movement
and idle behavior update together rose from 5.043 to 5.267 ms. CPU rendering
fell from 10.677 to 10.515 ms. This benchmark updates every transform
and bound every step. It bypasses pursuit, pathfinding and collision.

Two slow original launches account for most of the final idle difference.
Original launches averaged 6.239 to 7.438 ms each. The final ones ranged
from 6.168 to 6.238 ms. The two wounded pairs are a limited check.
These percentages apply only to this processor and workload.
Across the 48 launches all 18,432 timed frames passed the benchmark's
checks. Metadata and captures matched byte for byte within each scenario,
including the final moving frame.

### Gameplay checks

We ran the [multiplayer simulation benchmark](../../tests/benchmark_zombie_updates.cpp)
on the test horde with 1,600 travelers and 10,000 reserves. Four rounds
used 60 warmup and 240 measured steps at 60 Hz. The final transforms,
rest roots, walk clocks and gait flags of all 11,600 actors matched two
saved runs of the original build byte for byte.

On the [first-person street walk](../BENCHMARKS.md#first-person-gameplay-walk)
the final build was slightly slower in both pairs. Completed frames
averaged **3.241 ms originally and 3.323 ms after the change**. The four
launches in ABBA order averaged 3.272, 3.367, 3.279 and 3.210 ms. For
context, four earlier launches of the original binary ranged from 3.291
to 3.426 ms. This small sample shows no speedup in ordinary play.

We used the documented 1,080-frame street route at 1280 × 720, with
100 actors within 150 m, fixed steps, noon and audio disabled. The
crowd blocked most of the walk. The player covered only 4.50 m during
the eight measured blocks, with 33.5 actors visible on average. All
four launches matched on camera positions, distances, geometry counts
and 16 scene color and depth samples before overlays. Final captures
including the HUD differed by at most one level per 8-bit channel.

We rebuilt the viewer, multiplayer programs, tests and optional benchmarks
after changing the record layout. Of 379 CTest cases, 377 passed.
`multiplayer_campaign_sessions` timed out waiting for gameplay state and
`multiplayer_game_menu` failed to return to the briefing after abandoning
a mission. Both appeared in the failure log before this work. The
100,000-zombie loopback passed in isolation.

### Checking another machine

Start with the [standard benchmark](../BENCHMARKS.md#required-case-zombies-open-100k-v1).
Compare a Release build of `2201542` with the revised layout using the
same compiler, assets and graphics settings. Rebuild all consumers of
`ZombieInstance` for each version. Record the size and alignment of the
record and check field addresses across a vector against the target CPU's
cache line size. The C++ standard library can affect the layout.

Repeat the default, `--moving` and `--wounded 100` runs in alternating
order with fresh executable copies. Use the completed frame times from
`throughput.csv` and check preparation and rendering separately in the
per-round CSVs. Verify that draws, triangles, visible actors and captures
match. Include a normal gameplay route before drawing conclusions about
everyday performance.

## Reproducing the controls

Use the [single-process setup](water-crowd-2026-12-19.md#single-process-controls)
and [selection counters](water-crowd-2026-12-19.md#repeating-the-counter-measurements).
Keep the original game and system settings intact. Use dedicated scratch
files. The addresses below identify this build only.

1. Link the diagnostic harness as a fixed-address executable. Give
   `prepareZombieDraws` copy `i` the entry address
   `0xc00160 + i * 0x11000` for `i` from 0 to 31. Use shared destinations
   `0xac0940` for visibility, `0xad0f70` for mesh detail and `0xb0cfb0`
   for camera records. Check the addresses, sizes and direct calls after
   linking. For the file comparison, copy the complete file into three
   independent files and also create a hard link. Verify the digest and
   file identities before comparing.
2. In the grouped reload test, run 13 phases in one process. Each phase
   tests all 32 callers in shuffled and then reversed order. Each block
   warms up for four frames and measures eight. Rotate the two counter
   groups by block and frame. Repeat on logical CPUs 4 and 0, pinning
   only the main thread.
3. Start with a baseline, reuse the cached first pages, reload the second
   pages, reload even then odd callers' first pages and reload the two
   shared camera helper pages. Finish with first pages, second pages,
   first pages, cached first pages, first pages, second pages and first
   pages. For each phase compare each caller to itself in the preceding
   phase.
4. Only use clean read-only pages containing the scratch functions, while
   those functions are idle. Verify each against its original file offset.
   Release the pages from the selected mappings, then from the file cache
   for the treatment group.
   Check residency before reading back the group in permuted order.
   Compare each returned page with its saved bytes and check residency
   again. No system-wide cache flush or physical address access is needed.
5. For each field probe, vary the prefetch address at run time, with
   one selection per block. Check the emitted prefetch instructions.
   Test all four modes on all 32 callers in shuffled and reversed order,
   then reload the second caller pages and repeat. Reload the first
   caller pages and repeat again. Do this on CPUs 4 and 0. Match the
   modes by CPU, caller and phase. Use the same counters and block
   size as the grouped reload test.

Across the 34 original code page and prefetch launches, all 81,216 timed
frames passed the benchmark's population and geometry checks. All 34
reference captures matched. The 1,436 variant captures matched within
each of the two animation times used for capture. The 1,382 in-process
page checks passed, and the counter groups ran for their full enabled
intervals. These initial experiments left the renderer and system settings unchanged.
