# Tree shading and flashlight shadow culling

The largest improvement was in views filled with trees. The camera now uses
an instanced shader specialized for unlit, alpha-masked cards. The flashlight
shadow pass also uses the existing terrain and road index to reject cells
outside its own light volume.

## Standard map views

These are median GPU milliseconds per frame on a Radeon 660M with Mesa
24.2.8 at 1280×720. The reference was Release build `6f4610d`. Each build
ran two rounds of 96 measured frames per camera after 60 warmup frames per
round. Every matched RGB capture was byte-identical. Tree counts, triangle
counts and draw counts in the benchmark's geometry report matched as well.

| View | Before | After | Change in GPU time |
| --- | ---: | ---: | ---: |
| Forest, 24,079 trees | 6.530 | 5.427 | −16.9% |
| Forest, 11,487 trees | 6.379 | 5.099 | −20.1% |
| Aerial | 4.951 | 3.866 | −21.9% |
| Open clearing | 3.397 | 2.978 | −12.3% |
| Old forest, 100 m cutoff | 5.050 | 4.165 | −17.5% |
| Old forest, unrestricted | 7.140 | 6.125 | −14.2% |
| Town | 2.836 | 2.877 | +1.5% |
| Night forest, flashlight off | 5.065 | 4.167 | −17.7% |
| Night forest, flashlight on without shadows | 5.729 | 4.519 | −21.1% |
| Night forest, driving | 6.661 | 5.394 | −19.0% |
| Night town, flashlight off | 2.387 | 2.238 | −6.3% |
| Night town, flashlight on without shadows | 2.632 | 2.442 | −7.2% |
| Night town, driving | 3.072 | 2.876 | −6.4% |

Daytime town was mixed. The GPU median rose by 0.041 ms and the CPU
submission median rose from 1.823 to 2.763 ms. A second comparison reversed
the launch order and timed completed blocks with `4 192 town --throughput`.
The median of the four block averages fell from 3.280 to 3.069 ms per
daytime frame. The night views fell from 2.835 to 2.502 ms with the light
off, 3.149 to 2.923 ms with the light on and 3.612 to 3.292 ms while driving.
All four captures matched. Each comparison used one launch per build, so
the smaller differences are sensitive to background load and clock speeds.

## Active flashlight shadows

The driving views suppress the held light. Two additional on-foot views
keep the beam and its shadow map active. Both builds for this comparison
already used the specialized tree shader. With ground culling, median GPU
time fell from 5.810 to 5.224 ms in the forest and from 3.301 to 2.776 ms in
town. Both captures matched exactly. Tail times were mixed. The 95th
percentile fell from 9.284 to 8.778 ms in the forest and rose from 4.087 to
5.611 ms in town. Each view ran three rounds of 160 measured frames.

## Controls and reproduction

The [standard crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted all 100,000 actors in 10 draws and 6,000,000 triangles every round.
The captures and metadata matched. Median GPU time went from 5.592 to
5.794 ms and CPU render time from 11.847 to 10.878 ms. This scene has no
trees or active flashlight. The differences illustrate run-to-run variation.

Use the [map benchmark](../BENCHMARKS.md#other-isolated-renderer-comparisons)
with matching shaders and camera files for each build. Use `2 96 all` for
the map comparison and `3 160 flashlight-shadows` for the additional views.
The latter requires the two added camera presets in both harnesses. The
map runs used the default 1024² sun map, nearest vegetation filtering,
card splitting, the distant cache off and a fixed 60 Hz render timeline.
All asynchronous GPU samples were present. CPU and GPU work overlap.
These separate process runs exclude simulation, input and presentation
from the map measurements and cannot predict full-game frame rates.
