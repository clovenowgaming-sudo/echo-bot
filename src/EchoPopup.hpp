#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

namespace echo {

    // One checkbox of the menu: saved flag key, label, default and optional change callback.
    struct Feature {
        char const* key;
        char const* label;
        bool def;
        void (*onChange)(bool);
    };

    // Main Echo menu with a tab bar at the bottom:
    // Global | Player | Level | Labels | Window | Code | Config
    class EchoPopup : public geode::Popup {
    protected:
        int m_tab = 0;
        cocos2d::CCNode* m_content = nullptr;
        cocos2d::CCNode* m_tabBar = nullptr;
        cocos2d::CCLabelBMFont* m_status = nullptr;

        // widgets of the Global tab (null while another tab is open)
        CCMenuItemToggler* m_recordToggle = nullptr;
        CCMenuItemToggler* m_replayToggle = nullptr;
        CCMenuItemToggler* m_stepperToggle = nullptr;
        geode::TextInput* m_nameInput = nullptr;
        // widgets of the Window tab
        cocos2d::CCLabelBMFont* m_wcStatus = nullptr;
        cocos2d::CCLabelBMFont* m_wcLines[4] = {nullptr, nullptr, nullptr, nullptr};

        bool init();
        void tick(float dt);
        void refresh();
        void showTab(int tab);
        void buildTabBar();

        void buildGlobal(cocos2d::CCMenu* menu);
        void buildPlayer(cocos2d::CCMenu* menu);
        void buildLevel(cocos2d::CCMenu* menu);
        void buildLabels(cocos2d::CCMenu* menu);
        void buildWindow(cocos2d::CCMenu* menu);
        void buildCode(cocos2d::CCMenu* menu);
        void buildConfig(cocos2d::CCMenu* menu);

        // helpers
        void buildList(cocos2d::CCMenu* menu, Feature const* list, size_t count);
        CCMenuItemToggler* addToggle(
            cocos2d::CCMenu* menu, char const* label, cocos2d::CCPoint pos, bool on,
            geode::Function<void(bool)> onChange
        );
        CCMenuItemSpriteExtra* addButton(
            cocos2d::CCMenu* menu, char const* text, cocos2d::CCPoint pos, float scale,
            geode::Function<void()> onClick
        );
        geode::TextInput* addNumberInput(
            cocos2d::CCMenu* menu, cocos2d::CCPoint pos, float width, char const* placeholder,
            double value, geode::Function<void(double)> onChange
        );

    public:
        static EchoPopup* create();
    };

    // "Need to buy premium" popup with Buy a Code / I Have a Code.
    class EchoPremiumPopup : public geode::Popup {
    protected:
        geode::Function<void()> m_onHaveCode;
        bool init(geode::Function<void()> onHaveCode);

    public:
        static EchoPremiumPopup* create(geode::Function<void()> onHaveCode);
    };

    // List of saved macros with Load / Delete buttons.
    class EchoLoadPopup : public geode::Popup {
    protected:
        std::vector<std::string> m_files;
        size_t m_page = 0;
        cocos2d::CCNode* m_list = nullptr;
        cocos2d::CCLabelBMFont* m_pageLabel = nullptr;

        bool init();
        void rebuild();
        void loadFile(size_t index);
        void deleteFile(size_t index);

    public:
        static EchoLoadPopup* create();
    };

}
