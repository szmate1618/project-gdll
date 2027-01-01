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

- [ ] Trace `advanceKnockdown` in [zombie_knockdown.cpp](../src/zombie_knockdown.cpp).
      Check why `zombieStandingFeet` or `canStand` might reject recovery.
      The cause is unconfirmed.
- [ ] Add a [regression test](../tests/test_zombie_knockdown.cpp) and rerun
      the replay with a rebuilt probe. Verify Z5097 can rise once space is
      clear and that genuinely blocked zombies stay down until safe.
