#include "Sim.hpp"

using namespace geode::prelude;

namespace echo::sim {

    namespace {
        bool g_running = false;
        bool g_want = false;
        bool g_held = false;
        bool g_died = false;
        bool g_completed = false;
        std::optional<Applied> g_applied;
    }

    bool running() { return g_running; }
    bool wanted() { return g_want; }
    bool held() { return g_held; }
    void setHeld(bool value) { g_held = value; }
    bool died() { return g_died; }
    bool completed() { return g_completed; }
    void flagDied() { g_died = true; }
    void flagCompleted() { g_completed = true; }

    void clearFlags() {
        g_died = false;
        g_completed = false;
        g_applied.reset();
    }

    void noteApplied(uint32_t frame, uint32_t sub, bool down) {
        g_applied = Applied{frame, sub, down};
    }

    std::optional<Applied> takeApplied() {
        auto out = g_applied;
        g_applied.reset();
        return out;
    }

    Snap capture(PlayLayer* pl, uint32_t tick) {
        Snap s;
        s.tick = tick;
        s.held = g_held;
        if (pl) {
            s.cp = Ref<CheckpointObject>(pl->createCheckpoint());
        }
        return s;
    }

    void restore(PlayLayer* pl, Snap const& snap) {
        if (pl && snap.cp) {
            pl->loadFromCheckpoint(snap.cp);
            g_held = snap.held;
            // make the player's own button state match, without triggering a click
            if (pl->m_player1) {
                pl->m_player1->m_holdingButtons[1] = snap.held;
            }
        }
        clearFlags();
    }

    void tick(PlayLayer* pl, bool want) {
        if (!pl) {
            return;
        }
        float warp = pl->m_gameState.m_timeWarp;
        if (!(warp > 0.f)) {
            warp = 1.f;
        }
        g_want = want;
        g_running = true;
        pl->m_extraDelta = 0.0;
        // goes through the GJBaseGameLayer::update hook, which runs the original while `running()`
        static_cast<GJBaseGameLayer*>(pl)->GJBaseGameLayer::update((1.f / 240.f) * 1.0001f / warp);
        pl->m_extraDelta = 0.0;
        g_running = false;
    }

    bool playerAlive(PlayLayer* pl) {
        return pl && pl->m_player1 && !pl->m_player1->m_isDead && !g_died;
    }

}
