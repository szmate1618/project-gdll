# Player injury follow-ups

The [health and treatment guide](../docs/VIEWER.md#hud) describes the current
rules. The viewer and server share [contact locations](../src/player_hit_location.cpp),
[guard redirection](../src/player_fighting.hpp) and [injury profiles](../src/player_injury_profile.hpp).

- [x] **Injury causes and recovery.** [Wound types](../docs/VIEWER.md#injury-types-and-recovery)
  distinguish direct hits, grazes, bites, bird dives, blocks and hard landings.
  See [contact tests](../tests/test_player_hit_location.cpp), [landing tests](../tests/test_player_injury_movement.cpp)
  and [server damage and treatment tests](../multiplayer/tests/test_zombie_attacks.cpp).
- [x] **Individual arm penalties.** [Arm injuries](../src/player_injury_arms.hpp)
  affect punch strength, recovery, grip and blocking cost on each side.
  See the [tuning and healing rules](../docs/VIEWER.md#arm-injuries),
  [arm tests](../tests/test_player_injury_arms.cpp), [grip tests](../tests/test_object_interaction.cpp)
  and [multiplayer prediction tests](../multiplayer/tests/test_melee.cpp).
- [x] **Injury-dependent animations.** [Limping, lowered arms and guard breaks](../docs/VIEWER.md#injury-animations)
  follow healing and play back remotely. See the [terrain and gait tests](../tests/test_player_adaptation.cpp),
  [stance transitions](../tests/test_player_locomotion.cpp) and
  [first-person and remote pose tests](../multiplayer/tests/test_remote_locomotion.cpp).
- [x] **Extended Health screen.** [F3](../src/gui/health_view.cpp) supports
  wound selection, [active penalties and recovery estimates](../src/gui/health_details.cpp).
  [HUD tests](../tests/test_hud.cpp) cover overlapping wounds, treatment,
  live healing and compact layouts.
- [x] **Additional medical gameplay.** [Medical supplies](../src/player_medical.hpp)
  treat bleeding, pain and limb weakness or speed wound recovery. See
  [inventory tests](../tests/test_player_medical.cpp), [healing tests](../tests/test_player_health.cpp)
  and [authoritative treatment tests](../multiplayer/tests/test_multiplayer.cpp).
- [ ] **Head protection from zombie attacks in the fetal position.** For the
  first player ragdoll version, keep the [capsule and prone box hit checks](../src/zombie_melee_attack.cpp)
  and guard rules unchanged. Holding X alone gives no extra protection.
  Later, resolve strikes against the first body part they reach. Cover both
  a forearm shielding the head and a strike from another angle reaching the
  exposed head in the [swipe tests](../tests/test_zombie_melee_attack.cpp)
  and [server damage tests](../multiplayer/tests/test_zombie_attacks.cpp).
