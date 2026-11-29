#pragma once

// Echo's own Geometry Dash physics simulator.
//
// It plays a level from its level string without the game running: cube and ship movement, blocks,
// spikes, saws, orbs, pads, gravity / size / speed / cube / ship portals. It stops (and reports it)
// when the player reaches something it cannot simulate (ball, ufo, wave, robot, spider, dual
// portals, slopes). Everything runs on a worker thread, so the game keeps rendering.

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace echo::gdsim {

    struct Toggle {
        uint32_t tick = 0;   // physics tick the button changes on
        bool down = false;
    };

    struct SimResult {
        bool completed = false;     // reached the end of the level
        bool stopped = false;       // stopped at an object the simulator can't handle
        bool failed = false;        // search ran out of options / time
        uint32_t ticks = 0;         // how far the plan goes
        float x = 0.f;
        float length = 0.f;
        uint64_t simTicks = 0;      // physics ticks simulated (for the status line)
        std::string note;
        std::vector<Toggle> toggles;
    };

    // Background search. Only one runs at a time.
    class SimSearch {
    public:
        static SimSearch& get();
        ~SimSearch();

        void start(std::string levelString, double timeLimitSec);
        void cancel();

        bool running() const { return m_running.load(); }
        // true once after a search finished and its result can be taken
        bool hasResult() const { return m_hasResult.load(); }
        SimResult takeResult();

        double progress() const { return m_progress.load(); }
        std::string status();

    private:
        void work(std::string levelString, double timeLimitSec);

        std::thread m_thread;
        std::atomic_bool m_running{false};
        std::atomic_bool m_cancel{false};
        std::atomic_bool m_hasResult{false};
        std::atomic<double> m_progress{0.0};
        std::atomic<uint64_t> m_ticks{0};
        std::atomic<uint64_t> m_tries{0};
        std::mutex m_lock;
        SimResult m_result;
        std::string m_note;
    };

}
