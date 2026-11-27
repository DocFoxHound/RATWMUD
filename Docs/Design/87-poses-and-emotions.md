# 87. Poses and emotions

The owner's brief (2026-11-27): the wolves have new poses and expressions (`Data/Wolves/assets`, 12 poses and their
expressions for all six dolls). A player types `/angry` or `/neutral` and their wolf takes that stance; the place
that shows it is where the pace, stamina and health bars are. That panel shows what the wolf is doing now (standing,
walking, jogging, running, sprinting, sneaking, lying, sitting, sleeping, knocked out) and the emotion chosen, and
still shows stamina and health.

The owner's answers (binding):

- **Everyone sees** a wolf's pose and emotion, but **the map's W token never changes**: the game stays MUD-like and
  the pictures live in the GUI only: the status panel (the main thing), the wolf's portrait and card, In Sight and the
  dialogue window. In Sight and the dialogue window get a simple, correct use of the posed doll; faces, face
  expressions and face animations come later, from the owner.
- **Pace stays as it is** (the 0-10 steps, the mouse wheel, PgUp/PgDn). The panel only shows the gait for it while
  moving: standing when still, walking at pace 0-3, jogging 4-6, running 7-9, sprinting only at 10.
- **Emotions never change by themselves.** Only what the player typed is shown: no automatic hurt, tired or scared.

## The states

What the wolf is doing, worked out by the server from what it already knows (posture, moving, pace, downed, a bed),
in this order, the first that holds:

| State | When | Art pose |
|---|---|---|
| Knocked out | Dead, or downed (`downedLeft > 0`) | `knocked_out` |
| Sleeping | Lying, still, in a bed (a player); lying with the task "sleep" (a resident) | `sleeping` |
| Lying | Lying | `lying` |
| Sitting | Sitting | `sitting` |
| Sneaking | Crouching (still or moving) | `stalking` |
| Sprinting | Standing and moving at pace 10 | `sprinting` |
| Running | ... at pace 7-9 | `running` |
| Jogging | ... at pace 4-6 | `jogging` |
| Walking | ... at pace 0-3 | `walking` |
| Play-bow | Standing still, a few seconds after `/playful` | `playful` |
| Rolling over | Standing still, a few seconds after `/rollover` | `roll` |
| Standing | Standing still | `standing` |

The pace for the gait is the one the wolf really moves at (`effectivePace`: exhausted is a walk, a heavy load and a
bad limp slow it), so the panel never shows a sprint the wolf can't make. A wolf rising (the short `rising` posture)
shows the posture it rises to.

## The emotions and the commands

| Command | Emotion | Notes |
|---|---|---|
| `/neutral` | neutral | The default; clears the others |
| `/happy` | happy | |
| `/sad` | sad | |
| `/angry` | angry | |
| `/scared` | scared | |
| `/dominant` | dominant | |
| `/threatening` | threatening | |
| `/hurt` | hurt | Chosen, never automatic |
| `/tired` | tired | Chosen, never automatic |
| `/surprised` | surprised | |
| `/playful` | (a brief pose) | The play-bow while standing still, for a few seconds |
| `/rollover` | (a brief pose) | Rolling over while standing still, for a few seconds (`/roll` stays the storyteller's dice) |

They are slash commands run by the client (not read in the story), also on the ground's wheel under a **Mood** kind.
The emotion stays until the player picks another: through moving, sitting, sleeping, a fight, leaving and coming
back.

## Which picture: state x emotion

The art has expressions for `standing`, `sitting`, `lying` (nine each) and for `walking`, `jogging`, `running`,
`sprinting` (angry and scared). Everything else falls back to the neutral pose.

| Emotion | standing / sitting / lying | walking / jogging / running / sprinting | stalking, sleeping, knocked out, play-bow, roll |
|---|---|---|---|
| neutral | the pose | the pose | the pose |
| happy | `happy` | the pose | the pose |
| sad | `sad` | the pose | the pose |
| angry | `angry` | `angry` | the pose |
| scared | `angry_scared` | `scared` | the pose |
| dominant | `angry_dominant` | `angry` | the pose |
| threatening | `threatening` | `angry` | the pose |
| hurt | `hurt` | the pose | the pose |
| tired | `tired` | the pose | the pose |
| surprised | `surprised` | the pose | the pose |

("The pose" is the neutral painting of that pose.) The caption always says the chosen emotion ("Sleeping · Happy"),
since it is the player's, even where the picture can't show it.

## The wire

| Field | Where | Saved | Meaning |
|---|---|---|---|
| `emotion` | every entity in a snapshot (others' and `self`) | yes, with the character | The chosen emotion; left out when neutral |
| `pose` | every entity in a snapshot | no (worked out each time) | The state above: `standing`, `walking`, ... `knocked_out`, `playful`, `roll` |

The client sends `{"type": "emotion", "emotion": "angry"}` and `{"type": "gesture", "gesture": "playful" | "roll"}`.
The server checks the emotion against the list (anything else is refused and the saved one kept), and refuses a
gesture unless standing still, out of a fight and up. A gesture is not saved; it ends after its seconds or as soon as
the wolf moves or changes posture.

Others' pace is private; `pose` tells them only the gait. The own wolf's panel uses the client's own movement and
pace (so it turns at once with the wheel), and the server's `pose` for the rest.

## The status panel

| Part | What it shows |
|---|---|
| The wolf | One's own doll in its pose and emotion, in its own fur, on a small stage (every pose at one scale, paws on one ground line) |
| Caption | "Running · Angry" beside the name; the posture line, rest and the law as before |
| Pace strip | The 11 steps, clickable, with WALK / JOG / RUN / SPRINT under them, compact; the wheel and PgUp/PgDn as before |
| Health, stamina, mana | Thin bars under the wolf, always in view; a click opens one's status, as before |

## What others see

| Place | What |
|---|---|
| The map | The W token, unchanged |
| In Sight | Each wolf's posed doll in its pose and emotion, fitted to the thumbnail (was the shared face) |
| A card (closer look, own character sheet) | The profile is the posed doll |
| The dialogue window | The resident's or player's posed doll, standing or as they are, in their emotion (until faces arrive) |
| The fight's cards | Unchanged (the standing profile) |

## The art in the client

`python3 tools/doll_prep.py --poses` packs every pose and expression of the six dolls the way the standing doll is
packed (idx, wt, ink: fur.ts `paintDoll`, so the wolf's own fur recolours every pose exactly as the standing one),
halved to a 512 canvas, cropped to the wolf, the three planes stacked in one lossless WebP per picture
(`Client/src/assets/wolves/poses/<doll>/<pose>[-<expression>].webp`), and writes their rectangles to
`Client/src/ui/wolfPoses.generated.ts`. The client loads a picture only when it is first shown.

## Later

- Faces: face expressions and face animations for the dialogue window and In Sight (the owner uploads them).
- Damage overlays (`damage/<pose>/<region>.png`), clipped ears, docked tails, markings and wearables on the posed dolls.
- The fight's cards in pose (stalking, knocked out) and emotion.

## As built (2026-11-27, branch `r3-poses`)

**Server.** `Core/RatwPose.{h,cpp}`: the emotions, the gait for a pace, and `pose::of` (the state table above).
`Entity::emotion` ("" is neutral) is written by `wire::entity` when not neutral, so it is saved with the character
(checkpoint and database alike, through `persistEntity`) and sent with every wolf; `readEntity` reads an unknown one,
or "neutral", as neutral. `Entity::gesture`, `gestureUntil` and `gestureAt` (not saved) hold a brief pose: it counts only
standing, still and where it began, until its six seconds end. The snapshot adds `pose` to `self` and to every entity
(`Game::poseOf`: asleep is a player lying in a bed, a resident lying at its sleep). The messages are `emotion` and
`gesture` (`Game::chooseEmotion`, `Game::makeGesture`, in `RatwGameSocial.cpp`); only a refusal is answered ("There's no
such mood...", "Stand still first.", "Not in a fight."). A wolf its page walks (doc 31) has a velocity only until the
next tick, so snapshots rarely saw it move: `Entity::clientMovedAt` (when a client pose last moved it) counts it as
moving for 0.35 s, so others see its gait. Others are sent the gait only, never the pace. `Tests/pose_tests.cpp`
(`pose_behaviors`): the states and gaits, the wire, two players in the demo world (an emotion seen by another, refused
ones, sitting, a sprint, the brief poses), and an emotion kept across a save and restart.

**Art.** `tools/doll_prep.py --poses` (above): 282 paintings (47 a doll), 45.9 MB in all as lossless WebP (lossless
PNG was 70.6 MB), 6.0-8.6 MB a doll, 73-235 KB a painting (163 KB on average; a standing neutral about 119 KB). The
page fetches one only when it is first shown, so a session costs a few paintings: one's own wolf's poses as it does
things, and those of the wolves in sight. Unpacked, a painting is about 2 MB in memory; the twelve last used are kept.
Recolouring is the standing doll's own `paintDoll`, so the fur, eyes, zones and claws paint every pose alike
(checked on a sheet of ten poses in three ready coats). The Editor never imports `ui/posed.ts`, so it ships none.

**Client.** `game/poses.ts`: the emotions and poses, doc 87's table (`artKey`), the caption, and the own wolf's pose
(`ownPose`: the server's, but standing up the page's own movement and pace decide standing or which gait at once).
`ui/wolfPoses.generated.ts`: each painting's rectangle; `wolfPaint.ts` fetches, unpacks, paints and frames them
(`poseFrame`: 'stage' holds all of a doll's poses at one scale on one ground line, 'pose' all of one pose's
expressions); `ui/posed.ts` `drawPosed` picks the painting, falls back to the pose's neutral one while it loads, then
to the standing profile. The status panel (`ui/hud/hud.ts`): the name and "SPRINTING · ANGRY" over a 150-pixel stage
with the wolf in its own fur on a soft ground shadow (a click opens one's status, as the bars do); the posture line
only when it says more than the caption (rising, a rest, a state); health, stamina (its top speed's words moved to
the pointer, so the line no longer wraps) and mana; the pace strip, 10 px steps with WALK, JOG, RUN and SPRINT under
their own steps (0-3, 4-6, 7-9, 10), the wheel and PgUp/PgDn unchanged. In a fight the stage is 104 px. In Sight
draws each wolf posed (an uploaded portrait still first) with its emotion in the row's words and its caption on the
pointer; the character sheet and the closer look draw the posed profile, the caption under the size; the dialogue
window's face slot draws the posed doll on its paper. Slash commands and a **Mood** kind on the ground's wheel
(between Social and Senses): the ten emotions, Play-bow and Roll over (those two only standing still, out of a fight).
A chosen mood says so in a toast ("Your wolf looks angry."). `game/poses.test.ts`.

**Checked** in Chromium on a scratch Ridgemere 3 server (two dev-identity wolves): every state above on the panel,
another wolf's view of the sprint, run, jog, walk and sneak, In Sight, the character sheet, the Mood ring and the
dialogue window.

**For the owner.**

- Two paintings have a stray rectangle in the source art itself (visible in the zip, not made by the packing):
  `female-large/expressions/lying/angry_dominant.zip` (a pale square on the belly) and
  `female-small/poses/knocked_out.zip` (squares along the back). Re-packing after a fix is one command.
- The fight's cards still show the standing profile; In Sight's thumbnails are small for a running wolf (faces will
  suit them better).
- "Dead" and "knocked out" share the knocked-out painting; the caption says which.
