# Experimental Vulkan renderer

OpenGL remains the default for the game. Keep Vulkan opt-in while the
standalone viewer catches up. The next useful comparison is a repeatable
walk through the same town and forest scenes with matching visuals.

## What works today

The [build and controls guide](../docs/VIEWER.md#experimental-vulkan-scene-viewer)
shows how to keep a normal `build/` and an experimental `build-vulkan/`.
`GD_VULKAN=ON` adds Vulkan to the standalone executable. Each launch still
defaults to OpenGL. The two paths create different windows and own their
graphics resources separately. Changing backends requires a restart.

| Area | Implementation |
| --- | --- |
| Startup | [CMake option and shader compilation](../cmake/VulkanViewer.cmake), [backend selection](../src/main.cpp) after shared map and collision setup |
| Camera and input | [Vulkan viewer loop](../src/vulkan/viewer.cpp) with the existing free-flight and walking controller |
| Scene preparation | [Visibility and instance batches](../src/vulkan/scene.cpp) for terrain, buildings, forest volumes, trees and shrubs |
| GPU | [Device and uploads](../src/vulkan/device.cpp), [rendering and presentation](../src/vulkan/renderer.cpp), [shaders](../shaders/vulkan/) |
| Regression test | [Hidden window](../tests/test_vulkan_viewer.cpp) with a masked foreground card, terrain behind it, image readback and resize |

The viewer draws daytime scenery with sun shadows. Materials, water and
lighting are simplified. Doors and windows stay static. The Vulkan loop
does not run the full simulation, HUD, audio or multiplayer client.

## What the measurements support

In the [1080p Radeon 660M runs](../docs/benchmarks/vulkan-materials-2026-12-20.md#live-vulkan-scene-viewer),
2×2 terrain shading saved 0.65 ms in town and 0.71 ms in the forest
against full-rate Vulkan shading. Each result covers two runs per setting
at a fixed camera. Keep the 1×1 fallback and check visual stability in motion.
These numbers do not establish which API is faster at equal game content.

The [isolated material tests](../docs/benchmarks/vulkan-materials-2026-12-20.md#trees)
found no compelling benefit from mesh shaders or a separate compute queue.
Nonuniform texture indexing slowed the tested tree batches. Revisit these
only if a new workload changes the measured cost. The earlier
[draw submission tests](../docs/benchmarks/draw-submission-2026-12-20.md)
also found small gains from reducing CPU recording time.

## Suggested order for future work

1. **Match the camera and measurement first.** Replay fixed-step walks and
   turns from identical eye positions, angles and fields of view. Check
   terrain edges, nearby ground, tree cutouts and shadow stability at
   `forest-east` and `town-street` in the
   [camera list](../tests/terrain_material_views.txt). Compare captures
   outside timing. Record GPU timestamps separately from CPU preparation,
   presentation and frame-time spikes.
2. **Close scenery gaps.** Match ground detail, facade finishes, water,
   lighting and distant scenery. Check motion at 1×1 and 2×2 before
   deciding whether to expose a live terrain shading control.
3. **Bring over gameplay in small steps.** Reuse the existing simulation
   and collision state. Start with moving doors, glass and streamed interiors,
   then vehicles, animated actors and equipment. Integrate the HUD, input,
   audio, day/night cycle and weather before evaluating multiplayer.
4. **Compare like-for-like builds.** Use the [standard benchmarks](../docs/BENCHMARKS.md)
   with equal content, resolution, shadows and timing boundaries. Prioritize
   typical town and forest play. Keep the 100,000-zombie open-area case as
   an upper-limit regression check. Test a second GPU and a device without
   2×2 support before considering any default change.

Keep the OpenGL 3.3 baseline and its optional
[4.3 tree selection](../docs/benchmarks/dense-forest-gpu-2026-12-20.md)
independent of this work. `--gpu-trees` already chooses between CPU and GPU
selection during eligible frames on a capable context. A future settings
control could expose that choice without replacing the context. Defer live
API switching and a dedicated Vulkan executable until there is a concrete
need for them.
