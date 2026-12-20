# Draw submission on the Radeon 660M

Keep the existing batched OpenGL draws. Indirect submission made little
difference on the moving camera. A separate native Vulkan depth replay
found less than 0.003 ms between batched OpenGL and Vulkan indirect draws
on the same geometry. This experiment provides little reason to port the
viewer for draw submission alone.

## OpenGL 4.3 in the full map benchmark

The trial replaced `glMultiDrawElements` in
[building batches](../../src/building_renderer.cpp) and
[ground chunks](../../src/renderer_chunks.cpp) with CPU-built, streamed
20-byte indexed indirect commands and one `glMultiDrawElementsIndirect`
call per existing batch. Single draws, CPU visibility, ordering, materials
and shaders stayed intact. The timed interval includes packing commands,
buffer uploads and the final GPU drain.

| View | Existing ms/frame | Indirect ms/frame | Indirect wins |
| --- | ---: | ---: | ---: |
| Five fixed town views | 1.971 | 1.951 | 19/30 |
| Two fixed forest interiors | 2.751 | 2.724 | 9/12 |
| Aerial | 3.322 | 3.343 | 2/6 |
| Clearing | 2.152 | 2.157 | 3/6 |
| Old forest, 100 m | 4.115 | 4.102 | 3/6 |
| Old forest, unrestricted | 3.146 | 3.114 | 4/6 |
| Two turning forest interiors | 2.926 | 2.925 | 6/12 |
| Turning street | 2.077 | 2.078 | 3/6 |

Release, Mesa 24.2.8 radeonsi, 1280 × 720, OpenGL 4.3, GLSL 430.
The [map benchmark](../../tests/benchmark_render_wins.cpp) used
[outdoor views](../../tests/outdoor_views.txt), tree wind, the distant
cache, building appearance and the world shading cache. Each of six
paired rounds alternated order. A block ran 60 warmup frames and 80 timed
frames for a fixed pose or 240 timed frames for a full turn at 90°/s.
Rows average per-view medians of completed round means. Across 61 paired
checks, RGB, camera depth, sun depth, cache state and tree counts matched
exactly. The trial stayed outside the viewer.

## Native Vulkan and OpenGL depth replay

The replay isolates the indexed draws above. It captures the two forest
interiors, street, shop, facade and industrial views at 12 headings each,
30° apart. The capture repeats a pose before collecting the 1280 × 720
camera draws. It checks for reversed depth and excludes shadow maps,
depth-disabled writes and the terrain color resolve. The resulting 72
views contain 20,970 indexed ranges. Forest rows measure buildings and
ground seen from the forest. The replay omits vegetation.

Both APIs use the same positions, indices, per-group matrices and range
order. The test uses a single depth pipeline, a 32-bit floating-point
target, zero-to-one clip depth, a clear value of zero and a greater-depth
test. Equality at terrain ties leaves the same stored depth. The Vulkan
viewport reverses Y. There is no material shading, visibility calculation,
simulation, presentation or per-frame readback.

| Method | Town µs | Forest µs | Town CPU µs | Forest CPU µs |
| --- | ---: | ---: | ---: | ---: |
| OpenGL individual draws | 72.67 | 53.90 | 5.86 | 2.90 |
| OpenGL multi-draw | 72.53 | 53.36 | 3.77 | 1.96 |
| OpenGL indirect | 70.49 | 53.40 | 4.18 | 1.86 |
| Vulkan individual draws | 76.87 | 53.88 | 27.50 | 13.72 |
| Vulkan indirect | 74.97 | 53.33 | 19.61 | 10.85 |
| Vulkan prerecorded individual draws | 77.26 | 53.67 | 1.10 | 1.09 |

The first two columns are **completed microseconds per replay**, including
submission and drain. CPU columns time recording or issuing calls before
submission or flush, including timer overhead. Drivers can defer work.
These CPU columns measure a different part of each API and cannot be added
to the completed time.

The native test ran on RADV, Vulkan 1.3.289. It issued one queue submission
per replay, with three fenced frame slots and independent depth targets.
OpenGL used three equivalent targets, fences and one flush per replay.
The indirect variants copied preselected commands into a per-slot buffer.
Vulkan used coherent mapped memory. The prerecorded variant reused a
complete command buffer per heading. This assumes a perfect cache hit even
as the replay switches views, giving reuse an optimistic test.

Each API ran twice, reversing API order on the second pass. Each launch
tested all six orders of its three variants per camera with 48 warmup and
960 measured frames per block. Rows average the per-camera medians of
12 block means. Validation ran separately with the Khronos layer enabled.
The three variants of each API produced bitwise identical depths for all
72 views. Across APIs, 189 pixels differed in coverage and 316 differed in
depth by more than 0.0001 out of 66,355,200 samples. Smaller floating-point
differences were common. An initial replay used conventional depth on
reversed-depth projections. Its timings were discarded.

Vulkan indirect draws saved about 8 µs of CPU recording time in town
relative to individual Vulkan draws. Even prerecorded commands had little
impact on completed time. A future backend experiment should first identify
a larger cost in a representative frame, such as a measured wait for GPU
results. The replay estimates neither the cost of a full Vulkan viewer nor
the benefit of changing the lighting and material passes.
