# Performance handoff · Máriabesnyő mission 3

Linux Release build `e21f8fd6`, Radeon 660M, 1 January 2027. Times are
Budapest local time. Investigate these two problems separately.

## 1. Sustained GPU slowdown upstairs

Cross the fence near X −247, Z −24 and climb the [monastery rear stairs](../assets/buildings/mariabesnyo-basilica/README.md#finding-your-way-inside)
in daylight. The lower landing averaged **5.77 ms GPU and 59.7 FPS**.
Upstairs at 17:25:41–17:26:01, the client averaged **17.18 ms GPU and
50.5 FPS**. The earlier building near the fence held 60 FPS with a
16.69 ms total frame time, consistent with VSync.

The [sunlight shader](../shaders/basic.frag#L366) checks the building's
26 outer edges and four courtyard edges. In the Rear walk, overlapping
surfaces led to **1.54 million containment checks per 1280 × 720 frame**.

Reproduce the isolated view with camera XYZ in metres
`(-254.4, 24.64, 5.5)`, yaw −18°, pitch −6°, game hour 12.2.
Across four alternating runs, median GPU time was 11.7 ms with saved
door angles, 13.8 ms with all doors closed and 5.7 ms with a rectangular
containment test. The probe omitted actors, HUD and replay. The rectangle
can incorrectly shadow the courtyard and is only a diagnostic control.

**Next step** — Test precomputed indoor membership for static surfaces
or reduce overdraw in [floorplan rendering](../src/floorplan_renderer.cpp#L89).
Verify sunlit courtyards, wall edges, doorways and night views. Compare
GPU time and delivered FPS on the same route using the [benchmark guide](../docs/BENCHMARKS.md).

Local evidence in `build/benchmarks/fence-frame-times-bZPzdpbC/` includes
`monastery.md`, camera poses, timings and coverage counts.

## 2. Intermittent replay hitches

Check each clip's [performance.csv](../docs/REPLAY.md#finding-a-slow-frame)
under `build/distribution/play-e21f8fd6/userdata/replays/`.

| Replay ending | Clip offset | Frame | Foreground replay work |
|---|---:|---:|---:|
| 17:17:15 | 00:15.78 | 276.7 ms | 272.9 ms |
| 17:18:43 | 00:18.07 | 179.7 ms | 100.0 ms |
| 17:22:14 | 00:25.95 | 131.9 ms | 128.0 ms |

Replay timing can include waits for earlier GPU work. Repeat the drive
with recording enabled and with `--no-replay`, then test export separately.
Instrument [readback and buffer mapping](../src/replay/capture.cpp#L106).
Compare p99, worst frames and missed captures. Check that improvements
preserve video timing and HUD alignment across all export modes.
