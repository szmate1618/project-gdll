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
- [x] **Repeated strikes at a wound.** Use the intact, animated head and
  torso for all melee weapons. Keep visible wounds and projectile collision
  unchanged.

## Future internal damage colliders

- [ ] Fit small colliders to the brain, upper torso, lower torso and pelvis
  of each zombie model. Attach them to the animated skeleton. Use them for
  damage checks independently of the loose pieces inside a wound.
- [ ] Reward [melee strikes](../src/zombie_melee_query.cpp) and
  [firearm hits](../src/zombie_shot_query.cpp) that reach an internal target
  through an [existing opening](../src/zombie_wounds.cpp). The hit that
  opens the wound deals ordinary damage. Apply one multiplier per hit.
  Playtest 3× base damage for the brain, 1.5× for either torso region and
  1.25× for the pelvis.
- [ ] Preserve clear paths through the body. Check the actual attack angle
  and reach. A bullet passing through aligned openings without hitting
  tissue should continue to the next target. A blade passing through empty
  space should deal no damage. Test the same opening from an angle where
  the weapon catches the rim or reaches intact tissue.
- [ ] Explore giving each internal structure its own durability. Once
  destroyed, it should stop blocking attacks while nearby structures
  remain vulnerable.

## Playtest

Start with a fresh zombie and the hunting knife at about 80 cm. Keep the
crosshair on the chest and compare a horizontal cut, an upward cut and a
thrust. Repeat during a swipe and recovery. Check that the player can tell
which body part stopped the weapon and whether the zombie took damage.
Test repeated strikes separately so an existing wound doesn't skew the
comparison. Check whether a blade stopping at a visible hole feels acceptable
in exchange for consistent follow-up hits.
