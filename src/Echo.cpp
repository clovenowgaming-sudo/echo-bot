#include "Echo.hpp"
#include "Window.hpp"

#include <Geode/utils/crypto.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>
#include <ctime>

using namespace geode::prelude;

namespace echo {

    State& State::get() {
        static State instance;
        return instance;
    }

    void notify(std::string const& text, bool error) {
        Notification::create(
            text, error ? NotificationIcon::Error : NotificationIcon::Success, 1.5f
        )->show();
    }

    bool State::inLevel() {
        return PlayLayer::get() != nullptr;
    }

    uint32_t State::tickOf(GJBaseGameLayer* layer) {
        double t = layer->m_gameState.m_levelTime;
        if (!(t > 0.0)) {
            return 0;
        }
        return static_cast<uint32_t>(t * 240.0 + 1e-4);
    }

    uint32_t State::currentFrame() {
        auto pl = PlayLayer::get();
        if (!pl) {
            return 0;
        }
        return tickOf(pl);
    }

    void State::resetClock() {
        curTick = 0;
        curSub = 0;
        lastTick = UINT32_MAX;
    }

    void State::advanceClock(GJBaseGameLayer* layer) {
        uint32_t tick = tickOf(layer);
        if (tick != lastTick) {
            lastTick = tick;
            curSub = 0;
        }
        else {
            curSub++;
        }
        curTick = tick;
    }

    bool State::isActiveLayer(GJBaseGameLayer* layer) {
        auto pl = PlayLayer::get();
        return pl != nullptr && static_cast<GJBaseGameLayer*>(pl) == layer;
    }

    void State::toggleRecord() {
        if (mode == Mode::Record) {
            mode = Mode::Idle;
            autoSave();
            notify("Recording stopped (" + std::to_string(macro.inputs.size()) + " inputs)");
            return;
        }
        mode = Mode::Record;
        macro.clear();
        macro.name.clear();
        playIndex = 0;
        if (inLevel()) {
            // keep anything the player already did out of the macro; restart for a clean take
            notify("Recording - restart the level to start from frame 0");
        }
        else {
            notify("Recording armed");
        }
    }

    void State::toggleReplay() {
        if (mode == Mode::Replay) {
            mode = Mode::Idle;
            notify("Replay stopped");
            return;
        }
        if (macro.inputs.empty()) {
            notify("No macro loaded", true);
            return;
        }
        if (mode == Mode::Record) {
            autoSave();
        }
        mode = Mode::Replay;
        playIndex = macro.indexAtOrAfter(currentFrame());
        notify("Replaying - restart the level to play from the start");
    }

    void State::toggleStepper() {
        stepper = !stepper;
        stepRequested = false;
        notify(stepper ? "Frame stepper ON" : "Frame stepper OFF");
    }

    void State::requestStep() {
        if (stepper) {
            stepRequested = true;
        }
    }

    void State::clearMacro() {
        macro.clear();
        macro.name.clear();
        playIndex = 0;
        if (mode == Mode::Replay) {
            mode = Mode::Idle;
        }
    }

    void State::autoSave() {
        if (macro.inputs.empty() || !Mod::get()->getSettingValue<bool>("auto-save")) {
            return;
        }
        std::string name = macro.name;
        if (name.empty()) {
            // name the macro after the level it was recorded on
            std::string base = levelName;
            if (auto pl = PlayLayer::get(); pl && pl->m_level) {
                base = std::string(pl->m_level->m_levelName);
            }
            base = sanitizeName(base);
            if (base.empty()) {
                auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
                std::tm tmv{};
#ifdef GEODE_IS_WINDOWS
                localtime_s(&tmv, &now);
#else
                localtime_r(&now, &tmv);
#endif
                char buf[48];
                std::strftime(buf, sizeof(buf), "auto_%Y%m%d_%H%M%S", &tmv);
                base = buf;
            }
            // never overwrite an older take: Level, Level_2, Level_3 ...
            name = base;
            for (int n = 2; n < 1000; ++n) {
                std::error_code ec;
                if (!std::filesystem::exists(macroDir() + "/" + name + ".echo", ec)) {
                    break;
                }
                name = base + "_" + std::to_string(n);
            }
            macro.name = name;
        }
        (void)utils::file::createDirectoryAll(macroDir());
        auto res = macro.save(macroDir() + "/" + name + ".echo");
        if (res.isErr()) {
            log::warn("Auto-save failed: {}", res.unwrapErr());
        }
        else {
            log::info("Saved macro {}", name);
        }
    }

    void State::onLevelEnd(bool quitting) {
        if (mode == Mode::Record) {
            autoSave();
            if (quitting) {
                mode = Mode::Idle;
            }
        }
        else if (mode == Mode::Replay && quitting) {
            mode = Mode::Idle;
        }
        stepRequested = false;
        if (quitting) {
            stepper = false;
        }
    }

    std::string State::statusText() const {
        std::string text;
        switch (mode) {
            case Mode::Idle: text = "Idle"; break;
            case Mode::Record: text = "Recording"; break;
            case Mode::Replay: text = "Replaying"; break;
        }
        text += " | " + std::to_string(macro.inputs.size()) + " inputs";
        if (!macro.name.empty()) {
            text += " | " + macro.name;
        }
        if (stepper) {
            text += " | stepper";
        }
        return text;
    }

    namespace cfg {
        bool flag(char const* key, bool fallback) {
            return Mod::get()->getSavedValue<bool>(key, fallback);
        }
        void setFlag(char const* key, bool value) {
            Mod::get()->setSavedValue<bool>(key, value);
        }
        double number(char const* key, double fallback) {
            return Mod::get()->getSavedValue<double>(key, fallback);
        }
        void setNumber(char const* key, double value) {
            Mod::get()->setSavedValue<double>(key, value);
        }
    }

    // ---- Premium / license -------------------------------------------------
    // Codes look like ECHO-AAAA-BBBB-CCCC-DDDD: AAAABBBB is an id, CCCCDDDD is the first
    // 8 hex digits of sha256(kSecret + ":" + id). Generate codes with tools/gen_code.py
    // (it must use the same secret). CHANGE kSecret before you release.
    static constexpr char kSecret[] = "echobot-change-this-secret";

    static std::optional<bool> s_premium;

    static bool codeValid(std::string code) {
        code.erase(std::remove_if(code.begin(), code.end(), [](unsigned char c) { return std::isspace(c); }), code.end());
        for (auto& c : code) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (code.size() != 24 || code.rfind("ECHO-", 0) != 0 || code[9] != '-' || code[14] != '-' || code[19] != '-') {
            return false;
        }
        std::string id = code.substr(5, 4) + code.substr(10, 4);
        std::string tag = code.substr(15, 4) + code.substr(20, 4);
        for (char c : id + tag) {
            if (!std::isxdigit(static_cast<unsigned char>(c))) {
                return false;
            }
        }
        std::string want = geode::sha256(std::string(kSecret) + ":" + id).toString().substr(0, 8);
        for (auto& c : want) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return want == tag;
    }

    bool isPremium() {
        if (!s_premium) {
            s_premium = codeValid(Mod::get()->getSavedValue<std::string>("license", ""));
        }
        return *s_premium;
    }

    bool activateCode(std::string const& code) {
        if (!codeValid(code)) {
            return false;
        }
        Mod::get()->setSavedValue<std::string>("license", code);
        s_premium = true;
        return true;
    }

    void removeCode() {
        Mod::get()->setSavedValue<std::string>("license", "");
        s_premium = false;
    }

    double effectiveSpeed() {
        if (!cfg::flag("speed-on")) {
            return 1.0;
        }
        // macros always play back at normal speed, whatever speed they were recorded at
        if (State::get().mode == Mode::Replay || WindowCounter::get().active) {
            return 1.0;
        }
        double speed = cfg::number("speed-val", 1.0);
        if (!(speed >= 0.01)) {
            speed = 0.01;
        }
        if (speed > 100.0) {
            speed = 100.0;
        }
        return speed;
    }

    void applySettings() {
        // the speedhack itself lives in the CCScheduler::update hook (main.cpp); make sure no
        // older time scale is left on the scheduler
        if (auto scheduler = CCDirector::get()->getScheduler()) {
            scheduler->setTimeScale(1.f);
        }

        // FPS bypass
        static bool fpsApplied = false;
        static double originalInterval = 0.0;
        static float originalTarget = 0.f;
        auto director = CCDirector::get();
        auto gm = GameManager::get();

        if (cfg::flag("fps-on")) {
            double fps = cfg::number("fps-val", 60.0);
            if (fps < 1.0) {
                fps = 1.0;
            }
            if (fps > 1000.0) {
                fps = 1000.0;
            }
            if (!fpsApplied) {
                fpsApplied = true;
                originalInterval = director->getAnimationInterval();
                originalTarget = gm ? gm->m_customFPSTarget : 0.f;
            }
            if (gm) {
                gm->m_customFPSTarget = static_cast<float>(fps);
            }
            GEODE_DESKTOP(PlatformToolbox::toggleVerticalSync(false);)
            director->setAnimationInterval(1.0 / fps);
        }
        else if (fpsApplied) {
            fpsApplied = false;
            if (gm) {
                gm->m_customFPSTarget = originalTarget;
            }
            if (originalInterval > 0.0) {
                director->setAnimationInterval(originalInterval);
            }
        }
    }

}
