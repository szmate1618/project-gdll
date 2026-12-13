# Adaptive ordering for zombie visibility

The renderer keeps the camera, sun and flashlight union in ascending actor
ID order. On SSE2 builds, a union with at least 4,096 entries covering
at least 5% of allocated slots uses a direct scan. Otherwise, comparison
sorting handles up to 256 entries and byte-wise radix sorting handles the
rest. This choice is automatic on every query. It affects rendering only.

Each ID belongs to one fine cell. Its byte holds camera, sun and flashlight
in bits 0, 1 and 2. Zero marks an absent ID. A 16-byte load gives a mask of
occupied slots. Full packets emit every ID, mixed packets enumerate set bits
from low to high, and empty packets emit nothing. A scalar tail handles the
last partial packet. The index clears the bytes before each dense query and
releases scratch memory on population reset. Storage is about 98 KiB for
100,000 slots in addition to any radix scratch retained from earlier queries.

The thresholds leave headroom around the crossover in a shuffled 100k
fixture. The scan lost with 961 hits, was close at 2,500 and took 0.179 ms
versus 0.211 ms with 10,000 hits. That synthetic sweep varied the camera and
light rectangles and forced individual algorithms. The crossover will vary
by processor, population and ID layout.

## Integrated build compared with 5db7ede

Release on Linux, Ryzen 5 7535HS, integrated Radeon 660M and Mesa 24.2.8.
The [CPU benchmark](../BENCHMARKS.md#zombie-visibility-blocks) ran on
logical CPU 6 in A B B A A B launch order. Each entry is the median of
three launch medians across four rounds of 30 warmup and 120 timed queries.
All ordered ID and pass checksums matched, including a separate profiled
run. The first and last timed query in each round also matched a full scan.

| CPU query | Previous | Adaptive |
| --- | ---: | ---: |
| 100,000 visible | 1.232 ms | 0.451 ms |
| Spread 53,000, stationary | 0.0503 ms | 0.0483 ms |
| Spread 53,000, 1,000 movers | 0.1736 ms | 0.1732 ms |
| Separated 1,000 | 0.0215 ms | 0.0217 ms |

The last three cases kept their previous sorting algorithms. Small timing
differences there give no evidence of a benefit.

The [open-field benchmark](../../tests/benchmark_zombie_crowd.cpp) ran at
1280 × 720 with `--world-shading-cache` in A B B A launch order. A is the
previous build and B is the integrated build. Each launch used six rounds
of 32 warmup and 64 measured frames. Values below average the two launch
medians for each version. CPU and GPU intervals overlap.

| Open-field 100k | Previous | Adaptive |
| --- | ---: | ---: |
| Completed frame | 12.594 ms | 11.307 ms |
| CPU render | 12.186 ms | 10.879 ms |
| GPU elapsed | 6.517 ms | 6.263 ms |

Completed time fell by 10.2% in this test. The four RGB captures were
byte-identical. All frames retained 100,000 actors, six million triangles
and ten draws. The change is on the CPU. The GPU elapsed interval varied
between launches on this shared-power machine. The open field uses idle
behavior and the lowest mesh level. These figures do not predict the
speedup in an ordinary street view or on a sparse multiplayer client.
