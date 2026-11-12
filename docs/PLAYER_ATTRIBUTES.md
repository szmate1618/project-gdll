# Player attributes and eyesight

`src/player_attributes.hpp` defines `PlayerAttributes`. Upper-body muscle mass,
lower-body muscle mass, and eyesight default to `1.0`. Muscle mass clamps finite
values to `0.5–2.0`; eyesight clamps to `0.25–2.0`. All attributes reject nonfinite
inputs. `PlayerVitals::attributes()` owns the player's attributes in standalone
play and on the multiplayer server.

Each muscle-mass attribute independently changes stamina capacity: `+0.25` at
`0.5`, zero at `1.0`, and `−0.25` at `2.0`, with linear interpolation on each side
of `1.0`. Add the two bonuses to the baseline capacity of `1.0`, then apply the
existing strain capacity multiplier. Both masses at `0.5` allow `1.5` stamina;
both at `2.0` allow `0.5`. Drain, regeneration rates, and the absolute low-stamina
movement thresholds stay unchanged. Attribute changes clamp excess stamina but
do not refill it. The HUD percentage can exceed 100%; its bar fills at 100%.

Lower-body muscle mass also scales movement:

| Lower-body muscle mass | Jump height | All directional/stance speed caps | Acceleration and braking |
| --- | --- | --- | --- |
| 0.5 | 75% | 87.5% | 50% |
| 1.0 | 100% | 100% | 100% |
| 2.0 | 150% | 125% | 200% |

Jump height and speed interpolate linearly across the range; acceleration and
braking are proportional to mass, including swing braking. Jump launch velocity
uses the square root of the height multiplier. Upper-body muscle mass does not
change movement or jumping. The controller checkpoints attributes for replay,
including rest, sleep, vehicle seats, and camera mode changes.

Eyesight changes zombie, undead dog, and bird rendering. It does not change AI,
collision, damage, or weapon accuracy. The shared policy is in
`src/player_eyesight.hpp`:

| Eyesight | Base saturation multiplier | Fully opaque through | Invisible at and beyond |
| --- | --- | --- | --- |
| 0.25 | 0.25 | 25 m | 50 m |
| 0.5 | 0.5 | 50 m | 100 m |
| 1.0 | 1.0 | 100 m | 200 m |
| 2.0 | 2.0 | 100 m | 200 m |

Above `1.0`, range stays fixed while saturation increases and fog weakens.
Below `1.0`, both distance limits scale proportionally. Between the two limits,
opacity is linear:
`clamp((invisibleDistance - distance) / (invisibleDistance - opaqueDistance), 0, 1)`.
Distance is from the camera to the actor root, so an entire actor fades together.
Saturation scales the linear-light color's difference from its luminance.

When the player's eyesight is above `1.0`, zombie saturation instead rises
linearly from `1.0` at 0 m to `2.0` at 50 m, then to `4.0` at 200 m, and stays
capped at `4.0` beyond that. The curve uses physical camera-to-root distance,
including through scopes. Dogs and birds retain the base eyesight saturation
multiplier. The 100/200 m opacity fade and the range cap above eyesight `1.0` are
unchanged.

Fog contributes its normal amount at eyesight `1.0` and below. Above `1.0`,
its color contribution to zombies, dogs, and birds decreases linearly: `75%`
at `1.5`, and `50%` at `2.0`. This scales the final fog blend, rather than its
physical density, and applies to both distance haze and the ground-fog layer.
Scenery retains the full scene fog. The factor is independent of scope zoom.
Birds now receive the scene's fog, including day/night color and enabled layers,
in both standalone and multiplayer play; asset previews can omit atmosphere.

## Scopes

The scope changes optical magnification, leaving the attributes and saturation
unchanged. Both distance limits multiply by the projection's vertical scale
divided by `sqrt(3)`, the normal 60-degree vertical field of view's scale.

- The 10-degree view provides about 6.6x magnification. At eyesight `1.0`, actors
  stay opaque through about 660 m and disappear at about 1,320 m. At `0.5`, those
  limits are about 330 m and 660 m.
- The 1-degree view provides about 66x magnification. The camera's existing
  10 km far clip still limits the visible scene.

Zombie and dog LOD/range selection and bird screen-size LOD use the same actual
camera projection. Multiplayer interest uses the authoritative unscoped eyesight
limit and the reported camera field of view; scoped dogs are no longer restricted
by their old fixed replication radius. Nearby threats and existing interest
margins remain available for simulation and timely playback.

## Rendering and ownership

`Renderer::setPlayerAttributes()` affects zombies and dogs, and
`BirdRenderer::setPlayerAttributes()` affects birds. The application supplies the
current local player's attributes each frame. Bare renderers without attributes
retain raw diagnostic rendering; `clearPlayerAttributes()` restores that state.
Standalone `--zombie-view` also retains its raw overview unless `--eyesight` is
specified explicitly.

Opaque scenery is drawn before fading actors. Actor batches remain instanced,
with depth testing and depth writes enabled. There is no alpha sorting, so
overlapping translucent surfaces retain order artifacts. Fully invisible actors
are culled or discarded before they can write depth. World shadow casting remains
independent of camera visibility.

Multiplayer snapshots carry all three attributes in protocol **76**. The server
owns the values; clients use their authoritative local player snapshot for all
three renderers and movement prediction. Client and server builds must use the
same protocol version.
Attributes are session state; no character editor or persistent attribute saves
are introduced by this change.

## Checks and standalone preview

```bash
./build/godollo_viewer output/godollo.glb --fps --eyesight 0.5
ctest --test-dir build -R 'viewer_(player_attributes|player_eyesight|actor_eyesight|bird_eyesight_renderer)' --output-on-failure
```

The focused tests cover bounds, defaults, linear fades, saturation, fog
attenuation, scope scaling, actor root boundaries, invisible-depth protection,
foreground occlusion, batching,
GL state, and both camera depth conventions. Multiplayer tests cover attribute
roundtrips, invalid wire values, authoritative ownership, scoped dog interest,
and version-dependent scene fingerprints.

The integrated change passed ten focused CTest checks, including the existing
zombie renderer and presentation regressions. The viewer, graphical client, and
dedicated server build successfully. The standard raw 100,000-zombie rendering
control still submits all 100,000 actors in ten camera draws; its raw CSVs and
metadata are under `build/benchmarks/player-eyesight-2026-11-12/standard-100k/`.
That control does not enable player eyesight and is not an eyesight performance
measurement. Real-asset normal/scoped captures are under
`build/eyesight-check/captures/`, including `comparison.png`.
