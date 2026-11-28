#pragma once

#include "Macro.hpp"

#include <Geode/Geode.hpp>
#include <string>

namespace echo {

    enum class Mode { Idle, Record, Replay };

    class State {
    public:
        static State& get();

        Mode mode = Mode::Idle;
        Macro macro;
        size_t playIndex = 0;
        bool injecting = false;      // true while Echo itself fires a recorded input
        bool stepper = false;        // frame stepper enabled
        bool stepRequested = false;  // advance exactly one physics step

        // Position inside the running level, refreshed on every processCommands call.
        uint32_t curTick = 0;
        uint32_t curSub = 0;
        uint32_t lastTick = UINT32_MAX;
        void resetClock();
        void advanceClock(GJBaseGameLayer* layer);

        // True when a level (PlayLayer) is currently running.
        static bool inLevel();
        // Physics tick (240 per second) of `layer`'s level time.
        static uint32_t tickOf(GJBaseGameLayer* layer);
        // Current physics tick of the running level, 0 when not in a level.
        static uint32_t currentFrame();
        // Is `layer` the PlayLayer that is currently running?
        static bool isActiveLayer(GJBaseGameLayer* layer);

        void toggleRecord();
        void toggleReplay();
        void toggleStepper();
        void requestStep();
        void clearMacro();

        // Writes the current recording to disk if auto-save is on and it is not empty.
        void autoSave();
        // Called when leaving / finishing a level.
        void onLevelEnd(bool quitting);

        std::string levelName;   // name of the last level that was played (for auto-save names)

        std::string statusText() const;
    };

    // Persistent toggles / numbers shown in the Echo menu (stored in the mod's save data).
    namespace cfg {
        bool flag(char const* key, bool fallback = false);
        void setFlag(char const* key, bool value);
        double number(char const* key, double fallback);
        void setNumber(char const* key, double value);
    }

    // ---- Premium / license -------------------------------------------------
    // Where the "Buy a Code" buttons send the player. CHANGE THIS to your own page.
    inline constexpr char kBuyUrl[] = "https://example.com/echobot-premium";

    bool isPremium();
    // Validates and stores a code. Returns true when the code is valid.
    bool activateCode(std::string const& code);
    void removeCode();

    // Applies the FPS values from the menu to the game.
    void applySettings();

    // Game speed multiplier right now: the speedhack value while playing / recording,
    // always 1.0 while a macro is being replayed (or windows are being counted).
    double effectiveSpeed();

    // Opens the Echo menu popup.
    void openMenu();

    void notify(std::string const& text, bool error = false);

}
