# Direct writes to the distant zombie instance buffer

The [viewer](../VIEWER.md) has an opt-in `--persistent-zombie-instances`
switch. It targets views with many distant zombies. The regular OpenGL 3.3
upload path remains the default.

## Open-field results

On the Ryzen 5 7535HS with integrated Radeon 660M graphics, direct writes
reduced completed frame time in all 12 paired idle rounds and all 12 moving
rounds. The main saving was CPU time spent uploading and submitting draws.
GPU elapsed time rose slightly. Some CPU time shifted into preparation,
which includes waiting to reuse mapped memory.

| 100,000 actors | Standard ms/frame | Mapped ms/frame | Reduction | CPU zombie draws, ms | GPU elapsed, ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 5.085 | 4.839 | 4.8% | 0.689 → 0.135 | 4.174 → 4.234 |
| Moving | 21.908 | 21.579 | 1.5% | 0.732 → 0.172 | 7.134 → 7.225 |
| Idle with 100 wound masks | 5.440 | 5.377 | 1.2% | 0.769 → 0.335 | 4.722 → 4.743 |

These are paired measurements in the same Linux Release executable, using
OpenGL 4.6 and Mesa 24.2.8 at 1280 × 720. Each launch alternated order
over six rounds per path. Each round had 32 warmup and 64 measured frames
on the same fixed 60 Hz timeline. The table averages the per-launch medians
of round means, with two launches each for idle and moving and one for the
mixed case. The completed times include simulation, preparation and GPU
drain and exclude display swap. CPU and GPU times overlap.

Both paths submitted 100,000 actors every measured frame. Idle and moving
used ten draws and six million triangles. The mixed case used 30 draws and
6,184,100 triangles, with 99,900 mapped instances and 100 wound instances
on the standard path. The paired initial and end-of-round captures were
byte-identical in all five launches. The moving case changes all transforms
and animation clocks without running a full crowd chase.

## Gameplay checks

The [street walk](../BENCHMARKS.md#first-person-gameplay-walk) showed no
consistent frame-time gain. Both comparisons ran in standard, mapped,
mapped, standard order at 1280 × 720, with a fixed 60 Hz simulation, noon
lighting, no audio and separate saves. The table shows each launch's mean
over the timed blocks. In both tests the player was blocked after the
first few metres, so the results cover a limited part of the street.

| Population | Mean visible | Standard 1, ms | Mapped 1, ms | Mapped 2, ms | Standard 2, ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 100 | 33 | 3.011 | 3.121 | 2.898 | 3.152 |
| 100,000 | 4,522 | 9.785 | 9.459 | 9.673 | 9.511 |

Both used `--spawn -526.465 296.095 --benchmark-walk -90`. The 100-actor
walk used 1,080 frames and a 150 m radius with default graphics. Its final
frame contained only close actors. The large walk used 360 frames, a
1,000 m radius, the local graphics preferences and `--no-birds`. In its last
frame 3,639 of 4,425 visible actors used mapped records. The additional
10,000 dormant interior slots bring the mapped allocation to 33 MB.

The scene color and depth hashes matched at all 16 samples on the short-range
walk and all four samples on the large walk. Camera positions and draw counts matched.
Final screenshots including overlays varied by at most one channel value
out of 255 compared with the first standard run. Repeating the standard
run also showed this variation.

For a compatibility check, Mesa ran the viewer with
`MESA_GL_VERSION_OVERRIDE=3.3 MESA_EXTENSION_OVERRIDE=-GL_ARB_buffer_storage`.
With the option requested, the viewer reported a fallback to standard uploads.
Its eight-frame town overview drew all 1,000 actors and matched the OpenGL
4.6 screenshot byte for byte. The latter used 1,000 mapped records. This
checks the fallback on one driver. Performance on other GPUs is unmeasured.

## What changed

The Radeon 660M shares physical memory with the CPU. The old draw loop still
copied the visible records from a CPU vector into a GL buffer each frame.
At 100,000 actors the list contains 10 MB. The first experiment copied the
same vector into a persistent mapping with `memcpy`. One paired launch gave
5.17 → 5.25 ms for idle actors and another gave 21.70 → 21.69 ms for moving
actors. Both paths still copied the entire list.

The [selector](../../src/zombie_renderer.cpp) now has the option to build
the list directly in the [mapped buffer](../../src/zombie_instance_stream.cpp).
This removes the application's final copy. The driver still controls physical
placement. The CPU still computes poses, updates changed records and shares
memory bandwidth with GPU vertex fetches.

* Each of three segments has one fixed slice per model, sized for its whole
  population. Only the regular camera list at the lowest available detail
  uses the slice. Earlier opaque draws, wounds, shadows and the other detail
  levels reuse the original buffers. The mapping adds 300 bytes per allocated
  actor with the tested build, independent of the number of mesh variants.
* [Camera record reuse](zombie-camera-selection-2026-12-13.md) tracks which
  segments contain a valid record for this actor in its current slot.
  Changes of owner, source or list force a fresh write. Animation sampling
  and publication still run on every frame.
* Coherent read/write mapping makes the CPU's updates visible to subsequent
  draws. A fence after the camera pass protects each segment. The CPU
  queries visibility first, then waits for that segment's last draw before
  reusing it. A trial that fell back to the CPU vector on a busy segment
  disrupted record reuse and lost the idle gain in one launch.

## Reproduce the comparison

Use the [open crowd setup](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
and a fresh output directory for each launch.

```bash
cmake --build build --target benchmark_zombie_crowd -j4
mkdir -p build/benchmarks
out=$(mktemp -d build/benchmarks/zombie-stream-XXXXXXXX)
for trial in idle-1 move-1 wounded move-2 idle-2; do
    set --
    case "$trial" in
        move-*) set -- --moving ;;
        wounded) set -- --wounded 100 ;;
    esac
    ./build/benchmark_zombie_crowd assets/zombies/models "$out/$trial" --compare-streaming "$@" || break
    cmp "$out/$trial/baseline.ppm" "$out/$trial/mapped.ppm" || break
    cmp "$out/$trial/baseline-end.ppm" "$out/$trial/mapped-end.ppm" || break
    .venv/bin/python tools/summarize_render_benchmark.py "$out/$trial"
done
```
