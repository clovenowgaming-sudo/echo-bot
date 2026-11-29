#pragma once

#include "GdSim.hpp"
#include "Macro.hpp"
#include "Sim.hpp"

#include <Geode/Geode.hpp>
#include <deque>
#include <string>
#include <vector>

namespace echo {

    // One button change on the planned timeline. `tick` is the search's own tick counter,
    // `frame` / `sub` are the values the macro stores (filled in while simulating).
    struct PfToggle {
        uint32_t tick = 0;
        bool down = false;
        uint32_t frame = 0;
        uint32_t sub = 0;
    };
    using PfPlan = std::vector<PfToggle>;

    // Tick-by-tick path search. It plays the level forward with the current plan; when the
    // player dies it goes back to earlier checkpoints and tries a click (press / release,
    // optionally let go again after a few ticks) until the player survives past the obstacle.
    // If every option near the death fails it undoes the previous decision and tries its
    // next option. When the level is completed the plan is saved as a normal Echo macro.
    class Pathfinder {
    public:
        static Pathfinder& get();

        bool active() const { return m_active; }
        bool simBusy() const { return m_simWaiting; }
        // True while Pathfinder itself is allowed to restart the level.
        bool resetAllowed() const { return m_resetAllowed; }

        // In-game search (checkpoints). `seed` is an optional starting plan to verify and repair.
        void start(std::vector<gdsim::Toggle> const* seed = nullptr);
        // Fast search in Echo's own simulator (background thread), then optionally verified in game.
        void startSim();
        // Called every frame from the scheduler hook (pl may be null outside a level).
        void poll(PlayLayer* pl);
        // Stops the search. With `keepPartial` the plan found so far is saved as "<level>-partial".
        void stop(bool keepPartial);
        // Stops without touching the level or saving anything (used when the level is being left).
        void abort();
        // Called once per frame from the scheduler hook, outside of any game update.
        void drive(PlayLayer* pl);

        std::string status() const;

    private:
        enum class Phase { Forward, Search };
        enum class Res { Alive, Dead, Complete };

        struct Decision {
            PfPlan before;
            uint32_t death = 0;
            uint32_t nextK = 0;
            size_t nextH = 0;
            uint32_t t0 = 0;
        };

        bool m_active = false;
        bool m_resetAllowed = false;
        Phase m_phase = Phase::Forward;

        PfPlan m_plan;
        PfPlan m_seed;                 // plan handed over by the simulator (kept for later ticks)
        bool m_selfTest = false;
        geode::Ref<cocos2d::CCLabelBMFont> m_hud;
        std::deque<sim::Snap> m_snaps;
        std::vector<Decision> m_stack;
        uint32_t m_t = 0;
        uint32_t m_death = 0;
        uint32_t m_k = 0;
        size_t m_h = 0;
        uint32_t m_bestTick = 0;
        uint64_t m_evals = 0;
        uint64_t m_simTicks = 0;
        std::string m_level;
        bool m_simWaiting = false;
        std::string m_simLevel;
        std::string m_error;
        int m_stalls = 0;

        // settings, read when the search starts
        uint32_t m_ahead = 40;
        uint32_t m_back = 120;
        double m_budgetMs = 12.0;

        Res stepOnce(PlayLayer* pl, PfPlan& plan, uint32_t& t);
        void forwardStep(PlayLayer* pl);
        void searchStep(PlayLayer* pl);
        void backtrack(PlayLayer* pl);
        void pushSnap(PlayLayer* pl);
        void dropSnapsAfter(uint32_t tick);
        void finish(PlayLayer* pl, bool complete);
        void fail(PlayLayer* pl, std::string const& why);
        void runSelfTest(PlayLayer* pl);
        void updateHud(PlayLayer* pl);
        void removeHud();
        Macro toMacro() const;
        static std::string saveMacroAs(Macro& macro, std::string const& level, char const* suffix);
    };

}
