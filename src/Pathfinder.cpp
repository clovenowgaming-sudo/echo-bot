#include "Pathfinder.hpp"
#include "Echo.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>

using namespace geode::prelude;

namespace echo {

    namespace {
        constexpr uint32_t kStride = 4;        // a checkpoint every N ticks
        constexpr size_t kMaxSnaps = 160;      // = 640 ticks of history
        constexpr size_t kMaxStack = 48;
        constexpr uint32_t kMaxTicks = 240 * 60 * 10;
        // how long a pressed button is held before it is let go again (0 = keep it)
        constexpr uint32_t kHolds[] = {0, 2, 4, 8, 14, 24, 40};
        constexpr size_t kHoldCount = sizeof(kHolds) / sizeof(kHolds[0]);

        double nowMs() {
            using namespace std::chrono;
            return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
        }

        bool wantAt(PfPlan const& plan, uint32_t t) {
            bool want = false;
            for (auto const& tg : plan) {
                if (tg.tick <= t) {
                    want = tg.down;
                }
            }
            return want;
        }
    }

    Pathfinder& Pathfinder::get() {
        static Pathfinder instance;
        return instance;
    }

    std::string Pathfinder::status() const {
        if (m_simWaiting) {
            return "Simulating: " + gdsim::SimSearch::get().status();
        }
        if (!m_active) {
            return m_error.empty() ? std::string("Idle") : m_error;
        }
        return fmt::format(
            "{}  tick {} (best {})  clicks {}  tried {}",
            m_phase == Phase::Forward ? "Running" : "Searching",
            m_t, m_bestTick, m_plan.size(), m_evals
        );
    }

    void Pathfinder::start(std::vector<gdsim::Toggle> const* seed) {
        auto& s = State::get();
        auto pl = PlayLayer::get();
        if (m_active) {
            return;
        }
        if (!pl) {
            notify("Open a level first", true);
            return;
        }
        if (s.mode != Mode::Idle) {
            notify("Stop recording / replay first", true);
            return;
        }

        s.stepper = false;
        s.stepRequested = false;

        m_ahead = static_cast<uint32_t>(std::clamp(cfg::number("pf-ahead", 40.0), 5.0, 400.0));
        m_back = static_cast<uint32_t>(std::clamp(cfg::number("pf-back", 120.0), 10.0, 600.0));
        m_budgetMs = std::clamp(cfg::number("pf-ms", 12.0), 2.0, 40.0);

        m_plan.clear();
        m_seed.clear();
        if (seed) {
            for (auto const& tg : *seed) {
                m_plan.push_back({tg.tick, tg.down, tg.tick, 0});
            }
            m_seed = m_plan;
            m_back = std::max<uint32_t>(m_back, 360);
        }
        m_snaps.clear();
        m_stack.clear();
        m_t = 0;
        m_death = 0;
        m_k = 0;
        m_h = 0;
        m_bestTick = 0;
        m_evals = 0;
        m_simTicks = 0;
        m_error.clear();
        sim::setHeld(false);
        m_level = pl->m_level ? std::string(pl->m_level->m_levelName) : std::string();
        m_phase = Phase::Forward;

        m_resetAllowed = true;
        pl->resetLevel();
        m_resetAllowed = false;
        s.resetClock();
        sim::clearFlags();

        FMODAudioEngine::sharedEngine()->pauseAllMusic(true);
        m_selfTest = true;
        m_active = true;
        notify(seed ? "Verifying the simulated path in game" : "Pathfinder started");
    }

    void Pathfinder::stop(bool keepPartial) {
        if (m_simWaiting) {
            gdsim::SimSearch::get().cancel();
            m_simWaiting = false;
            notify("Simulation cancelled");
            return;
        }
        if (!m_active) {
            return;
        }
        auto pl = PlayLayer::get();
        finish(pl, false);
        if (!keepPartial) {
            notify("Pathfinder stopped");
        }
    }

    void Pathfinder::abort() {
        if (!m_active) {
            return;
        }
        m_active = false;
        m_snaps.clear();
        sim::clearFlags();
        this->removeHud();
        FMODAudioEngine::sharedEngine()->resumeAllMusic();
    }

    void Pathfinder::runSelfTest(PlayLayer* pl) {
        m_selfTest = false;
        if (!pl->m_player1) {
            this->fail(pl, "no player object");
            return;
        }
        auto snap = sim::capture(pl, 0);
        if (!snap) {
            this->fail(pl, "self-test: the game returned no checkpoint");
            return;
        }
        uint32_t const t0 = State::tickOf(pl);
        float const x0 = pl->m_player1->getPositionX();
        for (int i = 0; i < 10; ++i) {
            sim::tick(pl, false);
        }
        uint32_t const t1 = State::tickOf(pl);
        float const x1 = pl->m_player1->getPositionX();
        sim::restore(pl, snap);
        uint32_t const t2 = State::tickOf(pl);
        float const x2 = pl->m_player1->getPositionX();
        log::info("Pathfinder self-test: tick {} -> {} -> {}, x {} -> {} -> {}", t0, t1, t2, x0, x1, x2);

        if (t1 < t0 + 8) {
            this->fail(pl, fmt::format("self-test: the game did not advance (tick {} -> {})", t0, t1));
            return;
        }
        if (!(x1 > x0)) {
            this->fail(pl, fmt::format("self-test: the player did not move (x {} -> {})", x0, x1));
            return;
        }
        if (t2 != t0 || std::abs(x2 - x0) > 0.05f) {
            this->fail(pl, fmt::format("self-test: loading a checkpoint did not restore the level (tick {} -> {}, x {:.2f} -> {:.2f})", t0, t2, x0, x2));
            return;
        }
        notify("Pathfinder self-test passed");
    }

    void Pathfinder::removeHud() {
        if (m_hud) {
            m_hud->removeFromParent();
            m_hud = nullptr;
        }
    }

    void Pathfinder::updateHud(PlayLayer* pl) {
        if (!m_hud) {
            auto scene = CCDirector::get()->getRunningScene();
            if (!scene) {
                return;
            }
            m_hud = Ref<CCLabelBMFont>(CCLabelBMFont::create("", "bigFont.fnt"));
            m_hud->setScale(0.35f);
            m_hud->setAnchorPoint({0.5f, 1.f});
            m_hud->setPosition({CCDirector::get()->getWinSize().width / 2.f, CCDirector::get()->getWinSize().height - 4.f});
            scene->addChild(m_hud, 100000);
        }
        (void)pl;
        static unsigned frame = 0;
        if (++frame % 6 == 0) {
            m_hud->setString(("Pathfinder  " + this->status()).c_str());
        }
    }

    void Pathfinder::pushSnap(PlayLayer* pl) {
        auto snap = sim::capture(pl, m_t);
        if (!snap) {
            this->fail(pl, "could not create a checkpoint");
            return;
        }
        m_snaps.push_back(std::move(snap));
        while (m_snaps.size() > kMaxSnaps) {
            m_snaps.pop_front();
        }
    }

    void Pathfinder::dropSnapsAfter(uint32_t tick) {
        while (!m_snaps.empty() && m_snaps.back().tick > tick) {
            m_snaps.pop_back();
        }
    }

    Pathfinder::Res Pathfinder::stepOnce(PlayLayer* pl, PfPlan& plan, uint32_t& t) {
        bool want = wantAt(plan, t);
        uint32_t frameBefore = State::tickOf(pl);
        sim::clearFlags();
        sim::tick(pl, want);
        if (State::tickOf(pl) <= frameBefore && !sim::died() && !sim::completed()) {
            // the physics did not move forward: the simulated update never reached the game
            m_stalls++;
        }
        else {
            m_stalls = 0;
        }
        m_simTicks++;
        auto applied = sim::takeApplied();
        for (auto& tg : plan) {
            if (tg.tick == t) {
                tg.frame = applied ? applied->frame : frameBefore;
                tg.sub = applied ? applied->sub : 0;
            }
        }
        t++;
        if (sim::completed()) {
            return Res::Complete;
        }
        if (sim::died() || (pl->m_player1 && pl->m_player1->m_isDead)) {
            return Res::Dead;
        }
        return Res::Alive;
    }

    void Pathfinder::fail(PlayLayer* pl, std::string const& why) {
        log::warn("Pathfinder: {}", why);
        notify("Pathfinder: " + why, true);
        this->finish(pl, false);
        m_error = why;
    }

    void Pathfinder::forwardStep(PlayLayer* pl) {
        if (m_t % kStride == 0 && (m_snaps.empty() || m_snaps.back().tick < m_t)) {
            this->pushSnap(pl);
            if (!m_active) {
                return;
            }
        }
        Res r = this->stepOnce(pl, m_plan, m_t);
        m_bestTick = std::max(m_bestTick, m_t);
        if (m_stalls >= 30) {
            this->fail(pl, "the game does not advance (tick stuck)");
            return;
        }
        if (r == Res::Complete) {
            this->finish(pl, true);
        }
        else if (r == Res::Dead) {
            m_death = m_t - 1;
            log::info("Pathfinder: died at tick {}, searching", m_death);
            m_k = 0;
            m_h = 0;
            m_phase = Phase::Search;
        }
        else if (m_t >= kMaxTicks) {
            notify("Pathfinder: time limit reached", true);
            this->finish(pl, false);
        }
    }

    void Pathfinder::backtrack(PlayLayer* pl) {
        if (m_stack.empty()) {
            this->fail(pl, fmt::format("stuck at tick {}", m_death));
            return;
        }
        auto dec = std::move(m_stack.back());
        m_stack.pop_back();
        m_plan = std::move(dec.before);
        m_death = dec.death;
        m_k = dec.nextK;
        m_h = dec.nextH;
        this->dropSnapsAfter(dec.t0);
        m_phase = Phase::Search;
    }

    void Pathfinder::searchStep(PlayLayer* pl) {
        uint32_t const d = m_death;
        if (m_k > m_back || m_k > d) {
            this->backtrack(pl);
            return;
        }
        uint32_t const t0 = d - m_k;

        sim::Snap const* base = nullptr;
        for (auto it = m_snaps.rbegin(); it != m_snaps.rend(); ++it) {
            if (it->tick <= t0) {
                base = &*it;
                break;
            }
        }
        if (!base) {
            // no checkpoint that old: nothing earlier can be tried either
            this->backtrack(pl);
            return;
        }

        uint32_t const hold = kHolds[m_h];
        uint32_t const candK = m_k;
        size_t const candH = m_h;
        if (++m_h >= kHoldCount) {
            m_h = 0;
            ++m_k;
        }

        PfPlan tmp;
        for (auto const& tg : m_plan) {
            if (tg.tick < t0) {
                tmp.push_back(tg);
            }
        }
        bool const flipTo = !wantAt(tmp, t0);
        tmp.push_back({t0, flipTo, 0, 0});
        if (hold > 0) {
            tmp.push_back({t0 + hold, !flipTo, 0, 0});
        }

        sim::restore(pl, *base);
        uint32_t t = base->tick;
        uint32_t const target = d + m_ahead;
        Res r = Res::Alive;
        while (t < target && r == Res::Alive) {
            r = this->stepOnce(pl, tmp, t);
        }
        m_evals++;
        m_bestTick = std::max(m_bestTick, t);

        if (r == Res::Dead) {
            return;
        }

        Decision dec;
        dec.before = m_plan;
        dec.death = d;
        dec.nextK = m_k;
        dec.nextH = m_h;
        dec.t0 = t0;
        (void)candK;
        (void)candH;
        log::info("Pathfinder: click at tick {} (hold {}) clears tick {}", t0, hold, d);
        m_stack.push_back(std::move(dec));
        if (m_stack.size() > kMaxStack) {
            m_stack.erase(m_stack.begin());
        }

        // keep what the simulator planned for after the window we just verified
        for (auto const& sg : m_seed) {
            if (sg.tick > target) {
                tmp.push_back(sg);
            }
        }
        m_plan = std::move(tmp);
        this->dropSnapsAfter(t0);
        m_t = t;
        m_phase = Phase::Forward;

        if (r == Res::Complete) {
            this->finish(pl, true);
        }
    }

    void Pathfinder::drive(PlayLayer* pl) {
        if (!m_active) {
            return;
        }
        if (!pl) {
            m_active = false;
            return;
        }
        if (m_selfTest) {
            this->runSelfTest(pl);
            return;
        }
        this->updateHud(pl);
        double const deadline = nowMs() + m_budgetMs;
        do {
            if (m_phase == Phase::Forward) {
                this->forwardStep(pl);
            }
            else {
                this->searchStep(pl);
            }
        } while (m_active && nowMs() < deadline);
    }

    Macro Pathfinder::toMacro() const {
        Macro m;
        m.fps = 240;
        for (auto const& tg : m_plan) {
            Input in;
            in.frame = tg.frame;
            in.sub = tg.sub;
            in.button = 1;
            in.down = tg.down;
            in.player2 = false;
            m.inputs.push_back(in);
        }
        m.sortInputs();
        return m;
    }

    std::string Pathfinder::saveMacroAs(Macro& macro, std::string const& level, char const* suffix) {
        std::string base = sanitizeName(level);
        if (base.empty()) {
            base = "level";
        }
        base += suffix;
        std::string name = base;
        for (int n = 2; n < 1000; ++n) {
            std::error_code ec;
            if (!std::filesystem::exists(macroDir() + "/" + name + ".echo", ec)) {
                break;
            }
            name = base + "_" + std::to_string(n);
        }
        macro.name = name;
        (void)utils::file::createDirectoryAll(macroDir());
        auto res = macro.save(macroDir() + "/" + name + ".echo");
        if (res.isErr()) {
            notify("Could not save the macro: " + res.unwrapErr(), true);
            return {};
        }
        return name;
    }

    void Pathfinder::startSim() {
        auto pl = PlayLayer::get();
        if (m_active || m_simWaiting) {
            return;
        }
        if (!pl || !pl->m_level) {
            notify("Open a level first", true);
            return;
        }
        if (gdsim::SimSearch::get().running()) {
            notify("The previous simulation is still stopping, try again in a moment", true);
            return;
        }
        std::string text;
        try {
            text = std::string(ZipUtils::decompressString(pl->m_level->m_levelString, true, 0));
        }
        catch (...) {
            text.clear();
        }
        if (text.size() < 20) {
            notify("This level has no level data to simulate", true);
            return;
        }
        m_error.clear();
        m_simLevel = std::string(pl->m_level->m_levelName);
        double limit = std::clamp(cfg::number("pf-sim-time", 60.0), 5.0, 1800.0);
        gdsim::SimSearch::get().start(std::move(text), limit);
        m_simWaiting = true;
        notify("Simulating the level...");
    }

    void Pathfinder::poll(PlayLayer* pl) {
        auto& ss = gdsim::SimSearch::get();
        if (!m_simWaiting) {
            if (ss.hasResult()) {
                (void)ss.takeResult();   // result of a cancelled search
            }
            return;
        }
        if (!ss.hasResult()) {
            return;
        }
        m_simWaiting = false;
        auto r = ss.takeResult();

        if (r.toggles.empty() && !r.completed) {
            m_error = "Sim: " + r.note;
            notify("Simulation: " + r.note, true);
            return;
        }

        Macro macro;
        macro.fps = 240;
        for (auto const& tg : r.toggles) {
            Input in;
            in.frame = tg.tick;
            in.sub = 0;
            in.button = 1;
            in.down = tg.down;
            in.player2 = false;
            macro.inputs.push_back(in);
        }
        macro.sortInputs();
        auto clicks = macro.clicks().size();
        std::string name = saveMacroAs(macro, m_simLevel, r.completed ? "-sim" : "-sim-partial");
        if (!name.empty()) {
            State::get().macro = macro;
            State::get().playIndex = 0;
            notify(fmt::format("Simulation {}: {} clicks saved as {} ({})",
                r.completed ? "finished" : "stopped", clicks, name, r.note), !r.completed);
        }

        // the game itself has the last word: replay the plan there and repair it where it differs
        if (cfg::flag("pf-verify", true) && pl && State::get().mode == Mode::Idle) {
            this->start(&r.toggles);
        }
    }

    void Pathfinder::finish(PlayLayer* pl, bool complete) {
        bool const hadPlan = !m_plan.empty();
        m_active = false;
        m_phase = Phase::Forward;
        m_snaps.clear();
        sim::clearFlags();
        this->removeHud();
        FMODAudioEngine::sharedEngine()->resumeAllMusic();

        if (pl) {
            m_resetAllowed = true;
            pl->resetLevel();
            m_resetAllowed = false;
            State::get().resetClock();
        }
        if (!hadPlan) {
            if (complete) {
                notify("Pathfinder: the level needs no clicks?", true);
            }
            return;
        }

        Macro macro = this->toMacro();
        std::string name = saveMacroAs(macro, m_level, complete ? "-pathfinder" : "-partial");
        if (name.empty()) {
            return;
        }
        auto clicks = macro.clicks().size();
        State::get().macro = std::move(macro);
        State::get().playIndex = 0;
        if (complete) {
            notify(fmt::format("Level beaten! {} clicks saved as {}", clicks, name));
        }
        else {
            notify(fmt::format("Partial path ({} clicks) saved as {}", clicks, name), true);
        }
    }

}
