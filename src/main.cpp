#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <string>

using namespace geode::prelude;

namespace dyn {
    constexpr std::array<double, 12> PRESETS{0.5, 1, 2, 3, 4, 6, 8, 10, 12, 14, 16, 18};
    constexpr std::array<double, 18> DELAYS{0, 0.5, 1, 1.5, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 18, 20};
    enum Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing, Count };
    constexpr const char* NAMES[Count] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};

    struct OptInfo { const char* key; const char* label; };
    constexpr OptInfo OPTS[] = {
        {"enabled", "Enabled"},
        {"super-dynamic", "Super Dynamic (1-20)"},
        {"show-ui", "Show pause button"},
        {"practice-only", "Practice mode only"},
        {"buffer-ground", "Buffer ground clicks"},
        {"buffer-rings", "Buffer orbs / rings"},
        {"keep-hold", "Hold after window"},
        {"player2", "Apply to Player 2"},
        {"show-counter", "Saved clicks counter"},
        {"recheck", "Re-check ready after delay"},
    };
    constexpr int OPT_COUNT = 10;

    inline bool inRaw = false;

    inline bool opt(char const* k) { return Mod::get()->getSettingValue<bool>(k); }
    inline bool enabled() { return opt("enabled"); }
    inline bool superOn() { return opt("super-dynamic"); }
    inline bool linkRelease() { return opt("link-release"); }
    inline std::string unit() { return Mod::get()->getSettingValue<std::string>("unit"); }
    inline std::string delayModeStr() { return Mod::get()->getSettingValue<std::string>("delay-mode"); }
    inline int delayMode() {
        auto s = delayModeStr();
        if (s == "All clicks") return 2;
        if (s == "Saved only") return 1;
        return 0;
    }
    inline int tapLen() { return (int)Mod::get()->getSettingValue<int64_t>("tap-length"); }

    inline std::string key(int m, bool sup) {
        return std::string(sup ? "super-window-" : "window-") + NAMES[m];
    }
    inline double get(int m, bool sup) { return Mod::get()->getSavedValue<double>(key(m, sup), 4.0); }
    inline void set(int m, bool sup, double v) { Mod::get()->setSavedValue<double>(key(m, sup), v); }
    inline double getCur(int m) { return get(m, superOn()); }
    inline void setCur(int m, double v) { set(m, superOn(), v); }

    inline std::string delayKey(int m, bool rel) {
        return std::string(rel ? "rdelay-" : "delay-") + NAMES[m];
    }
    inline double delayOf(int m, bool rel = false) { return Mod::get()->getSavedValue<double>(delayKey(m, rel), 0.0); }
    inline void setDelay(int m, bool rel, double v) { Mod::get()->setSavedValue<double>(delayKey(m, rel), v); }

    inline bool modeOn(int m) { return Mod::get()->getSavedValue<bool>(std::string("on-") + NAMES[m], true); }
    inline void setModeOn(int m, bool v) { Mod::get()->setSavedValue<bool>(std::string("on-") + NAMES[m], v); }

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
    // The game would accept a click right now.
    inline bool ready(PlayerObject* p) {
        if (touchingRing(p)) return true;
        return groundMode(modeOf(p)) && p->m_isOnGround;
    }
    // Same, but only for the targets the user enabled.
    inline bool fireOk(PlayerObject* p) {
        if (opt("buffer-rings") && touchingRing(p)) return true;
        return opt("buffer-ground") && groundMode(modeOf(p)) && p->m_isOnGround;
    }
    // Mod applies to this player/mode at all (buffer and delay).
    inline bool modeActive(bool isP1, int mode) {
        if (!enabled() || !modeOn(mode)) return false;
        if (!isP1 && !opt("player2")) return false;
        if (opt("practice-only")) {
            auto pl = PlayLayer::get();
            if (!pl || !pl->m_isPracticeMode) return false;
        }
        return true;
    }
    inline bool buffering() { return opt("buffer-ground") || opt("buffer-rings"); }

    struct Ev { double t; bool down; };
    struct Slot {
        bool held = false;           // logical button state (after input delay)
        bool active = false;         // buffered click waiting
        bool suppressed = false;     // press NOT sent to the game yet (super mode)
        bool releasePending = false; // release deferred
        bool firing = false;         // waiting the post-valid delay
        double fireWait = 0;
        double releaseIn = -1;       // seconds until the fired click is released
        double remaining = 0;        // seconds left in the window
        double clock = 0;
        double pressDelay = 0;       // delay used by the last press (for linked release)
        double lastT = 0;            // time of the last queued event (keeps order)
        std::deque<Ev> queue;        // delayed input events
    };
    inline Slot slots[2];
    inline int saved = 0;

    inline void clearBuf(Slot& s) {
        s.active = false;
        s.suppressed = false;
        s.releasePending = false;
        s.firing = false;
    }
    inline void reset() {
        slots[0] = {};
        slots[1] = {};
        saved = 0;
    }

    inline void stepValue(int mode, int dir) {
        double cur = getCur(mode);
        if (superOn()) {
            int v = std::clamp((int)std::round(cur) + dir, 1, 20);
            setCur(mode, (double)v);
        } else {
            int idx = 0;
            double best = 1e9;
            for (int i = 0; i < (int)PRESETS.size(); i++) {
                double d = std::abs(PRESETS[i] - cur);
                if (d < best) { best = d; idx = i; }
            }
            idx = std::clamp(idx + dir, 0, (int)PRESETS.size() - 1);
            setCur(mode, PRESETS[idx]);
        }
    }
    inline void stepDelay(int mode, bool rel, int dir) {
        double cur = delayOf(mode, rel);
        int idx = 0;
        double best = 1e9;
        for (int i = 0; i < (int)DELAYS.size(); i++) {
            double d = std::abs(DELAYS[i] - cur);
            if (d < best) { best = d; idx = i; }
        }
        idx = std::clamp(idx + dir, 0, (int)DELAYS.size() - 1);
        setDelay(mode, rel, DELAYS[idx]);
    }
}

class $modify(DynGameLayer, GJBaseGameLayer) {
    // Sends a click straight to the game, skipping the mod.
    void dynRaw(bool down, bool p1) {
        dyn::inRaw = true;
        GJBaseGameLayer::handleButton(down, 1, p1);
        dyn::inRaw = false;
    }

    // Delivers everything pending and clears the slot (mod turned off / bypassed).
    void dynFlush(bool p1) {
        auto& s = dyn::slots[p1 ? 0 : 1];
        while (!s.queue.empty()) {
            auto e = s.queue.front();
            s.queue.pop_front();
            this->dynRaw(e.down, p1);
        }
        if (s.releaseIn >= 0) {
            s.releaseIn = -1;
            this->dynRaw(false, p1);
        }
        if (s.active && s.suppressed && s.held) this->dynRaw(true, p1);
        bool h = s.held;
        s = {};
        s.held = h;
    }

    // The buffer logic. Runs after the optional input delay.
    void dynInput(bool down, bool p1) {
        auto* p = p1 ? m_player1 : m_player2;
        auto& s = dyn::slots[p1 ? 0 : 1];
        if (!p) { this->dynRaw(down, p1); return; }

        int mode = dyn::modeOf(p);
        bool ground = dyn::groundMode(mode);
        s.held = down;

        if (!dyn::buffering()) {
            dyn::clearBuf(s);
            this->dynRaw(down, p1);
            return;
        }

        if (down) {
            if (s.releaseIn >= 0) { // finish the previous fired click first
                s.releaseIn = -1;
                this->dynRaw(false, p1);
            }
            if (dyn::ready(p)) {
                dyn::clearBuf(s);
                this->dynRaw(true, p1);
                return;
            }
            bool sup = dyn::superOn() && ground && dyn::opt("buffer-ground");
            s.active = true;
            s.firing = false;
            s.suppressed = sup;
            s.releasePending = false;
            s.remaining = dyn::toSeconds(dyn::getCur(mode));
            if (!sup) this->dynRaw(true, p1);
            return;
        }

        // release
        if (s.active && ground) {
            s.releasePending = true;
            return;
        }
        if (s.releaseIn >= 0) return; // the tap-length timer will release it
        this->dynRaw(false, p1);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (dyn::inRaw || button != 1 || !PlayLayer::get()) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        auto* p = isPlayer1 ? m_player1 : m_player2;
        if (!p) return GJBaseGameLayer::handleButton(down, button, isPlayer1);

        auto& s = dyn::slots[isPlayer1 ? 0 : 1];
        int mode = dyn::modeOf(p);

        if (!dyn::modeActive(isPlayer1, mode)) {
            this->dynFlush(isPlayer1);
            s.held = down;
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }

        if (dyn::delayMode() == 2) {
            double d;
            if (down) {
                d = dyn::toSeconds(dyn::delayOf(mode, false));
                s.pressDelay = d;
            } else {
                d = dyn::linkRelease() ? s.pressDelay : dyn::toSeconds(dyn::delayOf(mode, true));
            }
            if (d > 0 || !s.queue.empty()) {
                double t = std::max(s.clock + d, s.lastT); // never reorder events
                s.lastT = t;
                s.queue.push_back({t, down});
                return;
            }
        } else if (!s.queue.empty()) {
            s.queue.push_back({s.clock, down}); // keep the order
            return;
        }
        this->dynInput(down, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get() && dyn::enabled()) {
            float step = (dt <= 0.f) ? (1.f / 240.f) : std::min(dt, 1.f / 240.f);
            for (int i = 0; i < 2; i++) {
                auto* p = i == 0 ? m_player1 : m_player2;
                auto& s = dyn::slots[i];
                bool p1 = i == 0;
                if (!p) { s = {}; continue; }

                s.clock += step;

                // delayed input events that are due
                while (!s.queue.empty() && s.queue.front().t <= s.clock) {
                    auto e = s.queue.front();
                    s.queue.pop_front();
                    this->dynInput(e.down, p1);
                }

                // release of a fired click (tap length)
                if (s.releaseIn >= 0) {
                    s.releaseIn -= step;
                    if (s.releaseIn <= 0) {
                        s.releaseIn = -1;
                        this->dynRaw(false, p1);
                    }
                }

                if (!s.active) continue;

                int mode = dyn::modeOf(p);
                bool ok = dyn::fireOk(p);

                auto fire = [&]() {
                    if (!s.suppressed) this->dynRaw(false, p1);
                    this->dynRaw(true, p1);
                    dyn::saved++;
                    bool wantRelease = s.releasePending || !s.held;
                    dyn::clearBuf(s);
                    s.releaseIn = wantRelease ? (dyn::tapLen() / 240.0) : -1.0;
                };

                if (s.firing) {
                    s.fireWait -= step;
                    if (s.fireWait <= 0) {
                        if (ok || !dyn::opt("recheck")) fire();
                        else s.firing = false; // not valid anymore: keep waiting in the window
                    }
                    continue;
                }

                if (ok) {
                    double d = dyn::delayMode() == 1 ? dyn::toSeconds(dyn::delayOf(mode, false)) : 0.0;
                    if (d > 0) {
                        s.firing = true;
                        s.fireWait = d;
                    } else {
                        fire();
                    }
                    continue;
                }

                s.remaining -= step;
                if (s.remaining <= 0) {
                    if (s.suppressed) {
                        if (s.held && !s.releasePending && dyn::opt("keep-hold")) {
                            this->dynRaw(true, p1);
                        }
                    } else if (s.releasePending) {
                        this->dynRaw(false, p1);
                    }
                    dyn::clearBuf(s);
                }
            }
        } else if (PlayLayer::get()) {
            this->dynFlush(true);
            this->dynFlush(false);
        } else {
            dyn::slots[0] = {};
            dyn::slots[1] = {};
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(DynPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
        int shown = -1;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        dyn::reset();
        if (!dyn::opt("show-counter") || !m_uiLayer) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto l = CCLabelBMFont::create("Saved: 0", "bigFont.fnt");
        l->setScale(0.4f);
        l->setOpacity(160);
        l->setAnchorPoint({0.f, 1.f});
        l->setPosition({8.f, win.height - 8.f});
        m_uiLayer->addChild(l, 50);
        m_fields->label = l;
        m_fields->shown = 0;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        dyn::reset();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (m_fields->label && m_fields->shown != dyn::saved) {
            m_fields->shown = dyn::saved;
            m_fields->label->setString(fmt::format("Saved: {}", dyn::saved).c_str());
        }
    }
};

class DynamicPanel : public CCLayer {
protected:
    CCNode* m_pageModes = nullptr;
    CCNode* m_pageDelay = nullptr;
    CCNode* m_pageGeneral = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_menuModes = nullptr;
    CCMenu* m_menuDelay = nullptr;
    CCMenu* m_menuGeneral = nullptr;
    CCLabelBMFont* m_header = nullptr;
    CCLabelBMFont* m_delayHeader = nullptr;
    CCLabelBMFont* m_delayModeLabel = nullptr;
    CCLabelBMFont* m_tapLabel = nullptr;
    CCLabelBMFont* m_unitLabel = nullptr;
    std::array<CCLabelBMFont*, dyn::Count> m_values{};
    std::array<CCLabelBMFont*, dyn::Count> m_delayValues{};
    std::array<CCMenuItemToggler*, dyn::Count> m_modeToggles{};
    bool m_editRelease = false;

    bool editingRelease() { return m_editRelease && !dyn::linkRelease(); }

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);

        auto win = CCDirector::sharedDirector()->getWinSize();
        this->addChild(CCLayerColor::create({0, 0, 0, 150}));

        auto bg = CCScale9Sprite::create("GJ_square01.png");
        bg->setContentSize({400.f, 330.f});
        bg->setPosition(win / 2);
        this->addChild(bg);

        auto addLabel = [&](CCNode* parent, char const* text, CCPoint pos, float scale, CCPoint anchor = {0.5f, 0.5f}) {
            auto l = CCLabelBMFont::create(text, "bigFont.fnt");
            l->setScale(scale);
            l->setAnchorPoint(anchor);
            l->setPosition(pos);
            parent->addChild(l);
            return l;
        };
        auto makePage = [&](CCMenu*& menu) {
            auto node = CCNode::create();
            node->setPosition(win / 2);
            this->addChild(node, 5);
            menu = CCMenu::create();
            menu->setPosition({0, 0});
            menu->setTouchPriority(-601);
            node->addChild(menu);
            return node;
        };
        auto makeArrow = [&](CCMenu* menu, bool right, int tag, SEL_MenuHandler cb, CCPoint pos) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            spr->setFlipX(right);
            spr->setScale(0.45f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setTag(tag);
            btn->setPosition(pos);
            menu->addChild(btn);
        };

        // ---- Shared (title, tabs, OK)
        auto root = CCNode::create();
        root->setPosition(win / 2);
        this->addChild(root, 5);
        m_menu = CCMenu::create();
        m_menu->setPosition({0, 0});
        m_menu->setTouchPriority(-601);
        root->addChild(m_menu);

        addLabel(root, "Dynamic Click Saver", {0, 145}, 0.7f);

        char const* tabNames[3] = {"Modes", "Delay", "General"};
        for (int t = 0; t < 3; t++) {
            auto spr = ButtonSprite::create(tabNames[t], 70, true, "bigFont.fnt", "GJ_button_04.png", 28.f, 0.6f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DynamicPanel::onTab));
            btn->setTag(t + 1);
            btn->setPosition({-80.f + t * 80.f, 116});
            m_menu->addChild(btn);
        }

        auto okSpr = ButtonSprite::create("OK");
        auto okBtn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(DynamicPanel::onClose));
        okBtn->setPosition({0, -145});
        m_menu->addChild(okBtn);

        // ---- Modes page
        m_pageModes = makePage(m_menuModes);
        m_header = addLabel(m_pageModes, "", {0, 80}, 0.4f);
        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -97.f : 97.f;
            float y = 50.f - row * 33.f;
            addLabel(m_pageModes, dyn::NAMES[m], {cx - 92, y}, 0.42f, {0.f, 0.5f});

            auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.45f);
            t->setTag(100 + m);
            t->toggle(dyn::modeOn(m));
            t->setPosition({cx - 22, y});
            m_menuModes->addChild(t);
            m_modeToggles[m] = t;

            makeArrow(m_menuModes, false, m * 2, menu_selector(DynamicPanel::onArrow), {cx + 8, y});
            makeArrow(m_menuModes, true, m * 2 + 1, menu_selector(DynamicPanel::onArrow), {cx + 66, y});
            m_values[m] = addLabel(m_pageModes, "", {cx + 37, y}, 0.5f);
        }
        auto mkBtn = [&](char const* text, int tag, SEL_MenuHandler cb, float x) {
            auto spr = ButtonSprite::create(text, 60, true, "bigFont.fnt", "GJ_button_04.png", 28.f, 0.55f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setTag(tag);
            btn->setPosition({x, -95});
            m_menuModes->addChild(btn);
        };
        mkBtn("All -", 0, menu_selector(DynamicPanel::onAll), -110);
        mkBtn("All +", 1, menu_selector(DynamicPanel::onAll), -40);
        mkBtn("Reset", 0, menu_selector(DynamicPanel::onReset), 60);

        // ---- Delay page
        m_pageDelay = makePage(m_menuDelay);
        m_delayHeader = addLabel(m_pageDelay, "", {0, 80}, 0.38f);
        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -97.f : 97.f;
            float y = 52.f - row * 30.f;
            addLabel(m_pageDelay, dyn::NAMES[m], {cx - 92, y}, 0.42f, {0.f, 0.5f});
            makeArrow(m_menuDelay, false, 200 + m * 2, menu_selector(DynamicPanel::onDelayArrow), {cx + 8, y});
            makeArrow(m_menuDelay, true,