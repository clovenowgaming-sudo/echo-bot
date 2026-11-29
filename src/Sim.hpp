#pragma once

#include <Geode/Geode.hpp>
#include <optional>

// Small simulation layer on top of GD's own checkpoints: capture the whole level state,
// run single physics ticks, and jump back. Used by the Pathfinder and the trajectory preview.
namespace echo::sim {

    struct Snap {
        geode::Ref<CheckpointObject> cp;
        uint32_t tick = 0;   // owner-defined tick counter
        bool held = false;   // simulated button state at capture time
        explicit operator bool() const { return cp != nullptr; }
    };

    struct Applied {
        uint32_t frame = 0;
        uint32_t sub = 0;
        bool down = false;
    };

    // True only while a simulated tick is running (the hooks use this).
    bool running();
    // Desired button state for the tick being simulated.
    bool wanted();
    // Button state Echo believes the player has during a simulation.
    bool held();
    void setHeld(bool value);

    // Flags raised by the hooks during a tick.
    bool died();
    bool completed();
    void flagDied();
    void flagCompleted();
    void clearFlags();

    // Called by the processCommands hook when it pushed / released the button for the simulated tick.
    void noteApplied(uint32_t frame, uint32_t sub, bool down);
    std::optional<Applied> takeApplied();

    Snap capture(PlayLayer* pl, uint32_t tick);
    void restore(PlayLayer* pl, Snap const& snap);

    // Runs exactly one physics tick with the button held (want = true) or released.
    void tick(PlayLayer* pl, bool want);

    // Is the player alive and the level still running?
    bool playerAlive(PlayLayer* pl);

}
