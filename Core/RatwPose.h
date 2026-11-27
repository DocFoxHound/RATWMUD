#pragma once
// Poses and emotions (Docs/Design/87-poses-and-emotions.md): what a wolf is doing, as the GUI paints it (standing,
// walking... knocked out), and the emotion its player chose. Shown in the status panel, on cards, In Sight and the
// dialogue window, never on the map's token. Pure rules on an Entity; the game sends `pose` and `emotion` with every
// wolf in a snapshot.
#include "RatwWorld.h"

#include <string>
#include <vector>

namespace ratw::pose
{
// The emotions a player may choose, "neutral" first (kept as "" on the Entity).
const std::vector<std::string>& emotions();
bool validEmotion(const std::string& emotion);
// The brief poses (`/playful`, `/rollover`) and how long they last, in world seconds.
bool validGesture(const std::string& gesture);
constexpr double GestureSeconds = 6.0;

// The gait for a pace the wolf really moves at (doc 87, owner's rule): walking 0-3, jogging 4-6, running 7-9,
// sprinting only at 10.
const char* gait(int pace);
// Whether it is moving: as the wire's `moving` says it, or, walked by its own page (doc 31), a pose that moved it in
// the last MovingSeconds (its velocity lasts only until the next tick, and snapshots come between).
constexpr double MovingSeconds = .35;
bool moving(const Entity& e, double time);
// The pace its legs really make: effectivePace, at most 8 limping badly (paceSpeed's rule).
int movingPace(const Entity& e);
// Whether a gesture still holds: standing, still, where it began, before its end.
bool gestureHolds(const Entity& e, double time);
// What it is doing: "knocked_out", "sleeping", "lying", "sitting", "stalking", "sprinting", "running", "jogging",
// "walking", "playful", "roll" or "standing". `asleep`: lying asleep (a player in a bed, a resident at its sleep: the
// game knows which).
std::string of(const Entity& e, bool asleep, double time);
} // namespace ratw::pose
