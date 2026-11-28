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
    };

    // A press and the release that ends it. `release` is Click::kNone when the button is never let go.
    struct Click {
        static constexpr size_t kNone = SIZE_MAX;
        size_t press = 0;
        size_t release = kNone;
    };

    class Macro {
    public:
        std::string name;
        float fps = 240.f;     // always 240 for macros recorded by this mod
        std::vector<Input> inputs;

        void clear();

        // ---- click editing (used by the editor) ----
        // Pairs presses with their releases, in press order.
        std::vector<Click> clicks() const;
        void sortInputs();
        // `n` is an index into clicks(). All of these return false when nothing changed.
        bool moveClick(size_t n, int delta);          // moves the press and its release together
        bool changeHold(size_t n, int delta);         // moves only the release (min. 1 tick after the press)
        bool deleteClick(size_t n);
        bool toggleClickPlayer(size_t n);
        void addClick(uint32_t tick, uint32_t hold, bool player2 = false, int button = 1);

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
