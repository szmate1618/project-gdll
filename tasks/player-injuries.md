# Player injury follow-ups

The [health and treatment guide](../docs/VIEWER.md#hud) describes the current
rules. The viewer and server share [contact locations](../src/player_hit_location.cpp),
[guard redirection](../src/player_fighting.hpp) and [wound scores](../src/player_vitals.hpp).

- [x] **Individual arm penalties.** [Arm injuries](../src/player_injury_arms.hpp)
  affect punch strength, recovery, grip and blocking cost on each side.
  See the [tuning and healing rules](../docs/VIEWER.md#arm-injuries),
  [arm tests](../tests/test_player_injury_arms.cpp), [grip tests](../tests/test_object_interaction.cpp)
  and [multiplayer prediction tests](../multiplayer/tests/test_melee.cpp).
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
