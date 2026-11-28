#pragma once

#include <Geode/Geode.hpp>

namespace echo::visuals {

    // Records the player hitbox once per rendered frame and draws the fading trail.
    // Call from PlayLayer::postUpdate (not while a simulated tick runs).
    void updateTrail(PlayLayer* pl);

    // Predicts the next ticks with and without holding the button and draws both paths.
    // Call once per frame from the scheduler hook (outside of any game update).
    void updateTrajectory(PlayLayer* pl);

    // Removes everything drawn.
    void clearAll();

}
