#pragma once
#include <Geode/Geode.hpp>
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
    inline bool ready(PlayerObject* p) {
        if (touchingRing(p)) return true;
        return groundMode(modeOf(p)) && p->m_isOnGround;
    }
    inline bool fireOk(PlayerObject* p) {
        if (opt("buffer-rings") && touchingRing(p)) return true;
        return opt("buffer-ground") && groundMode(modeOf(p)) && p->m_isOnGround;
    }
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
        bool held = false;
        bool active = false;
        bool suppressed = false;
        bool releasePending = false;
        bool firing = false;
        double fireWait = 0;
        double releaseIn = -1;
        double remaining = 0;
        double clock = 0;
        double pressDelay = 0;
        double lastT = 0;
        std::deque<Ev> queue;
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