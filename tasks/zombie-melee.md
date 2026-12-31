# Zombie melee and arm interception

Keep the [first solid contact](../docs/CRAFTED_SWINGS.md#blade-contacts)
rule. An arm in the blade's path should stop a swing even when the crosshair
is on the chest. Reward players who change direction, step to one side or
wait for an opening.

- [ ] **Arm displacement.** Let a strong impact knock the struck arm aside
  long enough for a follow-up attack. A graze should leave the arm in place.
  The opening should follow the arm's visible movement.
- [ ] **Injuries to individual arms.** Repeated damage should weaken attacks
  from that side. A disabled arm should hang limp and stop initiating swipes.
  Keep the other arm usable.
- [ ] **Attack timing.** Make the windup, reach and recovery easy to read.
  Give each swipe a predictable moment when the arm exposes the torso or
  neck. Let players learn the timing from the animation.
- [ ] **Hit feedback.** Show where the weapon stopped and distinguish an arm
  hit, torso hit, skull hit and joint strike. Make a harmless contact feel
  different from a damaging blow.
- [ ] **Anatomical Knowledge.** Use the [proposed joint highlights](anatomical-knowledge.md)
  to help eligible characters spot exposed targets. Leave aiming and timing
  to the player.
- [ ] **Surviving arm loss.** Let a zombie survive losing an arm if it has
  health remaining. Remove the missing limb's ability to block or strike.
  The zombie can still attack with its remaining arm, leaving the injured
  side exposed. Keep decapitation lethal.
- [ ] **Repeated strikes at a wound.** Investigate how [melee contact](../src/zombie_melee_query.cpp)
  should work inside an [open wound](../src/zombie_wounds.cpp). A well-aimed
  follow-up that reaches tissue should still deal damage. Preserve visible
  holes and the ability for shots to pass through clear openings.

## Playtest

Start with a fresh zombie and the hunting knife at about 80 cm. Keep the
crosshair on the chest and compare a horizontal cut, an upward cut and a
thrust. Repeat during a swipe and recovery. Check that the player can tell
which body part stopped the weapon and whether the zombie took damage.
Test repeated strikes separately so an existing wound doesn't skew the
comparison.
