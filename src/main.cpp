
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <algorithm>
#include <array>
#include <cmath>

using namespace geode::prelude;

namespace dyn {
    constexpr std::array<double, 12> PRESETS{0.5, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16, 18};
    enum Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing, Count };
    constexpr const char* NAMES[Count] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};

    inline bool enabled() { return Mod::get()->getSettingValue<bool>("enabled"); }
    inline bool superOn() { return Mod::get()->getSettingValue<bool>("super-dynamic"); }
    inline bool showUI() { return Mod::get()->getSettingValue<bool>("show-ui"); }
    inline std::string unit() { return Mod::get()->getSettingValue<std::string>("unit"); }

    inline std::string key(int m, bool sup) {
        return std::string(sup ? "super-window-" : "window-") + NAMES[m];
    }
    inline double get(int m, bool sup) { return Mod::get()->getSavedValue<double>(key(m, sup), 4.0); }
    inline void set(int m, bool sup, double v) { Mod::get()->setSavedValue<double>(key(m, sup), v); }
    inline double getCur(int m) { return get(m, superOn()); }
    inline void setCur(int m, double v) { set(m, superOn(), v); }

    inline double toSeconds(double v) { return unit() == "Frames" ? v / 60.0 : v / 240.0; }

    inline int modeOf(PlayerObject* p) {
        if (p->m_isShip) return Ship;
        if (p->m_isBird) return Ufo;
        if (p->m_isBall) return Ball;
        if (p->m_isDart) return Wave;
        if (p->m_isRobot) return Robot;
        if (p->m_isSpider) return Spider;
        if (p->m_isSwing) return Swing;
        return Cube;
    }
    inline bool groundMode(int m) { return m == Cube || m == Ball || m == Robot || m == Spider; }

    inline bool touchingRing(PlayerObject* p) {
        return p->m_touchingRings && p->m_touchingRings->count() > 0;
    }
    inline bool eligible(PlayerObject* p) {
        if (touchingRing(p)) return true;
        return groundMode(modeOf(p)) && p->m_isOnGround;
    }

    struct Slot {
        bool held = false;           // physical button state
        bool active = false;         // buffered click waiting
        bool suppressed = false;     // press was NOT sent to the game yet (super mode)
        bool releasePending = false; // release deferred
        bool releaseNext = false;    // release on next tick
        double remaining = 0;        // seconds left in window
    };
    inline Slot slots[2];
}

class $modify(DynGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button != 1 || !dyn::enabled() || !PlayLayer::get()) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        auto* p = isPlayer1 ? m_player1 : m_player2;
        auto& s = dyn::slots[isPlayer1 ? 0 : 1];
        if (!p) return GJBaseGameLayer::handleButton(down, button, isPlayer1);

        int mode = dyn::modeOf(p);
        bool ground = dyn::groundMode(mode);
        s.held = down;

        if (down) {
            if (dyn::eligible(p)) {
                s = {};
                s.held = true;
                return GJBaseGameLayer::handleButton(true, button, isPlayer1);
            }
            bool sup = dyn::superOn() && ground;
            s.active = true;
            s.suppressed = sup;
            s.releasePending = false;
            s.releaseNext = false;
            s.remaining = dyn::toSeconds(dyn::getCur(mode));
            if (!sup) GJBaseGameLayer::handleButton(true, button, isPlayer1);
            return;
        }

        // release
        if (s.active && ground) {
            s.releasePending = true; // keep the click alive until it fires
            return;
        }
        GJBaseGameLayer::handleButton(false, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get() && dyn::enabled()) {
            float step = (dt <= 0.f) ? (1.f / 240.f) : std::min(dt, 1.f / 240.f);
            for (int i = 0; i < 2; i++) {
                auto* p = i == 0 ? m_player1 : m_player2;
                auto& s = dyn::slots[i];
                bool p1 = i == 0;
                if (!p) { s = {}; continue; }

                if (s.releaseNext) {
                    s.releaseNext = false;
                    GJBaseGameLayer::handleButton(false, 1, p1);
                }
                if (!s.active) continue;

                if (dyn::eligible(p)) {
                    // fire at the first valid moment
                    if (!s.suppressed) GJBaseGameLayer::handleButton(false, 1, p1);
                    GJBaseGameLayer::handleButton(true, 1, p1);
                    s.active = false;
                    if (s.releasePending || !s.held) s.releaseNext = true;
                    s.releasePending = false;
                    s.suppressed = false;
                    continue;
                }

                s.remaining -= step;
                if (s.remaining <= 0) {
                    // window expired
                    if (s.suppressed) {
                        // restore normal hold behaviour if still holding
                        if (s.held && !s.releasePending) GJBaseGameLayer::handleButton(true, 1, p1);
                    } else if (s.releasePending) {
                        GJBaseGameLayer::handleButton(false, 1, p1);
                    }
                    s.active = false;
                    s.suppressed = false;
                    s.releasePending = false;
                }
            }
        } else {
            dyn::slots[0] = {};
            dyn::slots[1] = {};
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class DynamicPanel : public CCLayer {
protected:
    std::array<CCLabelBMFont*, dyn::Count> m_values{};
    CCLabelBMFont* m_unitLabel = nullptr;
    CCLabelBMFont* m_header = nullptr;
    CCMenu* m_menu = nullptr;

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);

        auto win = CCDirector::sharedDirector()->getWinSize();
        auto dim = CCLayerColor::create({0, 0, 0, 150});
        this->addChild(dim);

        auto bg = CCScale9Sprite::create("GJ_square01.png");
        bg->setContentSize({400.f, 310.f});
        bg->setPosition(win / 2);
        this->addChild(bg);

        m_menu = CCMenu::create();
        m_menu->setPosition(win / 2);
        m_menu->setTouchPriority(-601);
        this->addChild(m_menu, 5);

        auto addLabel = [&](char const* text, CCPoint pos, float scale, CCPoint anchor = {0.5f, 0.5f}) {
            auto l = CCLabelBMFont::create(text, "bigFont.fnt");
            l->setScale(scale);
            l->setAnchorPoint(anchor);
            l->setPosition(win / 2 + pos);
            this->addChild(l, 5);
            return l;
        };

        addLabel("Dynamic Click Saver", {0, 135}, 0.7f);

        auto makeToggle = [&](int tag, bool on, CCPoint pos, char const* text) {
            auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.6f);
            t->setTag(tag);
            t->toggle(on);
            t->setPosition(pos);
            m_menu->addChild(t);
            addLabel(text, pos + CCPoint{18, 0}, 0.4f, {0.f, 0.5f});
        };
        makeToggle(1, dyn::enabled(), {-185, 108}, "Enabled");
        makeToggle(2, dyn::showUI(), {-40, 108}, "Show button in pause menu");
        makeToggle(3, dyn::superOn(), {-185, 82}, "Super Dynamic (more precise, 1-20 ticks)");

        auto unitSpr = ButtonSprite::create("Unit", 60, true, "bigFont.fnt", "GJ_button_04.png", 30.f, 0.6f);
        auto unitBtn = CCMenuItemSpriteExtra::create(unitSpr, this, menu_selector(DynamicPanel::onUnit));
        unitBtn->setPosition({-60, 54});
        m_menu->addChild(unitBtn);
        m_unitLabel = addLabel("", {40, 54}, 0.45f, {0.f, 0.5f});

        m_header = addLabel("", {0, 26}, 0.42f);

        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -95.f : 95.f;
            float y = -4.f - row * 34.f;
            addLabel(dyn::NAMES[m], {cx - 88, y}, 0.5f, {0.f, 0.5f});

            auto l = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            l->setScale(0.5f);
            auto lb = CCMenuItemSpriteExtra::create(l, this, menu_selector(DynamicPanel::onArrow));
            lb->setTag(m * 2);
            lb->setPosition({cx + 0, y});
            m_menu->addChild(lb);

            auto r = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            r->setFlipX(true);
            r->setScale(0.5f);
            auto rb = CCMenuItemSpriteExtra::create(r, this, menu_selector(DynamicPanel::onArrow));
            rb->setTag(m * 2 + 1);
            rb->setPosition({cx + 70, y});
            m_menu->addChild(rb);

            m_values[m] = addLabel("", {cx + 35, y}, 0.5f);
        }

        auto okSpr = ButtonSprite::create("OK");
        auto okBtn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(DynamicPanel::onClose));
        okBtn->setPosition({0, -128});
        m_menu->addChild(okBtn);

        this->refreshTexts();
        this->refreshValues();
        return true;
    }

    void refreshTexts() {
        auto u = dyn::unit();
        m_unitLabel->setString(fmt::format("Current: {}", u).c_str());
        m_header->setString(fmt::format("Save window per gamemode ({}, {})",
            u, dyn::superOn() ? "Super 1-20" : "Normal").c_str());
    }
    void refreshValues() {
        for (int m = 0; m < dyn::Count; m++) {
            m_values[m]->setString(fmt::format("{}", dyn::getCur(m)).c_str());
        }
    }

    void onToggle(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        bool newValue = !t->isToggled();
        int tag = t->getTag();
        if (tag == 1) Mod::get()->setSettingValue<bool>("enabled", newValue);
        else if (tag == 2) Mod::get()->setSettingValue<bool>("show-ui", newValue);
        else {
            Mod::get()->setSettingValue<bool>("super-dynamic", newValue);
            this->refreshTexts();
            this->refreshValues();
        }
    }
    void onUnit(CCObject*) {
        Mod::get()->setSettingValue<std::string>("unit", dyn::unit() == "Ticks" ? "Frames" : "Ticks");
        this->refreshTexts();
    }
    void onArrow(CCObject* s) {
        int tag = static_cast<CCNode*>(s)->getTag();
        int mode = tag / 2;
        int dir = (tag % 2) ? 1 : -1;
        double cur = dyn::getCur(mode);

        if (dyn::superOn()) {
            int v = std::clamp((int)std::round(cur) + dir, 1, 20);
            dyn::setCur(mode, (double)v);
        } else {
            int idx = 0;
            double best = 1e9;
            for (int i = 0; i < (int)dyn::PRESETS.size(); i++) {
                double d = std::abs(dyn::PRESETS[i] - cur);
                if (d < best) { best = d; idx = i; }
            }
            idx = std::clamp(idx + dir, 0, (int)dyn::PRESETS.size() - 1);
            dyn::setCur(mode, dyn::PRESETS[idx]);
        }
        this->refreshValues();
    }
    void onClose(CCObject*) { this->removeFromParentAndCleanup(true); }

public:
    void keyBackClicked() override { this->onClose(nullptr); }
    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -600, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }

    static DynamicPanel* create() {
        auto ret = new DynamicPanel();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
    void show() {
        CCDirector::sharedDirector()->getRunningScene()->addChild(this, 10000);
    }
};

class $modify(DynPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!dyn::showUI()) return;

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        auto spr = ButtonSprite::create("Dynamic");
        spr->setScale(0.7f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DynPauseLayer::onDynamic));
        btn->setPosition({70.f, 28.f});
        menu->addChild(btn);
        this->addChild(menu, 100);
    }
    void onDynamic(CCObject*) { DynamicPanel::create()->show(); }
};