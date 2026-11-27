// Poses and emotions (Docs/Design/87-poses-and-emotions.md): see RatwPose.h.
#include "RatwPose.h"

#include <algorithm>
#include <cmath>

namespace ratw::pose
{
const std::vector<std::string>& emotions()
{
    static const std::vector<std::string> all{"neutral", "happy",       "sad",  "angry", "scared",
                                              "dominant", "threatening", "hurt", "tired", "surprised"};
    return all;
}

bool validEmotion(const std::string& emotion)
{
    const auto& all = emotions();
    return std::find(all.begin(), all.end(), emotion) != all.end();
}

bool validGesture(const std::string& gesture) { return gesture == "playful" || gesture == "roll"; }

const char* gait(int pace)
{
    return pace >= 10 ? "sprinting" : pace >= 7 ? "running" : pace >= 4 ? "jogging" : "walking";
}

bool moving(const Entity& e, double time)
{
    return std::abs(e.velocity.x) + std::abs(e.velocity.y) > .001 || std::abs(e.input.x) + std::abs(e.input.y) > .001 ||
           !e.path.empty() || (e.clientWalks && e.clientMovedAt >= 0 && time - e.clientMovedAt < MovingSeconds);
}

int movingPace(const Entity& e)
{
    const int pace = effectivePace(e);
    return e.hurt >= 75 ? std::min(pace, 8) : pace;
}

bool gestureHolds(const Entity& e, double time)
{
    return validGesture(e.gesture) && time < e.gestureUntil && e.posture == "standing" && !moving(e, time) &&
           std::hypot(e.position.x - e.gestureAt.x, e.position.y - e.gestureAt.y) < .05 && !e.dead && e.downedLeft <= 0;
}

std::string of(const Entity& e, bool asleep, double time)
{
    if (e.dead || e.downedLeft > 0)
        return "knocked_out";
    // Rising: shown as what it rises to.
    const std::string& posture = e.posture == "rising" && !e.postureTarget.empty() ? e.postureTarget : e.posture;
    if (posture == "lying")
        return asleep && !moving(e, time) ? "sleeping" : "lying";
    if (posture == "sitting")
        return "sitting";
    if (posture == "crouching")
        return "stalking";
    if (moving(e, time))
        return gait(movingPace(e));
    if (gestureHolds(e, time))
        return e.gesture;
    return "standing";
}
} // namespace ratw::pose
