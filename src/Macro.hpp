#pragma once

#include <Geode/Geode.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace echo {

    // One recorded button event. `frame` is the physics tick (Geometry Dash 2.2
    // runs physics at a fixed 240 ticks per second) on which the event happened and
    // `sub` is the index of the processCommands call inside that tick, so a replay
    // can fire the input in exactly the same slice the player produced it in.
    struct Input {
        uint32_t frame = 0;
        uint32_t sub = 0;
        int button = 1;        // 1 = jump, 2 = left, 3 = right (platformer)
        bool down = false;
        bool player2 = false;
        float frac = 0.f;      // sub-tick offset (0..1 of a tick); only used by the window counter
    };

    class Macro {
    public:
        std::string name;
        float fps = 240.f;     // always 240 for macros recorded by this mod
        std::vector<Input> inputs;

        void clear();

        // Removes every input recorded on `frame` or later.
        void truncateFrom(uint32_t frame);

        // Index of the first input whose frame is >= `frame`.
        size_t indexAtOrAfter(uint32_t frame) const;

        // Native format (.echo) - plain text, one input per line ("echo3").
        geode::Result<> save(std::string const& path) const;

        // Loads the native .echo format (echo2 / echo3), the legacy Echo / plain text format
        // ("<fps>\n<frame> <down> <p2>" per line) and Mega Hack style JSON.
        // Imported frames are converted to the 240 TPS grid of Geometry Dash 2.2.
        static geode::Result<Macro> load(std::string const& path);
    };

    // <save dir>/macros
    std::string macroDir();

    // File names (not full paths) of every loadable macro in macroDir().
    std::vector<std::string> listMacros();

    std::string sanitizeName(std::string name);

}
