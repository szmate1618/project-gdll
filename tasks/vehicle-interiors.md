# Interactive interiors for every vehicle

- [ ] Extend the [kei truck's interior contacts](../src/vehicle_cabin.cpp)
  to every vehicle, including empty parked cars. Make the interior available
  before an incoming object or hand reaches an opening, even when nobody
  has entered the car.
- [ ] Match the physical openings to the doors, partially lowered windows
  and broken glass. A closed door or intact pane should block a physical
  throw or grab. Keep the existing ground inventory grid usable.
- [ ] Let players throw objects through an open window, reach in from
  outside, grab an object on a seat or the floor and pull it back out.
  Check clearance along the object's full path, including the window sill.
- [ ] Test these interactions with the engine off and on, after driving,
  and after a campaign reload. Check the host and a remote player's view
  of the same item. Measure the cost in a large parked fleet and in traffic.
- [ ] Consider saving [partial window damage](../docs/VIEWER.md#attacks-on-occupied-vehicles)
  per vehicle and pane in campaign checkpoints. Today only broken panes
  persist. After restoring a checkpoint with two hits on one window, a
  third hit from any zombie would break that window.
