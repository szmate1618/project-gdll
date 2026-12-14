# Player injury follow-ups

The [health and treatment guide](../docs/VIEWER.md#hud) describes the current
rules. The viewer and server share [contact locations](../src/player_hit_location.cpp),
[guard redirection](../src/player_fighting.hpp) and [wound scores](../src/player_vitals.hpp).

- [ ] **Individual arm penalties.** Derive left and right arm limitations from
  hand, wrist, forearm, elbow, upper arm and shoulder injuries. Tune punch
  strength, recovery, grip and blocking cost separately. Keep the healthy arm
  usable. Check stamina rejection, alternating hands, guard exhaustion and
  multiplayer prediction as the injured side heals.
- [ ] **Injury-dependent animations.** Blend a limp on the affected side and
  lower an injured arm at rest. Add guard-break feedback. Check transitions
  into crouching, crawling, punching and guarding, including remote playback.
  Keep the visual response consistent with the physical contacts.
- [ ] **Extended Health screen.** Show active movement and arm penalties,
  the affected side and estimated recovery times on F3. Account for sleep,
  bleeding, frozen time and disabled regeneration. Check overlapping wounds
  and narrow layouts in the HUD tests.
- [ ] **Additional medical gameplay.** Introduce supplies with distinct effects
  on pain, weakness or healing. Use server-validated inventory actions and
  stable wound IDs. Test duplicate requests, exhausted stacks, interrupted
  treatment and fully healed wounds. Keep bandages focused on bleeding.
