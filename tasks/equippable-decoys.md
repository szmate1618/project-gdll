# Equippable noise decoys

- [ ] Add a wind-up alarm clock and a toy monkey that claps metal cymbals.
  Players can pick up, equip, activate and place each item. Give the clock a
  delayed ring and the monkey a short series of cymbal crashes.
- [ ] Emit sound from the item's world position through the existing
  [noise and hearing system](../src/noise.hpp). Let nearby zombies react
  through normal hearing and pursuit rules in any game mode.
- [ ] Test that the sound follows the item, stops when it winds down and
  attracts only zombies that can hear it. Check that the host and clients
  agree on the item's location and activation.
