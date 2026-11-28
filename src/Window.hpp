#pragma once

#include <Geode/Geode.hpp>
#include <functional>
#include <string>
#include <vector>

namespace echo {

    // Result for one recorded click. `low` / `high` are the earliest / latest shifts (in physics
    // ticks, relative to where the click was recorded) that still let the player survive.
    struct WindowResult {
        uint32_t tick = 0;
        int low = 0;
        int high = 0;
        bool survives = false;   // false: even the recorded timing did not hold up
        bool fine = false;       // sub-tick edges were measured
        double lowF = 0.0;       // earliest surviving click time (ticks, relative to the recording)
        double highF = 0.0;      // latest surviving click time
        cocos2d::CCPoint pos = {0.f, 0.f};   // where the player was at the click
        bool hasPos = false;
        int count() const { return survives ? high - low + 1 : 0; }
        // window size in ticks (decimal when sub-tick edges were measured)
        double width() const { return !survives ? 0.0 : (fine ? highF - lowF : static_cast<double>(high - low + 1)); }
    };

    // Frame window counter.
    //
    // For every click of the loaded macro it re-simulates the level from a checkpoint with
    // that click moved a few ticks earlier / later and checks whether the player is still alive
    // `survive` ticks after the moved click. The contiguous run of shifts that survive around the
    // recorded timing is the click's frame window.
    class WindowCounter {
    public:
        static WindowCounter& get();

        // settings (ticks)
        int range = 8;
        int survive = 120;

        bool armed = false;     // counting was requested, runs while the level is unpaused
        bool active = false;    // counting is in progress (level is being simulated)
        bool probeDied = false; // set by the destroyPlayer hook
        bool probeDone = false; // set by the levelComplete hook
        bool markersDirty = false;  // the in-level markers need to be rebuilt

        std::vector<WindowResult> results;
        std::string status = "Idle";

        // Arms the counter for the running level. Returns false (and tells the player why) if it can't.
        bool start();
        void stop(bool finished, bool resetLevel = true);
        void clear();
        geode::Result<std::string> exportJson() const;

        // Called from the update hook while armed/active. `step` advances the physics by one tick.
        void pump(PlayLayer* pl, std::function<void()> const& step);

        // Result for the first click at or after `tick`, or null.
        WindowResult const* nextFor(uint32_t tick) const;

    private:
        enum class Phase { Init, Goto, Advance, Setup, Run };
        Phase m_phase = Phase::Init;

        std::vector<size_t> m_clicks;       // indices of the press events in the original macro
        std::vector<size_t> m_releases;     // matching release index (or SIZE_MAX)
        size_t m_ci = 0;

        geode::Ref<CheckpointObject> m_cp;
        uint32_t m_cpTick = 0;
        double m_cpTime = 0.0;      // level time at the checkpoint (restored by hand after loading)
        void fail(std::string const& why);
        uint32_t m_base = 0;

        int m_minShift = 0;
        int m_shift = 0;
        int m_dir = 0;                       // 0: testing the recorded timing, -1 / +1: walking outwards
        WindowResult m_cur;
        uint32_t m_endTick = 0;

        // sub-tick refinement (experimental): bisect the exact edge between a passing and a failing tick
        bool m_subtick = false;
        bool m_fineOff = false;
        int m_stage = 0;               // 0: whole ticks, 1: upper edge, 2: lower edge, 3: done
        int m_iter = 0;
        double m_blo = 0.0, m_bhi = 1.0, m_mid = 0.0, m_fh = 1.0, m_fl = 1.0;
        int m_testK = 0;
        double m_testF = 0.0;
        int m_noEffect = 0;

        void beginTest(PlayLayer* pl, int shift, double frac);
        void loadCheckpoint(PlayLayer* pl);
        void finishTest(bool survived);
        void endIntegerSearch();
        void refineResult(bool survived);
        void nextRefine();
    };

}
