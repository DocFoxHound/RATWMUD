// Poses and emotions (Docs/Design/87-poses-and-emotions.md): what a wolf is doing (the server's `pose`, the own wolf's
// gait from its own movement and pace) and the emotion its player chose (`emotion`), and which painting shows them:
// tools/doll_prep.py --poses packs each pose and expression (ui/wolfPoses.generated.ts). Shown in the GUI only (the
// status panel, cards, In Sight, the dialogue window), never on the map's W.
import {bool, boundedNum, num, str, type Json} from './json.ts';

export const Emotions = ['neutral', 'happy', 'sad', 'angry', 'scared', 'dominant', 'threatening', 'hurt', 'tired', 'surprised'] as const;
export type Emotion = typeof Emotions[number];

export const Poses = ['standing', 'walking', 'jogging', 'running', 'sprinting', 'stalking', 'sitting', 'lying', 'sleeping', 'knocked_out',
    'playful', 'roll'] as const;
export type Pose = typeof Poses[number];

export const EmotionWords: Record<Emotion, string> = {
    neutral: 'Neutral', happy: 'Happy', sad: 'Sad', angry: 'Angry', scared: 'Scared', dominant: 'Dominant', threatening: 'Threatening',
    hurt: 'Hurt', tired: 'Tired', surprised: 'Surprised',
};

export const PoseWords: Record<Pose, string> = {
    standing: 'Standing', walking: 'Walking', jogging: 'Jogging', running: 'Running', sprinting: 'Sprinting', stalking: 'Sneaking',
    sitting: 'Sitting', lying: 'Lying down', sleeping: 'Sleeping', knocked_out: 'Knocked out', playful: 'Play-bowing', roll: 'Rolling over',
};

export const isEmotion = (v: unknown): v is Emotion => typeof v === 'string' && (Emotions as readonly string[]).includes(v);
export const isPose = (v: unknown): v is Pose => typeof v === 'string' && (Poses as readonly string[]).includes(v);
/** A wolf's emotion as sent (left out: neutral). */
export const readEmotion = (e: Json | null | undefined): Emotion => { const v = str(e, 'emotion'); return isEmotion(v) ? v : 'neutral'; };
/** A wolf's pose as sent (left out, or one this page doesn't know: standing). */
export const readPose = (e: Json | null | undefined): Pose => { const v = str(e, 'pose'); return isPose(v) ? v : 'standing'; };

/** The gait for the pace the wolf really moves at (the owner's rule): walking 0-3, jogging 4-6, running 7-9, sprinting 10. */
export function gaitOf(pace: number): Pose {
    return pace >= 10 ? 'sprinting' : pace >= 7 ? 'running' : pace >= 4 ? 'jogging' : 'walking';
}
const Gaits: readonly Pose[] = ['walking', 'jogging', 'running', 'sprinting'];
const Upright: readonly Pose[] = ['standing', ...Gaits, 'playful', 'roll'];

/**
 * The own wolf's pose for the panel: the server's, except that standing up its own movement and pace say at once
 * whether it stands or which gait it is in (the wheel turns the picture without waiting for a snapshot).
 * `pace`: the pace shown (a fresh request, else the server's); `moving`: the page's own wolf is moving.
 */
export function ownPose(self: Json | null | undefined, moving: boolean, pace: number): Pose {
    const sent = readPose(self);
    if (!Upright.includes(sent)) return sent;
    if (!moving) return Gaits.includes(sent) ? 'standing' : sent;
    // The pace its legs make: exhausted is a walk; the server's effective pace (posture, load) caps a request; a bad
    // limp (health 25 or less) has no sprint.
    const asked = Math.trunc(boundedNum(self, 'pace', 0, 10, pace)), effective = Math.trunc(boundedNum(self, 'effectivePace', 0, 10, asked));
    const cap = effective < asked ? effective : 10;          // (A heavy load: what it allows.)
    let real = bool(self, 'exhausted') ? 0 : Math.min(pace, cap);
    if (num(self, 'health', 100) <= 25) real = Math.min(real, 8);
    return gaitOf(real);
}

// What the art has (Data/Wolves/assets/manifest.json): nine expressions standing, sitting and lying; angry and scared
// in the four gaits; none in the rest.
const StillArt: Record<Emotion, string> = {
    neutral: '', happy: 'happy', sad: 'sad', angry: 'angry', scared: 'angry_scared', dominant: 'angry_dominant',
    threatening: 'threatening', hurt: 'hurt', tired: 'tired', surprised: 'surprised',
};
const GaitArt: Partial<Record<Emotion, string>> = {angry: 'angry', scared: 'scared', dominant: 'angry', threatening: 'angry'};

/** The painting for a pose and an emotion (doc 87's table): "<pose>-<expression>", or the pose's own ("<pose>") where
 *  the art has no expression for it. `has`: whether a doll has that painting (a doll missing one falls back too). */
export function artKey(pose: Pose, emotion: Emotion, has: (key: string) => boolean = () => true): string {
    const expression = pose === 'standing' || pose === 'sitting' || pose === 'lying' ? StillArt[emotion]
        : Gaits.includes(pose) ? GaitArt[emotion] ?? '' : '';
    const key = expression ? `${pose}-${expression}` : pose;
    return has(key) ? key : pose;
}

/** "Running · Angry": what it is doing and the emotion chosen (always the player's, even where the picture can't
 *  show it). A dead wolf is dead, not knocked out. */
export function poseCaption(pose: Pose, emotion: Emotion, dead = false): string {
    return `${dead ? 'Dead' : PoseWords[pose]} · ${EmotionWords[emotion]}`;
}
