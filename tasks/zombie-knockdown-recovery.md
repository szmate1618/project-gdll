# Fix the basilica defender that stays down

Z5097 stayed alive in room 21 with `ZombieFallPhase::down` at every sample
from 80 to 600 seconds (8 min 40 s). Its pelvis settled near world XYZ
(-258.70, 20.01, 28.13) m. This happened both before and after `7c4d9fcd`.

Replay the 17 Máriabesnyő basilica defenders at 60 Hz with closed doors,
each starting 2.5 cm closer to its outdoor goal. From the repository root,
the local baseline replay uses the saved positions in
`build/benchmarks/entrance-routing-8RSTGCWj/stalls.txt`.

```sh
GD_PHYSICS_WORKERS=1 SHIFT=0.025 build/benchmarks/investigation-recovery-Lf8118od/verified/offset 0 1
```

- [x] Trace `advanceKnockdown` in [zombie_knockdown.cpp](../src/zombie_knockdown.cpp).
      The floor was walkable and the crowd cleared, but the standing capsule
      under the settled pelvis still overlapped the door by about 18 cm and
      the jamb by about 11 cm. Every retry tested the same point.
- [x] Add [knockdown](../tests/test_zombie_knockdown.cpp) and
      [standing clearance](../tests/test_zombie_movement.cpp) regressions.
      [Recovery](../src/zombie_movement.cpp) now shifts away from side
      contacts by at most one body radius. A narrow gap or an occupied
      destination still blocks the rise.
- [x] Rerun the ten-minute replay with the rebuilt probe. Z5097 fell at
      75.45 s, started rising at 81.93 s, stood at 83.93 s and crossed the
      exit at 147.4 s. All 17 defenders reached their outdoor goals.
