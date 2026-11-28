#include "Window.hpp"
#include "Echo.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>

using namespace geode::prelude;

namespace echo {

    namespace {
        Macro s_original;   // the macro that is being counted
        bool s_hadMacro = false;
        Mode s_prevMode = Mode::Idle;   // restored when counting ends so the Replay toggle stays as it was

        double nowMs() {
            using namespace std::chrono;
            return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
        }
    }

    WindowCounter& WindowCounter::get() {
        static WindowCounter instance;
        return instance;
    }

    void WindowCounter::clear() {
        results.clear();
        markersDirty = true;
        status = "Idle";
    }

    WindowResult const* WindowCounter::nextFor(uint32_t tick) const {
        for (auto const& r : results) {
            if (r.tick >= tick) {
                return &r;
            }
        }
        return nullptr;
    }

    bool WindowCounter::start() {
        auto pl = PlayLayer::get();
        auto& s = State::get();
        if (!pl) {
            notify("Open a level first", true);
            return false;
        }
        if (s.macro.inputs.empty()) {
            notify("Load or record a macro first", true);
            return false;
        }

        // pair every press with the release that ends it
        m_clicks.clear();
        m_releases.clear();
        auto const& in = s.macro.inputs;
        for (size_t i = 0; i < in.size(); ++i) {
            if (!in[i].down) {
                continue;
            }
            size_t rel = SIZE_MAX;
            for (size_t j = i + 1; j < in.size(); ++j) {
                if (!in[j].down && in[j].button == in[i].button && in[j].player2 == in[i].player2) {
                    rel = j;
                    break;
                }
            }
            m_clicks.push_back(i);
            m_releases.push_back(rel);
        }
        if (m_clicks.empty()) {
            notify("The macro has no clicks", true);
            return false;
        }

        results.clear();
        m_subtick = cfg::flag("wc-subtick");
        m_fineOff = false;
        m_noEffect = 0;
        m_stage = 0;
        markersDirty = true;
        s_original = s.macro;
        s_prevMode = s.mode == Mode::Record ? Mode::Idle : s.mode;
        s_hadMacro = true;
        m_phase = Phase::Init;
        m_ci = 0;
        probeDied = false;
        probeDone = false;
        armed = true;
        active = false;
        status = "Close the pause menu to start counting";
        notify("Resume the level to start counting");
        return true;
    }

    void WindowCounter::stop(bool finished, bool resetLevel) {
        bool wasRunning = armed || active;
        armed = false;
        active = false;
        m_cp = nullptr;

        auto& s = State::get();
        if (s_hadMacro) {
            s.macro = s_original;
            s_hadMacro = false;
        }
        s.mode = s_prevMode;
        s.injecting = false;
        s.playIndex = 0;

        if (!wasRunning) {
            return;
        }
        if (finished) {
            markersDirty = true;
            status = fmt::format("Done: {} clicks counted", results.size());
            notify(status);
        }
        else if (status.rfind("Failed", 0) != 0) {
            status = "Stopped";
        }
        if (resetLevel) {
            if (auto pl = PlayLayer::get()) {
                pl->resetLevel();
            }
        }
    }

    void WindowCounter::fail(std::string const& why) {
        status = "Failed: " + why;
        notify(status, true);
        this->stop(false);
    }

    void WindowCounter::loadCheckpoint(PlayLayer* pl) {
        pl->loadFromCheckpoint(m_cp);
        // not every part of the clock is restored by the game, so put it back by hand
        pl->m_gameState.m_levelTime = m_cpTime;
        auto& s = State::get();
        s.resetClock();
        s.mode = Mode::Replay;
        s.injecting = false;
    }

    // Starts one simulation: restore the checkpoint and replay the macro with the current
    // click moved by `shift` ticks (its release moves with it).
    void WindowCounter::beginTest(PlayLayer* pl, int shift, double frac) {
        auto& s = State::get();

        Macro test = s_original;
        size_t p = m_clicks[m_ci];
        size_t r = m_releases[m_ci];
        auto move = [&](size_t idx) {
            auto& in = test.inputs[idx];
            int64_t f = static_cast<int64_t>(in.frame) + shift;
            in.frame = static_cast<uint32_t>(std::max<int64_t>(f, static_cast<int64_t>(m_cpTick) + 1));
            in.frac = static_cast<float>(frac);
        };
        move(p);
        if (r != SIZE_MAX) {
            move(r);
        }
        std::stable_sort(test.inputs.begin(), test.inputs.end(), [](Input const& a, Input const& b) {
            return a.frame != b.frame ? a.frame < b.frame : a.sub < b.sub;
        });

        this->loadCheckpoint(pl);
        s.macro = std::move(test);
        s.playIndex = 0;
        while (s.playIndex < s.macro.inputs.size() && s.macro.inputs[s.playIndex].frame <= m_cpTick) {
            s.playIndex++;
        }

        probeDied = false;
        probeDone = false;
        int64_t end = static_cast<int64_t>(m_cur.tick) + shift + survive + 1;
        m_endTick = static_cast<uint32_t>(std::max<int64_t>(end, static_cast<int64_t>(m_cpTick) + 1));
        m_phase = Phase::Run;
    }

    // The whole-tick search for the current click is over: either refine the edges or store it.
    void WindowCounter::endIntegerSearch() {
        if (m_subtick && !m_fineOff && m_cur.survives) {
            m_stage = 1;
            m_iter = 0;
            m_blo = 0.0;
            m_bhi = 1.0;
            this->nextRefine();
            return;
        }
        results.push_back(m_cur);
        m_ci++;
        m_phase = Phase::Goto;
    }

    void WindowCounter::refineResult(bool survived) {
        (survived ? m_blo : m_bhi) = m_mid;
        m_iter++;
        this->nextRefine();
    }

    void WindowCounter::nextRefine() {
        constexpr int kIters = 4;   // resolution of 1/16 tick
        while (true) {
            if (m_stage == 1) {
                if (m_cur.high >= range) {
                    m_fh = 1.0;
                    m_stage = 2; m_iter = 0; m_blo = 0.0; m_bhi = 1.0;
                    continue;
                }
                if (m_iter >= kIters) {
                    m_fh = (m_blo + m_bhi) / 2.0;
                    m_stage = 2; m_iter = 0; m_blo = 0.0; m_bhi = 1.0;
                    continue;
                }
                m_mid = (m_blo + m_bhi) / 2.0;
                m_testK = m_cur.high;
                m_testF = m_mid;
                break;
            }
            if (m_stage == 2) {
                if (m_cur.low <= m_minShift) {
                    m_fl = 1.0;
                    m_stage = 3;
                    continue;
                }
                if (m_iter >= kIters) {
                    m_fl = (m_blo + m_bhi) / 2.0;
                    m_stage = 3;
                    continue;
                }
                m_mid = (m_blo + m_bhi) / 2.0;
                m_testK = m_cur.low - 1;
                m_testF = 1.0 - m_mid;
                break;
            }

            // done with this click
            m_stage = 0;
            m_cur.fine = true;
            m_cur.lowF = static_cast<double>(m_cur.low) - m_fl;
            m_cur.highF = static_cast<double>(m_cur.high) + m_fh;
            // If splitting a tick has no effect, every edge converges to the far end of its tick.
            if (m_fl >= 0.9 && m_fh >= 0.9 && m_cur.high < range && m_cur.low > m_minShift) {
                m_noEffect++;
            }
            else {
                m_noEffect = 0;
            }
            if (m_noEffect >= 4) {
                m_fineOff = true;
                for (auto& r : results) {
                    r.fine = false;
                }
                m_cur.fine = false;
                notify("Sub-tick had no effect here - using whole ticks", true);
            }
            results.push_back(m_cur);
            m_ci++;
            m_phase = Phase::Goto;
            return;
        }
        m_phase = Phase::Setup;
    }

    // Records the outcome of the shift that just ran and picks the next shift to test.
    void WindowCounter::finishTest(bool survived) {
        if (m_dir == 0) {
            if (!survived) {
                m_cur.survives = false;
                results.push_back(m_cur);
                m_ci++;
                m_phase = Phase::Goto;
                return;
            }
            m_cur.survives = true;
            m_cur.low = 0;
            m_cur.high = 0;
            m_dir = -1;
            m_shift = 0;
        }
        else if (survived) {
            (m_dir < 0 ? m_cur.low : m_cur.high) = m_shift;
        }
        else {
            // walked into a failing shift, switch direction (or finish)
            if (m_dir < 0) {
                m_dir = 1;
                m_shift = 0;
            }
            else {
                this->endIntegerSearch();
                return;
            }
        }

        // next shift in the current direction
        int next = m_shift + m_dir;
        if (m_dir < 0 && next < m_minShift) {
            m_dir = 1;
            next = 1;
        }
        if (m_dir > 0 && next > range) {
            this->endIntegerSearch();
            return;
        }
        m_shift = next;
        m_testK = m_shift;
        m_testF = 0.0;
        m_phase = Phase::Setup;
    }

    void WindowCounter::pump(PlayLayer* pl, std::function<void()> const& step) {
        auto& s = State::get();
        double t0 = nowMs();

        while ((armed || active) && nowMs() - t0 < 8.0) {
            switch (m_phase) {
                case Phase::Init: {
                    armed = false;
                    active = true;
                    s.mode = Mode::Replay;
                    s.macro = s_original;
                    pl->resetLevel();
                    s.resetClock();
                    m_cp = pl->createCheckpoint();
                    if (!m_cp) {
                        this->fail("could not create a checkpoint");
                        return;
                    }
                    m_cpTime = pl->m_gameState.m_levelTime;
                    m_cpTick = State::tickOf(pl);
                    m_ci = 0;
                    m_phase = Phase::Goto;
                    break;
                }
                case Phase::Goto: {
                    if (m_ci >= m_clicks.size()) {
                        this->stop(true);
                        return;
                    }
                    status = fmt::format("Counting {}/{}", m_ci + 1, m_clicks.size());

                    uint32_t tick = s_original.inputs[m_clicks[m_ci]].frame;
                    m_cur = WindowResult{};
                    m_cur.tick = tick;
                    uint32_t want = tick > static_cast<uint32_t>(range) + 1 ? tick - static_cast<uint32_t>(range) - 1 : 0;
                    m_base = std::max(want, m_cpTick);
                    m_minShift = std::max(-range, static_cast<int>(m_cpTick) + 1 - static_cast<int>(tick));

                    if (m_base > m_cpTick) {
                        // advance the checkpoint with the untouched macro
                        this->loadCheckpoint(pl);
                        s.macro = s_original;
                        s.playIndex = 0;
                        while (s.playIndex < s.macro.inputs.size() && s.macro.inputs[s.playIndex].frame <= m_cpTick) {
                            s.playIndex++;
                        }
                        probeDied = false;
                        probeDone = false;
                        m_phase = Phase::Advance;
                    }
                    else {
                        m_dir = 0;
                        m_shift = 0;
                        m_testK = 0;
                        m_testF = 0.0;
                        m_stage = 0;
                        m_phase = Phase::Setup;
                    }
                    break;
                }
                case Phase::Advance: {
                    step();
                    uint32_t now = State::tickOf(pl);
                    if (probeDied || probeDone) {
                        this->fail("the macro dies before input " + std::to_string(m_ci + 1));
                        return;
                    }
                    if (now >= m_base) {
                        m_cp = pl->createCheckpoint();
                        m_cpTime = pl->m_gameState.m_levelTime;
                        m_cpTick = now;
                        m_minShift = std::max(-range, static_cast<int>(m_cpTick) + 1 - static_cast<int>(m_cur.tick));
                        m_dir = 0;
                        m_shift = 0;
                        m_testK = 0;
                        m_testF = 0.0;
                        m_stage = 0;
                        m_phase = Phase::Setup;
                    }
                    break;
                }
                case Phase::Setup: {
                    this->beginTest(pl, m_testK, m_testF);
                    // the checkpoint must really have been restored
                    uint32_t restored = State::tickOf(pl);
                    if (restored != m_cpTick) {
                        this->fail(fmt::format("checkpoint restore gave tick {} (wanted {})", restored, m_cpTick));
                        return;
                    }
                    break;
                }
                case Phase::Run: {
                    step();
                    uint32_t now = State::tickOf(pl);
                    if (m_stage == 0 && m_dir == 0 && !m_cur.hasPos && now >= m_cur.tick && pl->m_player1) {
                        m_cur.pos = pl->m_player1->getPosition();
                        m_cur.hasPos = true;
                    }
                    bool end = probeDied || probeDone || now >= m_endTick;
                    if (end) {
                        bool ok = !probeDied;
                        if (m_stage == 0) this->finishTest(ok);
                        else this->refineResult(ok);
                    }
                    break;
                }
            }
        }
    }

    Result<std::string> WindowCounter::exportJson() const {
        if (results.empty()) {
            return Err("No windows to export");
        }
        std::string name = State::get().macro.name;
        if (name.empty()) {
            name = "windows";
        }
        std::string dir = Mod::get()->getSaveDir().string() + "/windows";
        (void)utils::file::createDirectoryAll(dir);
        std::string path = dir + "/" + name + ".windows.json";

        std::string out = "{\n  \"frameWindows\": [\n";
        for (size_t i = 0; i < results.size(); ++i) {
            auto const& r = results[i];
            out += fmt::format(
                "    {{\"input\": {}, \"tick\": {}, \"low\": {}, \"high\": {}, \"window\": {:.3f}}}{}\n",
                i + 1, r.tick, r.low, r.high, r.width(), i + 1 < results.size() ? "," : ""
            );
        }
        out += "  ]\n}\n";
        auto res = utils::file::writeString(path, out);
        if (res.isErr()) {
            return Err(res.unwrapErr());
        }
        return Ok(path);
    }

}
