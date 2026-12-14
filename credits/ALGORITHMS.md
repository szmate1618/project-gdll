# Algorithm credits

These entries credit the people and publications we learned from. They
describe how we used each idea without claiming who first invented it.
See [software credits](software/README.txt) for third-party code and licenses.

## Adaptive SIMD byte-array scan for zombie visibility

Spatial traversal returns actors in cell order. The renderer reads actor
data more efficiently in ascending ID order. When enough actors are visible,
we can recover that order by scanning a byte array indexed by actor ID.

### Sources of inspiration

- Amadou Ngom, Prashanth Menon, Matthew Butrovich, Lin Ma, Wan Shen Lim,
  Todd C. Mowry and Andrew Pavlo,
  [Filter Representation in Vectorized Query Execution](https://db.cs.cmu.edu/papers/2021/ngom-damon2021.pdf)
  (DAMON 2021). Their comparison of selection vectors and bitmaps suggested
  choosing between a list of IDs and a mask based on the fraction selected
  and the work that follows.
- Junchang Wang, Fei Gao, Fu Xiao and Manos Athanassoulis,
  [BitEngine: Rethinking Query Processing with Bitmap Indexes](https://www.vldb.org/pvldb/vol19/p5011-athanassoulis.pdf)
  (PVLDB 2026). Their use of bitmaps across query operations illustrated
  how to carry selection information through multiple processing steps.
- Daniel Lemire,
  [Iterating over set bits quickly (SIMD edition)](https://lemire.me/blog/2018/03/08/iterating-over-set-bits-quickly-simd-edition/)
  (2018). His explanation of finding the lowest set bit by counting
  trailing zeros informed how we visit occupied slots in a partially
  filled group.

### How the renderer applies these ideas

[ZombieVisibility::orderVisible and orderByPassMask](../src/zombie_visibility.cpp)
implement the scan locally. The three flags, SSE2 grouping and thresholds
come from our renderer requirements and [measurements](../docs/benchmarks/adaptive-zombie-ordering-2026-12-13.md).

1. Clear one byte per allocated actor slot. For each unique result, store
   camera visibility in bit 0, sun shadow membership in bit 1 and flashlight
   shadow membership in bit 2. Zero means absent. A shadow-only actor keeps
   its place even when the camera bit is clear.
2. Compare 16 bytes at a time with zero using SSE2. Form a 16-bit mask with
   one set bit per occupied slot. Skip empty groups and emit full groups in
   order. For mixed groups, emit the lowest set bit's ID and clear that bit
   with `mask &= mask - 1` until the mask is empty.
3. Check any remaining bytes individually. The resulting list has ascending
   IDs and preserves all three flags for every actor.

The scan runs on SSE2 builds when the union of the three passes contains
at least 4,096 actors and covers at least 5% of allocated slots. Comparison
sorting handles up to 256 results. Radix sorting handles the remaining
cases. The [research notes](../docs/OPTIMIZATION_RESEARCH.md#1-dense-crowds-benefit-from-a-different-result-format)
trace the experiments behind this choice.

## Opaque building and scene draw ordering

[OpaqueSceneOrder::sort](../src/opaque_scene_order.cpp) adapts the density
choice and set-bit iteration above. Each opaque draw list needs only one
membership bit per source ID. Scanning the bitset restores source order
for coplanar surfaces, separately for near and distant draws.

Up to 256 draws use comparison sorting. For larger lists we try a bitset
if it fits in four machine words per result on average. Sparser lists use
radix sorting. A repeated ID also triggers radix sorting so both draws
survive.

The [ordering benchmarks](../docs/benchmarks/tree-town-order-2026-12-14.md)
also cover a separate [tree optimization](../src/tree_depth_order.cpp).
It extends the project's stable depth ordering from commit `7ccd1bd` by
using SSE2 to assign four trees at a time to 8 m depth bands.
