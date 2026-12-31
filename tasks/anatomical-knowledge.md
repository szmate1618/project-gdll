# Anatomical Knowledge

- [ ] Give selected player characters the **Anatomical Knowledge** attribute.
  Show them the [severable joint colliders](../assets/zombies/README.md#joint-hits-and-prepared-severed-meshes)
  on visible zombies so they can aim for a killing shot. Match each highlight
  to the position and size of the joint used for [shot detection](../src/zombie_shot_query.cpp)
  as the zombie moves.
- [ ] Let players see [melee openings](zombie-melee.md) as the arms move.
  Hide the covered portion of a joint behind an intervening limb or obstacle.
  The attribute should only affect what the player sees.

## Proposed interaction with Eyesight

Let [Eyesight](../docs/PLAYER_ATTRIBUTES.md#eyesight) determine how far away a
character with Anatomical Knowledge can see the highlights. Poor eyesight would
reveal joints only on nearby zombies. Better eyesight would extend that range
to more distant visible zombies. Leave the distances open for playtesting.
