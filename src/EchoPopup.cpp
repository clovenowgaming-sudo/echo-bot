#include "EchoPopup.hpp"
#include "Echo.hpp"
#include "Formats.hpp"
#include "Pathfinder.hpp"

#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/binding/PauseLayer.hpp>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace geode::prelude;

namespace echo {

    static constexpr float kW = 440.f;
    static constexpr float kH = 280.f;
    static constexpr float kRowTop = kH - 62.f;
    static constexpr float kRowStep = 25.f;
    static constexpr float kLeftX = 36.f;
    static constexpr float kRightX = kW / 2.f + 14.f;

    static char const* const kTabNames[] = {"Global", "Player", "Level", "Labels", "Code", "Config", "Path"};
    static constexpr int kTabCount = 7;
    static int s_lastTab = 0;

    static Feature const kPlayerFeatures[] = {
        {"icon-bypass", "Icon Bypass", false, nullptr},
        {"noclip", "Noclip", false, nullptr},
        {"no-death-fx", "No Death Effect", false, nullptr},
        {"safe-mode", "Safe Mode", false, nullptr},
    };
    static Feature const kLevelFeatures[] = {
        {"no-shake", "No Camera Shake", false, nullptr},
        {"no-mirror", "No Mirror Portal", false, nullptr},
        {"hitboxes", "Show Hitboxes", false, nullptr},
        {"hide-attempts", "Hide Attempts", false, nullptr},
        {"hide-progress", "Hide Progress Bar", false, nullptr},
        {"hide-percent", "Hide Percentage", false, nullptr},
    };
    static Feature const kLabelFeatures[] = {
        {"wm", "Watermark", true, nullptr},
        {"rec-label", "REC Label", true, nullptr},
        {"tick-label", "Tick Count", false, nullptr},
        {"lbl-fps", "FPS", false, nullptr},
        {"lbl-cps", "CPS", false, nullptr},
        {"lbl-clicks", "Clicks", false, nullptr},
        {"lbl-attempts", "Attempts", false, nullptr},
        {"lbl-time", "Level Time", false, nullptr},
        {"lbl-level", "Level Name", false, nullptr},
        {"lbl-id", "Level ID", false, nullptr},
        {"lbl-cheat", "Cheat Label", false, nullptr},
    };

    static float rowY(float row) {
        return kRowTop - kRowStep * row;
    }

    // ------------------------------------------------------- liquid glass (blue) look

    static constexpr ccColor3B kGlassText = {215, 235, 255};

    static NineSlice* glassSlice(CCSize size, ccColor3B color, GLubyte opacity) {
        auto s = NineSlice::create("square02b_001.png", {0.f, 0.f, 80.f, 80.f});
        s->setContentSize(size);
        s->setAnchorPoint({0.5f, 0.5f});
        s->setColor(color);
        s->setOpacity(opacity);
        return s;
    }

    // Frosted blue glass: soft glow, bright rim, tinted body and a glossy sheen on the top half.
    static void applyGlass(CCNode* layer, NineSlice* bg, CCSize size) {
        CCPoint mid = {size.width / 2.f, size.height / 2.f};

        auto glow = glassSlice({size.width + 12.f, size.height + 12.f}, {70, 150, 255}, 50);
        glow->setPosition(mid);
        layer->addChild(glow, -6);

        auto rim = glassSlice({size.width + 3.f, size.height + 3.f}, {200, 230, 255}, 150);
        rim->setPosition(mid);
        layer->addChild(rim, -5);

        bg->setColor({18, 52, 140});
        bg->setOpacity(205);
        bg->setZOrder(-4);

        auto sheen = glassSlice({size.width - 14.f, size.height * 0.40f}, {255, 255, 255}, 34);
        sheen->setPosition({mid.x, size.height - 7.f - size.height * 0.20f});
        layer->addChild(sheen, -3);

        auto glowLow = glassSlice({size.width - 14.f, size.height * 0.30f}, {60, 140, 255}, 40);
        glowLow->setPosition({mid.x, 7.f + size.height * 0.15f});
        layer->addChild(glowLow, -3);
    }

    // Glass pill button. `bright` = highlighted (selected tab / primary action).
    static CCNode* makeSprite(char const* text, float scale, bool bright = true) {
        auto label = CCLabelBMFont::create(text, "bigFont.fnt");
        float ts = scale * 0.75f;
        label->setScale(ts);
        float w = std::max(label->getContentSize().width * ts + 34.f * scale, 38.f * scale);
        float h = 58.f * scale;

        auto node = CCNode::create();
        node->setContentSize({w, h});
        node->setAnchorPoint({0.5f, 0.5f});
        CCPoint mid = {w / 2.f, h / 2.f};

        auto rim = glassSlice({w, h}, {210, 235, 255}, bright ? 190 : 110);
        rim->setPosition(mid);
        node->addChild(rim, 0);

        auto body = glassSlice({w - 2.f, h - 2.f}, bright ? ccColor3B{60, 150, 255} : ccColor3B{30, 70, 165}, bright ? 235 : 160);
        body->setPosition(mid);
        node->addChild(body, 1);

        auto sheen = glassSlice({w - 8.f, (h - 2.f) * 0.44f}, {255, 255, 255}, bright ? 70 : 40);
        sheen->setPosition({mid.x, h - 1.f - (h - 2.f) * 0.25f});
        node->addChild(sheen, 2);

        label->setColor({255, 255, 255});
        label->setPosition(mid);
        node->addChild(label, 3);
        return node;
    }

    static CCNode* makeCheck(bool on) {
        constexpr float s = 22.f;
        auto node = CCNode::create();
        node->setContentSize({s, s});
        node->setAnchorPoint({0.5f, 0.5f});
        CCPoint mid = {s / 2.f, s / 2.f};

        auto rim = glassSlice({s, s}, {210, 235, 255}, on ? 200 : 120);
        rim->setPosition(mid);
        node->addChild(rim, 0);
        auto body = glassSlice({s - 2.f, s - 2.f}, on ? ccColor3B{70, 165, 255} : ccColor3B{25, 55, 130}, on ? 240 : 140);
        body->setPosition(mid);
        node->addChild(body, 1);
        auto sheen = glassSlice({s - 6.f, (s - 2.f) * 0.42f}, {255, 255, 255}, on ? 75 : 35);
        sheen->setPosition({mid.x, s - 1.f - (s - 2.f) * 0.24f});
        node->addChild(sheen, 2);

        if (on) {
            auto tick = CCDrawNode::create();
            tick->drawSegment({5.5f, 11.f}, {9.5f, 6.5f}, 1.5f, {1.f, 1.f, 1.f, 1.f});
            tick->drawSegment({9.5f, 6.5f}, {16.5f, 16.f}, 1.5f, {1.f, 1.f, 1.f, 1.f});
            node->addChild(tick, 3);
        }
        return node;
    }

    // ---------------------------------------------------------------- EchoPopup

    EchoPopup* EchoPopup::create() {
        auto ret = new EchoPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EchoPopup::init() {
        if (!Popup::init(kW, kH, "square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            return false;
        }
        this->setTitle("Echo");
        applyGlass(m_mainLayer, m_bgSprite, {kW, kH});
        m_title->setColor(kGlassText);

        m_status = CCLabelBMFont::create("", "chatFont.fnt");
        m_status->setScale(0.6f);
        m_status->setPosition({kW / 2.f, kH - 40.f});
        m_mainLayer->addChild(m_status);

        // thin separator above the tab bar
        auto line = CCLayerColor::create({170, 210, 255, 90}, kW - 40.f, 1.f);
        line->setPosition({20.f, 48.f});
        m_mainLayer->addChild(line);

        m_tab = s_lastTab;
        this->buildTabBar();
        this->showTab(m_tab);

        this->schedule(schedule_selector(EchoPopup::tick), 0.25f);
        return true;
    }

    void EchoPopup::buildTabBar() {
        if (m_tabBar) {
            m_tabBar->removeFromParent();
            m_tabBar = nullptr;
        }
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);
        m_tabBar = menu;

        float const slot = (kW - 24.f) / static_cast<float>(kTabCount);
        for (int i = 0; i < kTabCount; ++i) {
            auto btn = CCMenuItemExt::createSpriteExtra(
                makeSprite(kTabNames[i], 0.34f, i == m_tab),
                [this, i](CCMenuItemSpriteExtra*) {
                    // rebuild on the next frame so the pressed button isn't destroyed mid-click
                    Loader::get()->queueInMainThread([self = Ref<EchoPopup>(this), i]() { self->showTab(i); });
                }
            );
            btn->setPosition({12.f + slot * (static_cast<float>(i) + 0.5f), 26.f});
            menu->addChild(btn);
        }
    }

    void EchoPopup::showTab(int tab) {
        m_tab = tab;
        s_lastTab = tab;

        m_recordToggle = nullptr;
        m_replayToggle = nullptr;
        m_stepperToggle = nullptr;
        m_nameInput = nullptr;
        m_pfStatus = nullptr;

        if (m_content) {
            m_content->removeFromParent();
            m_content = nullptr;
        }
        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_content->addChild(menu);

        switch (tab) {
            case 0: this->buildGlobal(menu); break;
            case 1: this->buildPlayer(menu); break;
            case 2: this->buildLevel(menu); break;
            case 3: this->buildLabels(menu); break;
            case 4: this->buildCode(menu); break;
            case 6: this->buildPath(menu); break;
            default: this->buildConfig(menu); break;
        }

        this->buildTabBar();
        this->refresh();
    }

    void EchoPopup::tick(float) {
        this->refresh();
    }

    void EchoPopup::refresh() {
        auto& s = State::get();
        if (m_status) {
            m_status->setString(s.statusText().c_str());
        }
        if (m_recordToggle) m_recordToggle->toggle(s.mode == Mode::Record);
        if (m_replayToggle) m_replayToggle->toggle(s.mode == Mode::Replay);
        if (m_stepperToggle) m_stepperToggle->toggle(s.stepper);
        if (m_pfStatus) {
            m_pfStatus->setString(Pathfinder::get().status().c_str());
            m_pfStatus->limitLabelWidth(kW - 40.f, 0.5f, 0.25f);
        }
    }

    CCMenuItemToggler* EchoPopup::addToggle(
        CCMenu* menu, char const* label, CCPoint pos, bool on, Function<void(bool)> onChange
    ) {
        auto toggler = CCMenuItemExt::createToggler(
            makeCheck(true), makeCheck(false),
            [cb = std::move(onChange)](CCMenuItemToggler* t) mutable {
                // GD reports the state from before the click
                cb(!t->isToggled());
            }
        );
        toggler->setPosition(pos);
        toggler->toggle(on);
        menu->addChild(toggler);

        auto text = CCLabelBMFont::create(label, "bigFont.fnt");
        text->setAnchorPoint({0.f, 0.5f});
        text->setScale(0.4f);
        text->setColor(kGlassText);
        text->setPosition({pos.x + 17.f, pos.y});
        m_content->addChild(text);
        return toggler;
    }

    CCMenuItemSpriteExtra* EchoPopup::addButton(
        CCMenu* menu, char const* text, CCPoint pos, float scale, Function<void()> onClick
    ) {
        auto btn = CCMenuItemExt::createSpriteExtra(
            makeSprite(text, scale),
            [cb = std::move(onClick)](CCMenuItemSpriteExtra*) mutable { cb(); }
        );
        btn->setPosition(pos);
        menu->addChild(btn);
        return btn;
    }

    TextInput* EchoPopup::addNumberInput(
        CCMenu*, CCPoint pos, float width, char const* placeholder, double value,
        Function<void(double)> onChange
    ) {
        auto input = TextInput::create(width, placeholder);
        input->setFilter("0123456789.");
        input->setMaxCharCount(8);
        input->setScale(0.8f);
        input->setPosition(pos);
        input->setString(fmt::format("{}", value));
        input->setCallback([cb = std::move(onChange)](std::string const& text) mutable {
            if (text.empty()) {
                return;
            }
            char* end = nullptr;
            double v = std::strtod(text.c_str(), &end);
            if (end != text.c_str() && v > 0.0) {
                cb(v);
            }
        });
        m_content->addChild(input);
        return input;
    }

    // ------------------------------------------------------------------ tabs

    void EchoPopup::buildGlobal(CCMenu* menu) {
        auto& s = State::get();

        // row 0: record / replay
        m_recordToggle = this->addToggle(menu, "Record", {kLeftX, rowY(0)}, s.mode == Mode::Record,
            [this](bool) { State::get().toggleRecord(); this->refresh(); });
        m_replayToggle = this->addToggle(menu, "Replay", {kRightX, rowY(0)}, s.mode == Mode::Replay,
            [this](bool) { State::get().toggleReplay(); this->refresh(); });

        // row 1: frame stepper
        m_stepperToggle = this->addToggle(menu, "Frame Step", {kLeftX, rowY(1)}, s.stepper,
            [this](bool) { State::get().toggleStepper(); this->refresh(); });
        this->addButton(menu, "Step Frame", {kRightX + 70.f, rowY(1)}, 0.4f,
            []() { State::get().requestStep(); });

        // row 2: speedhack
        this->addToggle(menu, "Speedhack", {kLeftX, rowY(2)}, cfg::flag("speed-on"),
            [](bool on) { cfg::setFlag("speed-on", on); applySettings(); });
        this->addNumberInput(menu, {kRightX + 70.f, rowY(2)}, 120.f, "Speed",
            cfg::number("speed-val", 1.0),
            [](double v) { cfg::setNumber("speed-val", v); applySettings(); });

        // row 3: FPS bypass
        this->addToggle(menu, "FPS Bypass", {kLeftX, rowY(3)}, cfg::flag("fps-on"),
            [](bool on) { cfg::setFlag("fps-on", on); applySettings(); });
        this->addNumberInput(menu, {kRightX + 70.f, rowY(3)}, 120.f, "FPS",
            cfg::number("fps-val", 60.0),
            [](double v) { cfg::setNumber("fps-val", v); applySettings(); });

        // row 4: TPS bypass (experimental)
        this->addToggle(menu, "TPS Bypass", {kLeftX, rowY(4)}, cfg::flag("tps-on"),
            [](bool on) { cfg::setFlag("tps-on", on); });
        this->addNumberInput(menu, {kRightX + 70.f, rowY(4)}, 120.f, "TPS",
            cfg::number("tps-val", 240.0),
            [](double v) { cfg::setNumber("tps-val", v); });

        // row 5: macro name + save
        m_nameInput = TextInput::create(200.f, "Macro name");
        m_nameInput->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_- ");
        m_nameInput->setMaxCharCount(32);
        m_nameInput->setScale(0.8f);
        m_nameInput->setPosition({kW / 2.f - 50.f, rowY(5)});
        if (!s.macro.name.empty()) {
            m_nameInput->setString(s.macro.name);
        }
        m_content->addChild(m_nameInput);

        this->addButton(menu, "Save", {kW - 70.f, rowY(5)}, 0.45f, [this]() {
            auto& st = State::get();
            auto name = sanitizeName(m_nameInput->getString());
            if (name.empty()) {
                notify("Enter a macro name first", true);
                return;
            }
            if (st.macro.inputs.empty()) {
                notify("Nothing to save", true);
                return;
            }
            (void)utils::file::createDirectoryAll(macroDir());
            auto res = st.macro.save(macroDir() + "/" + name + ".echo");
            if (res.isErr()) {
                notify("Save failed: " + res.unwrapErr(), true);
                return;
            }
            st.macro.name = name;
            notify("Saved " + name);
            this->refresh();
        });

        // row 6: load / clear / edit / convert
        this->addButton(menu, "Edit", {kW * 0.62f, rowY(6)}, 0.4f, []() {
            if (auto popup = EchoEditPopup::create()) {
                popup->show();
            }
        });
        this->addButton(menu, "Convert", {kW * 0.87f, rowY(6)}, 0.4f, []() {
            if (auto popup = EchoConvertPopup::create()) {
                popup->show();
            }
        });
        this->addButton(menu, "Load", {kW * 0.13f, rowY(6)}, 0.4f, []() {
            if (auto popup = EchoLoadPopup::create()) {
                popup->show();
            }
        });
        this->addButton(menu, "Clear", {kW * 0.38f, rowY(6)}, 0.4f, [this]() {
            State::get().clearMacro();
            notify("Macro cleared");
            this->refresh();
        });
    }

    void EchoPopup::buildList(CCMenu* menu, Feature const* list, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            auto const& f = list[i];
            // long lists (the Labels tab) use three columns so everything fits above the tab bar
            size_t cols = count > 12 ? 3 : 2;
            static constexpr float kCol3[3] = {18.f, 154.f, 290.f};
            float x = cols == 3 ? kCol3[i % 3] : (i % 2 == 0 ? kLeftX : kRightX);
            int row = static_cast<int>(i / cols);
            bool locked = std::string_view(f.key) == "wm" && !isPremium();
            this->addToggle(menu, f.label, {x, rowY(row)}, locked ? true : cfg::flag(f.key, f.def),
                [this, key = f.key, cb = f.onChange](bool on) {
                    if (std::string_view(key) == "wm" && !on && !isPremium()) {
                        // the watermark can only be turned off with a valid code
                        cfg::setFlag(key, true);
                        Loader::get()->queueInMainThread([self = Ref<EchoPopup>(this)]() {
                            self->showTab(self->m_tab);
                            if (auto p = EchoPremiumPopup::create([self]() { self->showTab(4); })) {
                                p->show();
                            }
                        });
                        return;
                    }
                    cfg::setFlag(key, on);
                    if (cb) {
                        cb(on);
                    }
                });
        }
    }

    void EchoPopup::buildPlayer(CCMenu* menu) {
        this->buildList(menu, kPlayerFeatures, std::size(kPlayerFeatures));

        auto hint = CCLabelBMFont::create(
            "Safe Mode stops progress and percentages from being saved.", "chatFont.fnt"
        );
        hint->setScale(0.5f);
        hint->setOpacity(160);
        hint->setPosition({kW / 2.f, rowY(3)});
        m_content->addChild(hint);
    }

    void EchoPopup::buildLevel(CCMenu* menu) {
        this->buildList(menu, kLevelFeatures, std::size(kLevelFeatures));
    }

    void EchoPopup::buildLabels(CCMenu* menu) {
        this->buildList(menu, kLabelFeatures, std::size(kLabelFeatures));

    }

    void EchoPopup::buildCode(CCMenu* menu) {
        bool premium = isPremium();

        auto state = CCLabelBMFont::create(premium ? "Premium: ACTIVE" : "Premium: not active", "bigFont.fnt");
        state->setScale(0.5f);
        state->setColor(premium ? ccColor3B{90, 255, 120} : ccColor3B{255, 200, 80});
        state->setPosition({kW / 2.f, rowY(0)});
        m_content->addChild(state);

        auto info = CCLabelBMFont::create(
            premium ? "Thank you! The EchoBot watermark can be turned off."
                    : "A code unlocks turning off the EchoBot watermark.",
            "chatFont.fnt"
        );
        info->setScale(0.55f);
        info->setOpacity(190);
        info->setPosition({kW / 2.f, rowY(1)});
        m_content->addChild(info);

        auto input = TextInput::create(260.f, "ECHO-XXXX-XXXX-XXXX-XXXX");
        input->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-");
        input->setMaxCharCount(24);
        input->setPosition({kW / 2.f, rowY(2.5f)});
        m_content->addChild(input);

        this->addButton(menu, "Activate", {kW * 0.32f, rowY(4)}, 0.5f, [this, input]() {
            if (activateCode(input->getString())) {
                notify("Code accepted - premium unlocked");
                Loader::get()->queueInMainThread([self = Ref<EchoPopup>(this)]() { self->showTab(4); });
            }
            else {
                notify("Invalid code", true);
            }
        });
        this->addButton(menu, "Buy a Code", {kW * 0.68f, rowY(4)}, 0.5f, []() {
            web::openLinkInBrowser(kBuyUrl);
        });
        if (premium) {
            this->addButton(menu, "Remove Code", {kW / 2.f, rowY(5.3f)}, 0.4f, [this]() {
                removeCode();
                cfg::setFlag("wm", true);
                notify("Code removed");
                Loader::get()->queueInMainThread([self = Ref<EchoPopup>(this)]() { self->showTab(4); });
            });
        }
    }

    void EchoPopup::buildPath(CCMenu* menu) {
        // row 0: start (simulator) / start (in game) / stop
        this->addButton(menu, "Sim Search", {kW * 0.20f, rowY(0)}, 0.4f, [this]() {
            Pathfinder::get().startSim();
            this->refresh();
        });
        this->addButton(menu, "In-Game", {kW * 0.50f, rowY(0)}, 0.4f, [this]() {
            Pathfinder::get().start();
            this->onClose(nullptr);
        });
        this->addButton(menu, "Stop", {kW * 0.80f, rowY(0)}, 0.4f, [this]() {
            Pathfinder::get().stop(true);
            this->refresh();
        });

        // row 1: live status
        m_pfStatus = CCLabelBMFont::create("Idle", "chatFont.fnt");
        m_pfStatus->setScale(0.5f);
        m_pfStatus->setPosition({kW / 2.f, rowY(1)});
        m_content->addChild(m_pfStatus);

        auto label = [this](char const* text, float x, int row) {
            auto l = CCLabelBMFont::create(text, "bigFont.fnt");
            l->setAnchorPoint({0.f, 0.5f});
            l->setScale(0.3f);
            l->setColor(kGlassText);
            l->setPosition({x, rowY(row)});
            m_content->addChild(l);
        };

        // row 2-3: visuals
        this->addToggle(menu, "Hitbox Trail", {kLeftX, rowY(2)}, cfg::flag("hitbox-trail"),
            [](bool on) { cfg::setFlag("hitbox-trail", on); });
        label("Length", kRightX + 10.f, 2);
        this->addNumberInput(menu, {kRightX + 110.f, rowY(2)}, 70.f, "40",
            cfg::number("trail-len", 40.0), [](double v) { cfg::setNumber("trail-len", v); });

        this->addToggle(menu, "Trajectory", {kLeftX, rowY(3)}, cfg::flag("traj"),
            [](bool on) { cfg::setFlag("traj", on); });
        label("Ticks", kRightX + 10.f, 3);
        this->addNumberInput(menu, {kRightX + 110.f, rowY(3)}, 70.f, "60",
            cfg::number("traj-len", 60.0), [](double v) { cfg::setNumber("traj-len", v); });

        // row 4-5: search settings
        label("Sim time s", kLeftX - 16.f, 4);
        this->addNumberInput(menu, {kLeftX + 110.f, rowY(4)}, 70.f, "60",
            cfg::number("pf-sim-time", 60.0), [](double v) { cfg::setNumber("pf-sim-time", v); });
        label("Lookahead", kRightX + 10.f, 4);
        this->addNumberInput(menu, {kRightX + 110.f, rowY(4)}, 70.f, "40",
            cfg::number("pf-ahead", 40.0), [](double v) { cfg::setNumber("pf-ahead", v); });

        label("Max back", kLeftX - 16.f, 5);
        this->addNumberInput(menu, {kLeftX + 110.f, rowY(5)}, 70.f, "120",
            cfg::number("pf-back", 120.0), [](double v) { cfg::setNumber("pf-back", v); });
        label("Budget ms", kRightX + 10.f, 5);
        this->addNumberInput(menu, {kRightX + 110.f, rowY(5)}, 70.f, "12",
            cfg::number("pf-ms", 12.0), [](double v) { cfg::setNumber("pf-ms", v); });

        // row 6: verify in game
        this->addToggle(menu, "Verify in game after Sim", {kLeftX, rowY(6)}, cfg::flag("pf-verify", true),
            [](bool on) { cfg::setFlag("pf-verify", on); });

        auto hint = CCLabelBMFont::create("Sim = fast, runs on a thread. Lookahead / Max back / Budget apply to the in-game search.", "chatFont.fnt");
        hint->setScale(0.4f);
        hint->setOpacity(170);
        hint->setPosition({kW / 2.f, rowY(6) - 22.f});
        m_content->addChild(hint);
    }

    void EchoPopup::buildConfig(CCMenu* menu) {
        this->addToggle(menu, "Auto-Save Recordings", {kLeftX, rowY(0)},
            Mod::get()->getSettingValue<bool>("auto-save"),
            [](bool on) { Mod::get()->setSettingValue<bool>("auto-save", on); });
        this->addToggle(menu, "Ignore Input During Replay", {kLeftX, rowY(1)},
            Mod::get()->getSettingValue<bool>("ignore-input"),
            [](bool on) { Mod::get()->setSettingValue<bool>("ignore-input", on); });
        this->addButton(menu, "Keybinds", {kW / 2.f, rowY(3)}, 0.5f,
            []() { openSettingsPopup(Mod::get(), false); });
    }

    // --------------------------------------------------------- EchoPremiumPopup

    EchoPremiumPopup* EchoPremiumPopup::create(Function<void()> onHaveCode) {
        auto ret = new EchoPremiumPopup();
        if (ret->init(std::move(onHaveCode))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EchoPremiumPopup::init(Function<void()> onHaveCode) {
        if (!Popup::init(300.f, 170.f, "square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            return false;
        }
        m_onHaveCode = std::move(onHaveCode);
        this->setTitle("Premium Required");
        applyGlass(m_mainLayer, m_bgSprite, {300.f, 170.f});
        m_title->setColor(kGlassText);

        auto text = CCLabelBMFont::create(
            "You need to buy premium\nto turn off the EchoBot watermark.", "bigFont.fnt", 260.f, kCCTextAlignmentCenter
        );
        text->setScale(0.45f);
        text->setPosition({150.f, 100.f});
        m_mainLayer->addChild(text);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);

        auto buy = CCMenuItemExt::createSpriteExtra(makeSprite("Buy a Code", 0.5f), [](CCMenuItemSpriteExtra*) {
            web::openLinkInBrowser(kBuyUrl);
        });
        buy->setPosition({80.f, 42.f});
        menu->addChild(buy);

        auto have = CCMenuItemExt::createSpriteExtra(makeSprite("I Have a Code", 0.5f, false), [this](CCMenuItemSpriteExtra*) {
            auto cb = std::move(m_onHaveCode);
            this->onClose(nullptr);
            if (cb) {
                cb();
            }
        });
        have->setPosition({220.f, 42.f});
        menu->addChild(have);
        return true;
    }

    // ------------------------------------------------------------ EchoLoadPopup

    static constexpr size_t kPerPage = 4;

    EchoLoadPopup* EchoLoadPopup::create() {
        auto ret = new EchoLoadPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EchoLoadPopup::init() {
        if (!Popup::init(kW, kH, "square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            return false;
        }
        this->setTitle("Load Macro");
        applyGlass(m_mainLayer, m_bgSprite, {kW, kH});
        m_title->setColor(kGlassText);
        m_files = listMacros();

        auto nav = CCMenu::create();
        nav->setPosition({0.f, 0.f});
        m_mainLayer->addChild(nav);

        auto prev = CCMenuItemExt::createSpriteExtra(makeSprite("<", 0.45f), [this](CCMenuItemSpriteExtra*) {
            if (m_page > 0) {
                m_page--;
                this->rebuild();
            }
        });
        prev->setPosition({kW * 0.34f, 28.f});
        nav->addChild(prev);

        auto next = CCMenuItemExt::createSpriteExtra(makeSprite(">", 0.45f), [this](CCMenuItemSpriteExtra*) {
            if ((m_page + 1) * kPerPage < m_files.size()) {
                m_page++;
                this->rebuild();
            }
        });
        next->setPosition({kW * 0.66f, 28.f});
        nav->addChild(next);

        m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_pageLabel->setScale(0.45f);
        m_pageLabel->setPosition({kW / 2.f, 28.f});
        m_mainLayer->addChild(m_pageLabel);

        this->rebuild();
        return true;
    }

    void EchoLoadPopup::rebuild() {
        if (m_list) {
            m_list->removeFromParent();
            m_list = nullptr;
        }
        m_list = CCNode::create();
        m_mainLayer->addChild(m_list);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_list->addChild(menu);

        size_t pages = m_files.empty() ? 1 : (m_files.size() + kPerPage - 1) / kPerPage;
        if (m_page >= pages) {
            m_page = pages - 1;
        }
        m_pageLabel->setString(fmt::format("{} / {}", m_page + 1, pages).c_str());

        if (m_files.empty()) {
            auto label = CCLabelBMFont::create("No macros saved yet", "bigFont.fnt");
            label->setScale(0.5f);
            label->setPosition({kW / 2.f, kH / 2.f});
            m_list->addChild(label);
            return;
        }

        size_t begin = m_page * kPerPage;
        size_t end = std::min(m_files.size(), begin + kPerPage);
        float y = kH - 80.f;
        for (size_t i = begin; i < end; ++i) {
            auto label = CCLabelBMFont::create(m_files[i].c_str(), "bigFont.fnt");
            label->setAnchorPoint({0.f, 0.5f});
            label->limitLabelWidth(kW - 190.f, 0.45f, 0.2f);
            label->setPosition({26.f, y});
            m_list->addChild(label);

            auto load = CCMenuItemExt::createSpriteExtra(
                makeSprite("Load", 0.38f), [this, i](CCMenuItemSpriteExtra*) { this->loadFile(i); }
            );
            load->setPosition({kW - 104.f, y});
            menu->addChild(load);

            auto del = CCMenuItemExt::createSpriteExtra(
                makeSprite("Del", 0.38f, false), [this, i](CCMenuItemSpriteExtra*) { this->deleteFile(i); }
            );
            del->setPosition({kW - 46.f, y});
            menu->addChild(del);

            y -= 40.f;
        }
    }

    void EchoLoadPopup::loadFile(size_t index) {
        if (index >= m_files.size()) {
            return;
        }
        auto const file = m_files[index];
        auto res = Macro::load(macroDir() + "/" + file);
        if (res.isErr()) {
            notify("Load failed: " + res.unwrapErr(), true);
            return;
        }
        auto& s = State::get();
        s.macro = std::move(res).unwrap();
        auto dot = file.find_last_of('.');
        s.macro.name = dot == std::string::npos ? file : file.substr(0, dot);
        if (s.mode == Mode::Record) {
            s.mode = Mode::Idle;
        }
        s.playIndex = s.macro.indexAtOrAfter(State::currentFrame());
        notify("Loaded " + s.macro.name + " (" + std::to_string(s.macro.inputs.size()) + " inputs)");
        this->onClose(nullptr);
    }

    void EchoLoadPopup::deleteFile(size_t index) {
        if (index >= m_files.size()) {
            return;
        }
        auto path = macroDir() + "/" + m_files[index];
        if (std::remove(path.c_str()) == 0) {
            notify("Deleted " + m_files[index]);
        }
        else {
            notify("Could not delete the file", true);
        }
        m_files = listMacros();
        Loader::get()->queueInMainThread([self = Ref<EchoLoadPopup>(this)]() { self->rebuild(); });
    }

    // ------------------------------------------------------------ EchoEditPopup

    EchoEditPopup* EchoEditPopup::create() {
        auto ret = new EchoEditPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EchoEditPopup::init() {
        if (!Popup::init(kW, kH, "square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            return false;
        }
        this->setTitle("Edit Clicks");
        applyGlass(m_mainLayer, m_bgSprite, {kW, kH});
        m_title->setColor(kGlassText);
        m_addTick = State::currentFrame();

        auto label = [this](char const* text, CCPoint pos) {
            auto l = CCLabelBMFont::create(text, "bigFont.fnt");
            l->setAnchorPoint({0.f, 0.5f});
            l->setScale(0.3f);
            l->setColor(kGlassText);
            l->setPosition(pos);
            m_mainLayer->addChild(l);
        };
        auto number = [this](CCPoint pos, float w, uint32_t value, Function<void(uint32_t)> cb) {
            auto input = TextInput::create(w, "0");
            input->setFilter("0123456789");
            input->setMaxCharCount(7);
            input->setScale(0.7f);
            input->setPosition(pos);
            input->setString(std::to_string(value));
            input->setCallback([cb = std::move(cb)](std::string const& t) mutable {
                if (!t.empty()) {
                    cb(static_cast<uint32_t>(std::strtoul(t.c_str(), nullptr, 10)));
                }
            });
            m_mainLayer->addChild(input);
        };

        float y = kH - 50.f;
        label("Step", {14.f, y});
        number({76.f, y}, 50.f, static_cast<uint32_t>(m_step), [this](uint32_t v) { m_step = static_cast<int>(std::max<uint32_t>(1, v)); });
        label("Tick", {118.f, y});
        number({178.f, y}, 70.f, m_addTick, [this](uint32_t v) { m_addTick = v; });
        label("Hold", {226.f, y});
        number({284.f, y}, 50.f, m_addHold, [this](uint32_t v) { m_addHold = std::max<uint32_t>(1, v); });

        auto nav = CCMenu::create();
        nav->setPosition({0.f, 0.f});
        m_mainLayer->addChild(nav);

        auto add = CCMenuItemExt::createSpriteExtra(makeSprite("Add", 0.4f), [this](CCMenuItemSpriteExtra*) {
            this->edit([this](Macro& m) { m.addClick(m_addTick, m_addHold); });
        });
        add->setPosition({kW - 56.f, y});
        nav->addChild(add);

        auto hint = CCLabelBMFont::create("S = move click   H = hold length   P = player   X = delete", "chatFont.fnt");
        hint->setScale(0.5f);
        hint->setOpacity(170);
        hint->setPosition({kW / 2.f, 62.f});
        m_mainLayer->addChild(hint);

        auto prev = CCMenuItemExt::createSpriteExtra(makeSprite("<", 0.4f), [this](CCMenuItemSpriteExtra*) {
            if (m_page > 0) {
                m_page--;
                this->rebuild();
            }
        });
        prev->setPosition({kW * 0.34f, 34.f});
        nav->addChild(prev);
        auto next = CCMenuItemExt::createSpriteExtra(makeSprite(">", 0.4f), [this](CCMenuItemSpriteExtra*) {
            if ((m_page + 1) * 5 < State::get().macro.clicks().size()) {
                m_page++;
                this->rebuild();
            }
        });
        next->setPosition({kW * 0.66f, 34.f});
        nav->addChild(next);

        m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_pageLabel->setScale(0.4f);
        m_pageLabel->setColor(kGlassText);
        m_pageLabel->setPosition({kW / 2.f, 34.f});
        m_mainLayer->addChild(m_pageLabel);

        this->rebuild();
        return true;
    }

    // Applies an edit (only while idle, so a replay or recording can't get out of sync) and redraws.
    void EchoEditPopup::edit(Function<void(Macro&)> change) {
        auto& s = State::get();
        if (s.mode != Mode::Idle) {
            notify("Stop recording / replay before editing", true);
            return;
        }
        change(s.macro);
        s.playIndex = 0;
        Loader::get()->queueInMainThread([self = Ref<EchoEditPopup>(this)]() { self->rebuild(); });
    }

    void EchoEditPopup::rebuild() {
        if (m_list) {
            m_list->removeFromParent();
            m_list = nullptr;
        }
        m_list = CCNode::create();
        m_mainLayer->addChild(m_list);
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_list->addChild(menu);

        auto const& macro = State::get().macro;
        auto clicks = macro.clicks();
        constexpr size_t kRows = 5;
        size_t pages = clicks.empty() ? 1 : (clicks.size() + kRows - 1) / kRows;
        if (m_page >= pages) {
            m_page = pages - 1;
        }
        m_pageLabel->setString(fmt::format("{} / {}   ({} clicks)", m_page + 1, pages, clicks.size()).c_str());

        if (clicks.empty()) {
            auto l = CCLabelBMFont::create("No clicks - load or record a macro, or add one", "chatFont.fnt");
            l->setScale(0.6f);
            l->setPosition({kW / 2.f, kH / 2.f});
            m_list->addChild(l);
            return;
        }

        float y = kH - 86.f;
        for (size_t n = m_page * kRows; n < std::min(clicks.size(), (m_page + 1) * kRows); ++n) {
            auto const& c = clicks[n];
            auto const& press = macro.inputs[c.press];
            std::string text;
            if (c.release == Click::kNone) {
                text = fmt::format("#{}  {} -> held{}", n + 1, press.frame, press.player2 ? "  P2" : "");
            }
            else {
                auto const& rel = macro.inputs[c.release];
                text = fmt::format("#{}  {} -> {}  ({}t){}", n + 1, press.frame, rel.frame, rel.frame - press.frame,
                    press.player2 ? "  P2" : "");
            }
            auto l = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
            l->setAnchorPoint({0.f, 0.5f});
            l->limitLabelWidth(190.f, 0.6f, 0.3f);
            l->setPosition({14.f, y});
            m_list->addChild(l);

            auto button = [&](char const* t, float x, bool bright, Function<void(Macro&)> fn) {
                auto item = CCMenuItemExt::createSpriteExtra(
                    makeSprite(t, 0.3f, bright),
                    [this, fn = std::move(fn)](CCMenuItemSpriteExtra*) mutable {
                        // the shared callback is copied per press so it can run more than once
                        this->edit([&](Macro& m) { fn(m); });
                    }
                );
                item->setPosition({x, y});
                menu->addChild(item);
            };
            int step = m_step;
            button("S-", 222.f, false, [n, step](Macro& m) { m.moveClick(n, -step); });
            button("S+", 256.f, false, [n, step](Macro& m) { m.moveClick(n, step); });
            button("H-", 296.f, false, [n, step](Macro& m) { m.changeHold(n, -step); });
            button("H+", 330.f, false, [n, step](Macro& m) { m.changeHold(n, step); });
            button(press.player2 ? "P2" : "P1", 368.f, true, [n](Macro& m) { m.toggleClickPlayer(n); });
            button("X", 404.f, true, [n](Macro& m) { m.deleteClick(n); });

            y -= 30.f;
        }
    }

    // ---------------------------------------------------------- EchoConvertPopup

    EchoConvertPopup* EchoConvertPopup::create() {
        auto ret = new EchoConvertPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EchoConvertPopup::init() {
        constexpr float w = 340.f;
        constexpr float h = 200.f;
        if (!Popup::init(w, h, "square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            return false;
        }
        this->setTitle("Convert Macro");
        applyGlass(m_mainLayer, m_bgSprite, {w, h});
        m_title->setColor(kGlassText);

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(menu);

        struct Row { ExportFormat format; char const* text; };
        Row rows[] = {
            {ExportFormat::MhrJson, "Mega Hack style JSON (.json)"},
            {ExportFormat::Text, "Plain text: frame down p2 (.txt)"},
            {ExportFormat::Csv, "CSV spreadsheet (.csv)"},
        };
        float y = h - 66.f;
        for (auto const& row : rows) {
            auto l = CCLabelBMFont::create(row.text, "chatFont.fnt");
            l->setAnchorPoint({0.f, 0.5f});
            l->limitLabelWidth(200.f, 0.65f, 0.3f);
            l->setColor(kGlassText);
            l->setPosition({20.f, y});
            m_mainLayer->addChild(l);

            auto format = row.format;
            auto b = CCMenuItemExt::createSpriteExtra(makeSprite("Export", 0.4f), [this, format](CCMenuItemSpriteExtra*) {
                auto res = exportMacro(State::get().macro, format);
                if (res.isErr()) {
                    m_status->setString(("Failed: " + res.unwrapErr()).c_str());
                    notify("Export failed: " + res.unwrapErr(), true);
                }
                else {
                    m_status->setString(("Saved: " + res.unwrap()).c_str());
                    notify(std::string("Exported as ") + formatName(format));
                }
                m_status->limitLabelWidth(w - 30.f, 0.5f, 0.25f);
            });
            b->setPosition({w - 54.f, y});
            menu->addChild(b);
            y -= 36.f;
        }

        m_status = CCLabelBMFont::create("Exports the macro that is loaded right now", "chatFont.fnt");
        m_status->setScale(0.5f);
        m_status->setOpacity(190);
        m_status->setPosition({w / 2.f, 30.f});
        m_mainLayer->addChild(m_status);
        return true;
    }

}
