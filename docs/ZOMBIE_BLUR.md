# Rejected zombie-local eyesight blur experiment

The full-resolution depth-aware blur prototype was evaluated on 2026-11-12
and removed at the user's request after measurement. The renderer, shaders,
CMake targets, and original crowd benchmark have been restored to their
pre-experiment code.

A four-pixel radius added about 3.3–3.7 ms of GPU time at 720p and
5.9–8.6 ms at 1080p in the static fixtures. The standard animated-idle
100,000-zombie control measured about +2.9 ms at 720p. These results describe
the evaluated prototype and do not establish a lower bound for other blur
implementations.

See the [benchmark report](benchmarks/zombie-blur-2026-11-12.txt) for the
full measurements, protocol, limitations, and correctness checks.

Raw CSVs, captures, binaries, and source hashes remain under
`build/benchmarks/zombie-blur-2026-11-12/`. The complete prototype patch and
source snapshot, including its original build/run instructions, are preserved
locally under that directory's `rejected-prototype/` subdirectory. Those local
artifacts are ignored by Git. There is no active zombie blur option or target.
