# Realistic reloads

- [ ] Load the pump shotgun one shell at a time. Let the player interrupt
  the reload to fire. Each completed insertion moves one shell from reserve
  into the shotgun. An interrupted insertion costs nothing.
- [ ] Consider two reloads for weapons with detachable magazines. Tap **R**
  to keep the magazine and its remaining rounds. Double-tap **R** to reload
  faster by dropping the magazine with any rounds still in it.

The [current reload system](../src/weapon_reload.hpp) transfers rounds from
a reserve stack when a single timer finishes. Check ammo counts after partial
reloads, interruptions and magazine drops in standalone and multiplayer.
Make sure a double-tap starts only one reload.
