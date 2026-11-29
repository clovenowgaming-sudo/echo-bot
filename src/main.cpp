#include "Echo.hpp"
#include "EchoPopup.hpp"
#include "Pathfinder.hpp"
#include "Sim.hpp"
#include "Visuals.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

#include <chrono>
#include <cmath>
#include <deque>

using namespace geode::prelude;
using namespace echo;

namespace {
    // real-time click log for the CPS / Clicks labels
    std::deque<double> g_clicks;
    int g_clickCount = 0;
    int g_cpsMax = 0;
    double g_firstClick = 0.0;

    double nowSec() {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }
}

namespace echo {
    void openMenu() {
        if (auto popup = EchoPopup::create()) {
            popup->show();
        }
    }
}

// ---------------------------------------------------------------------------
// Core: record + replay + frame stepper.
//
// Geometry Dash 2.2 runs its physics at a fixed 240 ticks per second. Every
// recorded input is stored with the tick it happened on and the index of the
// processCommands call inside that tick, so a replay re-creates the exact same
// button events no matter what FPS / speedhack is active.
// ---------------------------------------------------------------------------

class $modify(EchoGameLayer, GJBaseGameLayer) {
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& s = State::get();

        if (State::isActiveLayer(this)) {
            s.advanceClock(this);

            if (sim::running()) {
                // Pathfinder / trajectory: set the button to the state wanted for this tick
                if (sim::held() != sim::wanted()) {
                    s.injecting = true;
                    GJBaseGameLayer::handleButton(sim::wanted(), 1, true);
                    s.injecting = false;
                    sim::setHeld(sim::wanted());
                    sim::noteApplied(s.curTick, s.curSub, sim::wanted());
                }
            }

            if (s.mode == Mode::Replay) {
                auto const& inputs = s.macro.inputs;
                s.injecting = true;
                while (s.playIndex < inputs.size()) {
                    auto const& in = inputs[s.playIndex];
                    bool due = in.frame < s.curTick || (in.frame == s.curTick && in.sub <= s.curSub);
                    if (!due) {
                        break;
                    }
                    s.playIndex++;
                    GJBaseGameLayer::handleButton(in.down, in.button, !in.player2);
                }
                s.injecting = false;
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& s = State::get();

        // while the Pathfinder drives the level, real input is ignored
        if (!s.injecting && !sim::running() && Pathfinder::get().active() && State::isActiveLayer(this)) {
            return;
        }

        if (down && !sim::running() && State::isActiveLayer(this)) {
            if (g_clickCount == 0) {
                g_firstClick = nowSec();
            }
            g_clicks.push_back(nowSec());
            g_clickCount++;
        }

        if (State::isActiveLayer(this) && !s.injecting && !sim::running()) {
            if (s.mode == Mode::Replay) {
                if (Mod::get()->getSettingValue<bool>("ignore-input")) {
                    return;
                }
            }
            else if (s.mode == Mode::Record) {
                Input in;
                in.frame = s.curTick;
                in.sub = s.curSub;
                in.button = button;
                in.down = down;
                in.player2 = !isPlayer1;
                s.macro.inputs.push_back(in);
            }
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Show Hitboxes: force the game's own debug drawing on (and its node visible).
    void updateDebugDraw() {
        if (sim::running()) {
            return;   // purely visual, skip it while simulating
        }
        if (cfg::flag("hitboxes") && State::isActiveLayer(this)) {
            m_isDebugDrawEnabled = true;
            if (m_debugDrawNode) {
                m_debugDrawNode->setVisible(true);
            }
        }
        GJBaseGameLayer::updateDebugDraw();
    }

    void shakeCamera(float duration, float strength, float interval) {
        if (cfg::flag("no-shake")) {
            return;
        }
        GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }

    // Experimental TPS bypass: rescales the physics step (GD default is 240 TPS).
    double getModifiedDelta(float dt) {
        double d = GJBaseGameLayer::getModifiedDelta(dt);
        if (cfg::flag("tps-on") && State::isActiveLayer(this)) {
            double tps = cfg::number("tps-val", 240.0);
            if (tps < 1.0) tps = 1.0;
            if (tps > 20000.0) tps = 20000.0;
            d *= 240.0 / tps;
        }
        return d;
    }

    void toggleFlipped(bool flip, bool noEffects) {
        if (cfg::flag("no-mirror")) {
            return;
        }
        GJBaseGameLayer::toggleFlipped(flip, noEffects);
    }

    void update(float dt) {
        auto& s = State::get();

        // a simulated tick (Pathfinder / trajectory): run the real update
        if (sim::running()) {
            GJBaseGameLayer::update(dt);
            return;
        }
        // while the Pathfinder searches, the game is driven from the scheduler hook instead
        if (Pathfinder::get().active() && State::isActiveLayer(this)) {
            return;
        }

        if (s.stepper && State::isActiveLayer(this)) {
            if (!s.stepRequested) {
                return;
            }
            s.stepRequested = false;

            float warp = m_gameState.m_timeWarp;
            if (!(warp > 0.f)) {
                warp = 1.f;
            }
            // exactly one 1/240s tick (slightly more than one so rounding can't give zero)
            m_extraDelta = 0.0;
            GJBaseGameLayer::update((1.f / 240.f) * 1.0001f / warp);
            m_extraDelta = 0.0;
            return;
        }

        GJBaseGameLayer::update(dt);
    }
};

class $modify(EchoPlayLayer, PlayLayer) {
    void resetLevel() {
        // ignore the game's own delayed respawn while the Pathfinder is running
        if (Pathfinder::get().active() && !Pathfinder::get().resetAllowed()) {
            return;
        }
        PlayLayer::resetLevel();

        auto& s = State::get();
        s.resetClock();
        uint32_t tick = State::tickOf(this);
        if (s.mode == Mode::Record) {
            s.macro.truncateFrom(tick);
        }
        else if (s.mode == Mode::Replay) {
            s.playIndex = s.macro.indexAtOrAfter(tick);
        }
    }

    void levelComplete() {
        if (sim::running()) {
            sim::flagCompleted();
            return;
        }
        PlayLayer::levelComplete();
        State::get().onLevelEnd(false);
    }

    void onQuit() {
        Pathfinder::get().abort();
        visuals::clearAll();
        State::get().onLevelEnd(true);
        PlayLayer::onQuit();
    }

    struct Fields {
        CCLabelBMFont* watermark = nullptr;
        CCLabelBMFont* tickLabel = nullptr;
        CCLabelBMFont* recLabel = nullptr;
        CCLabelBMFont* info = nullptr;
        bool hidAttempts = false;
        bool hidProgress = false;
        bool hidPercent = false;
        double fpsT0 = 0.0;
        unsigned fpsF0 = 0;
        double fps = 0.0;
        std::string lastInfo;
    };

    CCLabelBMFont* makeLabel(char const* text, CCNode* parent, CCPoint pos, float scale) {
        auto label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setScale(scale);
        label->setPosition(pos);
        label->setOpacity(127);   // 50% opacity
        label->setVisible(false);
        parent->addChild(label, 50);
        return label;
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        State::get().resetClock();
        if (m_level) {
            State::get().levelName = std::string(m_level->m_levelName);
        }

        // labels live in the same node as the percentage label, right below it
        CCNode* parent = nullptr;
        CCPoint base = {CCDirector::get()->getWinSize().width / 2.f, CCDirector::get()->getWinSize().height - 12.f};
        if (m_percentageLabel && m_percentageLabel->getParent()) {
            parent = m_percentageLabel->getParent();
            base = m_percentageLabel->getPosition();
        }
        else if (m_uiLayer) {
            parent = m_uiLayer;
        }
        else {
            parent = this;
        }

        m_fields->watermark = makeLabel("EchoBot", parent, {base.x, base.y - 16.f}, 0.4f);
        m_fields->tickLabel = makeLabel("Tick 0", parent, {base.x, base.y - 30.f}, 0.35f);
        m_fields->recLabel = makeLabel("REC", parent, {base.x, base.y - 16.f}, 0.4f);
        m_fields->recLabel->setColor({255, 70, 70});

        // info block (FPS, CPS, time, ...) in the top-left corner
        g_clicks.clear();
        g_clickCount = 0;
        g_cpsMax = 0;
        g_firstClick = 0.0;
        auto info = CCLabelBMFont::create("", "bigFont.fnt");
        info->setAnchorPoint({0.f, 1.f});
        info->setScale(0.4f);
        info->setOpacity(127);
        info->setPosition({6.f, CCDirector::get()->getWinSize().height - 6.f});
        info->setVisible(false);
        (m_uiLayer ? static_cast<CCNode*>(m_uiLayer) : static_cast<CCNode*>(this))->addChild(info, 50);
        m_fields->info = info;

        if (cfg::flag("hitboxes")) {
            this->updateDebugDrawSettings();
        }
    }

    void updateDebugDrawSettings() {
        PlayLayer::updateDebugDrawSettings();
        if (cfg::flag("hitboxes")) {
            m_isDebugDrawEnabled = true;
            if (m_debugDrawNode) {
                m_debugDrawNode->setVisible(true);
            }
        }
    }

    // Eclipse-style HUD block. Called from postUpdate.
    void updateInfo() {
        auto* f = m_fields.self();
        double t = nowSec();
        // real frame rate: rendered frames counted by the director over a half second window
        unsigned frames = CCDirector::get()->getTotalFrames();
        if (f->fpsT0 <= 0.0 || frames < f->fpsF0) {
            f->fpsT0 = t;
            f->fpsF0 = frames;
        }
        else if (t - f->fpsT0 >= 0.5) {
            f->fps = static_cast<double>(frames - f->fpsF0) / (t - f->fpsT0);
            f->fpsT0 = t;
            f->fpsF0 = frames;
        }
        while (!g_clicks.empty() && g_clicks.front() < t - 1.0) {
            g_clicks.pop_front();
        }

        std::string txt;
        auto add = [&](std::string const& line) {
            if (!txt.empty()) {
                txt += '\n';
            }
            txt += line;
        };

        g_cpsMax = std::max(g_cpsMax, static_cast<int>(g_clicks.size()));
        if (cfg::flag("lbl-fps")) add(fmt::format("FPS: {}", static_cast<int>(std::lround(f->fps))));
        if (cfg::flag("lbl-cps")) {
            double span = g_clickCount > 0 ? std::max(1.0, t - g_firstClick) : 1.0;
            add(fmt::format("{}/{}/{} CPS", g_clicks.size(), static_cast<int>(std::lround(g_clickCount / span)), g_cpsMax));
        }
        if (cfg::flag("lbl-clicks")) add(fmt::format("Clicks: {}", g_clickCount));
        if (cfg::flag("lbl-attempts")) add(fmt::format("ATT {}", m_attempts));
        if (cfg::flag("lbl-time")) {
            double sec = static_cast<double>(State::tickOf(this)) / 240.0;
            add(fmt::format("{:02}:{:05.2f}", static_cast<int>(sec) / 60, std::fmod(sec, 60.0)));
        }
        if (m_level) {
            if (cfg::flag("lbl-level")) add(fmt::format("{}", std::string(m_level->m_levelName)));
            if (cfg::flag("lbl-id")) add(fmt::format("ID: {}", m_level->m_levelID.value()));
        }
        if (cfg::flag("lbl-cheat")) {
            std::string c;
            auto tag = [&](bool on, char const* name) {
                if (on) {
                    c += c.empty() ? "" : ", ";
                    c += name;
                }
            };
            tag(cfg::flag("noclip"), "Noclip");
            tag(cfg::flag("speed-on"), "Speed");
            tag(cfg::flag("fps-on"), "FPS");
            tag(cfg::flag("safe-mode"), "Safe");
            tag(State::get().stepper, "Step");
            if (!c.empty()) add(c);
        }

        if (f->info) {
            f->info->setVisible(!txt.empty());
            if (txt != f->lastInfo) {
                f->lastInfo = txt;
                f->info->setString(txt.c_str());
            }
        }

        // HUD hiding (only touches what we hid ourselves, so the game's own settings survive)
        auto hide = [](CCNode* node, bool want, bool& did) {
            if (!node) return;
            if (want) {
                node->setVisible(false);
                did = true;
            }
            else if (did) {
                node->setVisible(true);
                did = false;
            }
        };
        hide(m_attemptLabel, cfg::flag("hide-attempts"), f->hidAttempts);
        hide(m_progressBar, cfg::flag("hide-progress"), f->hidProgress);
        hide(m_percentageLabel, cfg::flag("hide-percent"), f->hidPercent);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (sim::running()) {
            return;
        }
        this->updateInfo();
        visuals::updateTrail(this);

        auto& s = State::get();
        if (m_fields->watermark) {
            m_fields->watermark->setVisible(s.mode == Mode::Replay && (cfg::flag("wm", true) || !isPremium()));
        }
        if (m_fields->recLabel) {
            m_fields->recLabel->setVisible(s.mode == Mode::Record && cfg::flag("rec-label", true));
        }
        if (m_fields->tickLabel) {
            bool show = cfg::flag("tick-label");
            m_fields->tickLabel->setVisible(show);
            if (show) {
                m_fields->tickLabel->setString(fmt::format("Tick {}", State::tickOf(this)).c_str());
            }
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (sim::running()) {
            sim::flagDied();
            return;
        }
        if (cfg::flag("noclip") && object != m_anticheatSpike) {
            return;
        }
        PlayLayer::destroyPlayer(player, object);
    }
};

class $modify(EchoGameLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (cfg::flag("safe-mode")) {
            return;
        }
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

class $modify(EchoPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        menu->setID("echo-menu"_spr);

        auto spr = ButtonSprite::create("Echo", "bigFont.fnt", "GJ_button_01.png", 0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(EchoPauseLayer::onEchoButton));
        btn->setPosition({52.f, 24.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onEchoButton(CCObject*) {
        openMenu();
    }
};

class $modify(EchoGameManager, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (cfg::flag("icon-bypass")) {
            return true;
        }
        return GameManager::isIconUnlocked(id, type);
    }

    bool isColorUnlocked(int id, UnlockType type) {
        if (cfg::flag("icon-bypass")) {
            return true;
        }
        return GameManager::isColorUnlocked(id, type);
    }
};

class $modify(EchoStatsManager, GameStatsManager) {
    bool isItemUnlocked(UnlockType type, int id) {
        if (cfg::flag("icon-bypass")) {
            return true;
        }
        return GameStatsManager::isItemUnlocked(type, id);
    }
};

class $modify(EchoPlayerObject, PlayerObject) {
    void playDeathEffect() {
        if (cfg::flag("no-death-fx")) {
            return;
        }
        PlayerObject::playDeathEffect();
    }
};

// Speedhack: scale the time every scheduled update sees. Doing it here (instead of setting a
// time scale once) keeps it working even if the game resets the scheduler.
class $modify(EchoScheduler, CCScheduler) {
    void update(float dt) {
        CCScheduler::update(dt * static_cast<float>(effectiveSpeed()));

        // Pathfinder and trajectory run here, after the game finished its own frame
        if (auto pl = PlayLayer::get()) {
            if (Pathfinder::get().active()) {
                Pathfinder::get().drive(pl);
            }
            else {
                visuals::updateTrajectory(pl);
            }
        }
        else if (Pathfinder::get().active()) {
            Pathfinder::get().abort();
        }
    }
};

// Applies FPS once the main menu (and therefore the director) exists.
class $modify(EchoMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }
        static bool applied = false;
        if (!applied) {
            applied = true;
            applySettings();
        }
        return true;
    }
};

$on_mod(Loaded) {
    listenForKeybindSettingPresses("key-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            openMenu();
        }
        return false;
    });
    listenForKeybindSettingPresses("key-record", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            State::get().toggleRecord();
        }
        return false;
    });
    listenForKeybindSettingPresses("key-replay", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            State::get().toggleReplay();
        }
        return false;
    });
    listenForKeybindSettingPresses("key-stepper", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && State::inLevel()) {
            State::get().toggleStepper();
        }
        return false;
    });
    listenForKeybindSettingPresses("key-step", [](Keybind const&, bool down, bool, double) {
        // holding the key keeps stepping (repeat events included)
        if (down && State::inLevel()) {
            State::get().requestStep();
        }
        return false;
    });
}
