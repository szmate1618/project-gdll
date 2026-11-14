# Arena

Choose **Single Player → Arena → Futsal arena**, or **Host Game → Arena** for a
cooperative session with up to eight players. Join Game discovers the host's
arena automatically. The stadium is generated in memory; no town map or
navigation sidecar is needed. Command-line launches support `--arena` with
`--single-player`, `--host`, or the dedicated server.

The enclosed stadium has a 40 × 20 m court, 3 × 2 m clear goal openings, 8 cm
square posts and crossbars, and no nets. These dimensions follow the
[FIFA futsal fitness manual](https://www.fifatrainingcentre.com/media/native/community-area-document/resources/futsal/FIFA_Futsal_Fitness_Manual_EN.pdf)
and [FA's published futsal pitch law](https://www.thefa.com/football-rules-governance/lawsandrules/laws/futsal/law-1---the-pitch).
Ten rows of chairs rise along each touchline. A central ramp splits each stand
and reaches a narrow upper walkway. Tall glazed side windows admit daylight;
both end walls are solid, and the roof closes the hall.

Players start around the centre of one half with only the catalog's 2.8 kg
`reference_axe`, with its handle-butt grip already set and the physical tool equipped.
Left click and drag to chop. The first zombie starts in the centre of the other
half. Killing every living zombie starts the next wave: two, three, four, and
so on. Later groups form a separated cluster around the other half's centre.
In co-op the living team's average Z position selects the opposite half;
the halfway line selects the positive-Z half. Waves and counts belong to the
server, so late joins share the current wave. Corpses remain where they fell,
with their physical rigs and stable replication IDs preserved. Each wave uses
fresh slots from the session's 100,000-actor pool. A run can reach wave 446;
it finishes when another complete wave cannot fit without recycling corpses.

The HUD shows the current wave, remaining enemies, and personal best. Reaching
a wave while alive saves that number immediately, including when playing on a
remote host. Records are local to the selected character, under
`arena-records/<character filename>.json` beside its appearance directory.
The default character uses the same arrangement beside `character.json`;
`GD_CHARACTER_PROFILE` also redirects these records. Saves validate a temporary
file before replacing the previous record. A downed player earns no later
waves. The run ends when all participants are down or the actor pool is full;
use the mission menu to
leave and start another run.

Arena fixes the lighting at noon and disables ordinary populations, birds,
vehicles, starting supplies, inventory transactions, crafting, and sleeping.
The authoritative loadout stays on the axe. Protocol version 83 negotiates
Arena and transmits wave progress; all participants need compatible builds.
