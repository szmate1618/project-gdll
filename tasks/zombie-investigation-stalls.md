# Zombie behavior handoff · Stalled investigations

**Priority** — Restore movement and responsiveness when a zombie cannot
reach a remembered position. Two encounters in Máriabesnyő mission 3
show the same symptom in build `e21f8fd6`.

## Reproduction and evidence

- **Fence, 445–505 s.** Fire the SMG near the fenced compound, break
  sight and watch from the upstairs window. At 505 s, 150 zombies within
  50 m had spent a minute in `investigating`. Each stayed within a
  horizontal span of less than 1 m.
  For 141, the straight line to their goal crossed a fence. Z1654 stood
  0.30 m from the fence with its goal still 35.5 m away. See the
  17:20:51 replay at 00:06–00:12.
- **Basilica, 720–1275 s.** Fire near the monastery entrance, then move
  through the upper rooms. Seventeen of the last 20 defenders stayed
  within 1 cm of their positions for 9 min 15 s. All retained sound
  targets at least 44.9 m away with perception active. Z5097's target
  was 588 s old at the end.

Local trace from 1 January 2027, attempt 2. Times are session seconds.
Use `5097` for the second case.

```bash
.venv/bin/python tools/summarize_campaign_trace.py \
  build/campaign-traces/campaign-1798819905389-0 --attempt 2 --zombie 1654
```

## What to investigate

Check [indoor route selection](../src/zombie_house_investigation.cpp#L59)
and [arrival handling](../src/zombie_behavior.cpp#L338). Ordinary movement
can require 0.1 mm horizontal precision, and [new sounds](../src/zombie_behavior.cpp#L550)
generally skip active investigators. Log the chosen route, blocker and time
since progress. The trace cannot distinguish crowd contact from a failed route.

## Acceptance checks

- With a reachable gate or stair, zombies make progress via the opening.
- With a sealed fence or inaccessible sound, zombies eventually search
  reachable space, disengage and respond to fresh stimuli.
- Preserve sight reacquisition, door attacks and intentional radio waits.
  Cover both cases in the [behavior](../tests/test_zombie_behavior.cpp) and
  [indoor investigation](../tests/test_zombie_house_investigation.cpp) tests.
