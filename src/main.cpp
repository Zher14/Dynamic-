#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <array>
#include <cmath>

using namespace geode::prelude;

namespace dyn {
    constexpr std::array<double, 12> PRESETS{0.5, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16, 18};
    enum Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing, Count };
    constexpr const char* NAMES[Count] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};

    inline std::string key(int m) { return std::string("window-") + NAMES[m]; }
    inline double get(int m) { return Mod::get()->getSavedValue<double>(key(m), 4.0); }
    inline void set(int m, double v) { Mod::get()->setSavedValue<double>(key(m), v); }
    inline bool enabled() { return Mod::get()->getSettingValue<bool>("enabled"); }
    inline bool showUI() { return Mod::get()->getSettingValue<bool>("show-ui"); }
    inline std::string unit() { return Mod::get()->getSettingValue<std::string>("unit"); }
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
        bool held = false;
        bool active = false;
        bool releasePending = false;
        bool releaseNext = false;
        double remaining = 0;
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

        s.held = down;
        if (down) {
            GJBaseGameLayer::handleButton(true, button, isPlayer1);
            if (!dyn::eligible(p)) {
                s.active = true;
                s.releasePending = false;
                s.remaining = dyn::toSeconds(dyn::get(dyn::modeOf(p)));
            } else {
                s.active = false;
            }
            return;
        }
        if (s.active && dyn::groundMode(dyn::modeOf(p))) {
            s.releasePending = true;
            return;
        }
        GJBaseGameLayer::handleButton(false, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get() && dyn::enabled()) {
            if (dt <= 0.f) dt = 1.f / 240.f;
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
                    GJBaseGameLayer::handleButton(false, 1, p1);
                    GJBaseGameLayer::handleButton(true, 1, p1);
                    s.active = false;
                    if (s.releasePending || !s.held) s.releaseNext = true;
                    s.releasePending = false;
                    continue;
                }
                s.remaining -= dt;
                if (s.remaining <= 0) {
                    s.active = false;
                    if (s.releasePending) {
                        s.releasePending = false;
                        GJBaseGameLayer::handleButton(false, 1, p1);
                    }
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
        bg->setContentSize({400.f, 290.f});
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

        addLabel("Dynamic Click Saver", {0, 125}, 0.7f);

        auto makeToggle = [&](int tag, bool on, CCPoint pos, char const* text) {
            auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.6f);
            t->setTag(tag);
            t->toggle(on);
            t->setPosition(pos);
            m_menu->addChild(t);
            addLabel(text, pos + CCPoint{18, 0}, 0.4f, {0.f, 0.5f});
        };
        makeToggle(1, dyn::enabled(), {-185, 92}, "Enabled");
        makeToggle(2, dyn::showUI(), {-40, 92}, "Show button in pause menu");

        auto unitSpr = ButtonSprite::create("Unit", 60, true, "bigFont.fnt", "GJ_button_04.png", 30.f, 0.6f);
        auto unitBtn = CCMenuItemSpriteExtra::create(unitSpr, this, menu_selector(DynamicPanel::onUnit));
        unitBtn->setPosition({-60, 58});
        m_menu->addChild(unitBtn);
        m_unitLabel = addLabel("", {40, 58}, 0.45f, {0.f, 0.5f});

        m_header = addLabel("", {0, 30}, 0.45f);
        this->refreshTexts();

        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -95.f : 95.f;
            float y = 2.f - row * 36.f;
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
        this->refreshValues();

        auto okSpr = ButtonSprite::create("OK");
        auto okBtn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(DynamicPanel::onClose));
        okBtn->setPosition({0, -122});
        m_menu->addChild(okBtn);
        return true;
    }

    void refreshTexts() {
        auto u = dyn::unit();
        m_unitLabel->setString(fmt::format("Current: {}", u).c_str());
        m_header->setString(fmt::format("Save window per gamemode ({})", u).c_str());
    }
    void refreshValues() {
        for (int m = 0; m < dyn::Count; m++) {
            m_values[m]->setString(fmt::format("{}", dyn::get(m)).c_str());
        }
    }

    void onToggle(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        bool newValue = !t->isToggled();
        if (t->getTag() == 1) Mod::get()->setSettingValue<bool>("enabled", newValue);
        else Mod::get()->setSettingValue<bool>("show-ui", newValue);
    }
    void onUnit(CCObject*) {
        Mod::get()->setSettingValue<std::string>("unit", dyn::unit() == "Ticks" ? "Frames" : "Ticks");
        this->refreshTexts();
    }
    void onArrow(CCObject* s) {
        int tag = static_cast<CCNode*>(s)->getTag();
        int mode = tag / 2;
        int dir = (tag % 2) ? 1 : -1;
        double cur = dyn::get(mode);
        int idx = 0;
        double best = 1e9;
        for (int i = 0; i < (int)dyn::PRESETS.size(); i++) {
            double d = std::abs(dyn::PRESETS[i] - cur);
            if (d < best) { best = d; idx = i; }
        }
        idx = std::clamp(idx + dir, 0, (int)dyn::PRESETS.size() - 1);
        dyn::set(mode, dyn::PRESETS[idx]);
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