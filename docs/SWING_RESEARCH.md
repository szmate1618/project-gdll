# Research on human swing speed

Research reviewed on 2026-11-11 to assess the reference sword's speed and the
mass-dependent [crafted swing model](CRAFTED_SWINGS.md). This record proposes
calibration choices; it does not change gameplay settings. The
[swing experiments](CRAFTED_SWING_EXPERIMENTS.md) keep the numerical gameplay
comparisons separately.

## Direct sword evidence

**Merkert (2019), _A Biomechanical Analysis of Technique Training and Freefight
in Historical European Martial Arts_**, University of Bielefeld master's thesis:
[primary PDF](https://noah.nrw/ubbihs/download/pdf/5139823),
[repository record](https://noah.nrw/ubbihs/content/titleinfo/5139823).
Nine male HEMA practitioners used a 1.9 kg longsword (1.27 m overall, 0.95 m
blade), with a 1.04 m hand-to-tip lever. Across training techniques, mean peak
speed was 11.13 m/s; the fastest technique averaged 14.09 +/- 1.80 m/s.
These are means of peaks, not whole-cut average speeds.

The cooperative training task did not establish maximum effort. Velocities
were reconstructed from segment rotations and lengths, omitting root
translation. Contact-related noise and an unvalidated impact instant prevent
equating peak and impact speed. See PDF pp. 51, 55, 64 and 82 for method,
geometry, results and limitations (printed pp. 33, 37, 46 and 64).
This heavier sword and training task do not establish a human speed cap for
our 1.25 kg reference sword.

**Uneda, Nakade and Ishikawa (2015), _Scientific Investigation of the hi of
Japanese Sword_**, JSPE spring meeting:
[primary paper](https://www.jstage.jst.go.jp/article/pscjspe/2015S/0/2015S_199/_pdf/-char/en).
Section 4.2 reports a rough video analysis of an expert's downward sword swing
at approximately 20 m/s. That estimate motivated a 20 m/s wind-tunnel condition
for studying blade sound and drag. The short report does not establish the
measured point, participant distribution or a maximum-speed protocol. Its
wind-tunnel results are not proof of a normative human speed limit.

**Foletti et al. (2022), _Development of a Measurement System for the Evaluation
of Kinematics and Impact Forces in Historical Fencing Combat_**:
[primary paper and repository record](https://iris.unibs.it/handle/11379/561155).
The authors instrumented sword replicas and athletes to measure blade forces
and reconstruct arm motion. The report contains no numerical sword velocities
with which to calibrate our speed anchor.

## Related implement studies

These studies support the importance of inertia and show plausible human
implement speeds. They do not directly measure an untrained person swinging
our sword.

| Primary source | Task and measurement | Finding relevant to calibration |
| --- | --- | --- |
| [Muggenthaler et al. (2018), _Influence of striking technique on maximum striking velocities_](https://pubmed.ncbi.nlm.nih.gov/29546494/) | Fifty volunteers struck downward with a 1 kg, 65 cm steel rod. Motion capture measured maximum striking velocity. | Mean individual maxima for women/men were 17.2/23.9 m/s one-handed and 18.3/24.2 m/s two-handed. The technique differences were not statistically significant in this setup. The volunteer sample is not an established untrained-sword population. |
| [Koenig et al. (2004), _The influence of moment of inertia on baseball/softball bat swing speed_](https://people.stfx.ca/smackenz/courses/directedstudy/articles/koenig%202004%20the%20influence%20of%20moment%20of%20inertia%20on%20baseball%20and%20softball%20bat%20swing%20speed.pdf) | Experienced collegiate players; one experiment measured local speed about 15 cm inward from the bat tip. | Production bats of 0.798–0.901 kg averaged 25.0–27.1 m/s. With almost constant 0.84 kg mass, shifting mass outward reduced speed from 27.6 to 22.4 m/s. The paper's body-axis inertia is not our grip-axis inertia. |
| [Smith, Broker and Nathan (2003), _A Study of Softball Player Swing Speed_](https://baseball.physics.illinois.edu/SwingSpeed.pdf) | Practiced amateur slowpitch hitters; 0.695–0.879 kg bats. Video-derived speed was evaluated 6 inches inward from the end. | The two skill groups averaged 81 and 89 mph, approximately 36.2 and 39.8 m/s. Slowpitch preparation, whole-body technique, measurement location and differences between video and light-trap measurements matter. These results rule out calling 36 m/s impossible for every human-swung implement. |
| [Cross and Bower (2006), _Effects of swing-weight on swing speed and racket power_](https://pubmed.ncbi.nlm.nih.gov/16368611/) | Four men swung 0.208–0.562 kg rods with restricted one-arm movement; reported linear velocity was evaluated 60 cm from the handle. | Over the higher tested handle-axis inertias, speed varied approximately as inertia to the power −0.27. This supports using mass distribution, but neither fixes an absolute sword speed nor establishes a universal exponent. Our sword's grip inertia is outside their tested rod range. |

## Comparing these measurements with the game

At a point on a rigid implement,

```text
v_point = v_grip + angularVelocity × (point - grip)
```

The fixed-grip game animation supplies the rotational term; player locomotion
is added separately for collision damage. It omits the hand translation caused
by the arm and torso during a real stationary person's swing. Merkert includes
motion of the body segments relative to the root, whereas bat measurements can
include complete world-space movement. Matching their point speeds by changing
our angular-speed anchor would absorb omitted movement into that anchor.

Compare the same point on the implement and the same phase of the movement.
Peak speed, speed at impact, average cut speed and duration of a whole technique
are distinct quantities. Merkert's technique durations can include several
movement phases; they cannot replace the game's 0.26-second active cut duration
directly.

Compare grip-axis inertia as well as mass and length. Balance and grip position
change inertia substantially. A lighter bat can have similar grip inertia to a
heavier sword; bat mass alone does not justify a speed conversion. No source
above establishes a population-wide maximum for healthy untrained sword users,
or a universal trained upper bound.

## Provisional calibration recommendation

The current reference sword is 1.25 kg, with a 1.04 m grip-to-tip lever. Its
130-degree cut in 0.26 seconds gives approximately 9.076 m/s at the tip. Scaling
angular speed by two gives 18.151 m/s; scaling by four gives 36.303 m/s.

For a healthy game character's maximum committed blow, **18–20 m/s at the sword
tip is a provisional design choice**, with **2× current speed, approximately
18.15 m/s, preferred as a first calibration**. This is an inference from the
combined sword and related-implement evidence, not a measured untrained-sword
norm. An eventual trained-character range also needs matched sword measurements;
the bat results do not establish it.

The 4× setting is unsupported as the default for this sword and character. It
has not been proved physically impossible. Neither the proposed 2× setting nor
any research-derived retuning is enabled by this document.
